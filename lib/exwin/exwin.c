/* =============================================================================
 * lib/exwin/exwin.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * ExWin — l'attuazione. Le decisioni e il perche' stanno in exwin.h.
 * ============================================================================= */

#include "libc.h"
#include <stdint.h>     /* the terminal's cell looks (0.046) */
#include "kbd_proto.h"
#include "win_proto.h"
#include "exwin.h"
#include "exlib.h"      /* per aprire eximg.so quando serve davvero */
#include "eximg.h"      /* solo il tipo e le firme: non ci si collega */
#include "exfont.h"     /* il lettore dei font bitmap: compilato qui dentro */
#include "exfont_ttf.h" /* il TrueType: sta in exfont.so, si apre a richiesta */

extern const unsigned char font8x16[256 * 16];
#include "extema.h"     /* the themes: debug/implementazione_TEMA001 */

/* ! NO FIXED NUMBER OF OBJECTS (exwin.so 0.020, voce 42). It was 64, then 192
 * from 27 September 2026 (Calctor has 85 controls, and with 64 the last
 * twenty were not born - no error, a block of buttons that was not there),
 * and with 192 a program could not open a 193rd window or control. Objects
 * now live in blocks of OGG_BLOCCO, allocated when needed and NEVER MOVED:
 * the toolkit keeps Oggetto pointers across calls everywhere, and a table
 * that realloc could move would invalidate them. A handle is the slot number
 * plus one, as before, kept in the object itself (maniglia). */
#define OGG_BLOCCO      64
/* ! AS LONG AS IT IS (exwin.so 0.020). It was 64 bytes, then 1024 from 24
 * September 2026: a text box held 63 characters, and the browser's address
 * bar could not hold a real address; 1023 was still a ceiling for a long
 * one. Now each object has its own buffer, starting at TESTO_INIZIO and
 * doubling (testo_posto); it stays with the slot when the slot is reused,
 * since free() gives nothing back here. Every object has one, so titolo is
 * never a null pointer. The window server gets whole titles too (wserver
 * 0.013). */
#define TESTO_INIZIO    64

typedef struct {
    unsigned int usato;
    unsigned int maniglia;      /* its own handle: slot + 1 (see OGG_BLOCCO) */
    unsigned int classe;        /* CL_* */
    unsigned int id;            /* per i controlli */
    unsigned int win_id;        /* id lato server, solo per il primo livello */
    ExWindow   padre;         /* 0 = primo livello */
    int          x, y, w, h;
    unsigned int stile;
    char        *titolo;        /* titolo_posti bytes, never 0 (TESTO_INIZIO) */
    unsigned int titolo_posti;
    ExWindowProc  proc;

    /* Solo per il primo livello: i pixel.
     * ! `pix` IS WHERE THE TOOLKIT DRAWS, `zona` IS WHAT THE SERVER READS
     * (29 September 2026). They are two buffers, and a finished rectangle
     * goes from one to the other only when the program says it is finished
     * (presenta(), from ex_update). If the private one could not be had,
     * pix == zona and everything is as before. See presenta(). */
    unsigned int *pix;
    unsigned int *zona;
    unsigned int  passo_px;     /* pixel per riga */
    unsigned int  premuto;      /* il controllo e' giu' */
    unsigned int  sopra;        /* the pointer is over it (0.026, the theme lights it) */
    ExWindow    fuoco;        /* solo per il primo livello: chi ha i tasti */
    /* ! TAB PAST THE LAST CONTROL GOES TO THE CONTENT, for a window that asked
     * (ex_tab_content). Only the top level uses it. */
    unsigned char tab_contenuto;
    /* The top level asked for EXM_CHANGED (ex_notify_changes). */
    unsigned char avvisa_cambi;
    /* The program asked for releases and modifier keys (ex_track_keys). The
     * toolkit asks the server for the long event anyway, for the euro. */
    unsigned char tasti_prog;
    /* (0.043) the server said this top level does not have the keyboard
     * (WIN_EV_FUOCO): no caret in its text boxes. 0 = it has it, or the
     * server is older than 0.028 and never says. */
    unsigned char senza_fuoco;
    unsigned int  cursore;      /* posizione del cursore in una casella */
    /* A text box's selection runs from `ancora` to `cursore`, when c_sel is 1;
     * `vista` is its first character shown (the box scrolls with the caret). */
    unsigned int  ancora;
    unsigned char c_sel;
    unsigned int  vista;

    /* ! IL VALORE DI UN CONTROLLO CHE NE HA UNO, e sono tre campi e non tre
     * strutture a parte. Una spunta e un radio sono acceso o spento; una barra
     * di scorrimento e' «dove sta», «fin dove puo' arrivare» e «quanto se ne
     * vede». Sono dodici byte per oggetto, cioe' meno di un kilobyte in tutto:
     * una tabella laterale come quella della lista o dell'area costerebbe piu'
     * codice di quanto risparmi memoria, e le tabelle laterali esistono per
     * chi ha bisogno di un BUFFER — non per chi ha bisogno di un numero. */
    unsigned int  valore;       /* spunta/radio: 0 o 1. scorrimento: dove sta.
                                 * combo: 1 se la tendina e' aperta. */
    unsigned int  massimo;      /* scorrimento: il valore piu' alto */
    unsigned int  pagina;       /* scorrimento: quanto se ne vede in una volta */

    /* ! CHI STA DAVANTI, FRA I FIGLI DI UN CONTENITORE MDI. Il numero non ha
     * un significato suo: conta solo che sia piu' alto di quello degli altri.
     * Attivare una finestra le da' il prossimo numero di un contatore che
     * sale, e il disegno le mette in fila da quello piu' basso. E' l'unico
     * modo in cui «portala davanti» resta un'operazione da una riga anche
     * quando le finestre sono otto. */
    unsigned int  z;

    /* La sveglia periodica: vedi ex_set_timer(). Zero = nessuna. */
    unsigned int  sveglia_ms;
    unsigned int  sveglia_quando;    /* uptime_ms della prossima */

    /* ! L'ICONA DEL CONTROLLO, e sta QUI e non in una tabella a parte per la
     * stessa ragione del `valore` qui sopra: sono due numeri, non un buffer.
     * Zero vuol dire «nessuna», che e' il caso di quasi tutti i controlli di
     * quasi tutte le finestre. Vedi ex_set_icon(). */
    unsigned int  icona;
    unsigned int  icona_lato;
    /* top level only: the fingerprint of the pointer zones last sent
     * (WIN_MSG_PUNTATORE_ZONE, exwin.so 0.032, voce 139); 0 = none sent */
    unsigned int  punt_impronta;
} Oggetto;

#define CL_FINESTRA     1
#define CL_PULSANTE     2
#define CL_ETICHETTA    3
#define CL_TESTO        4
#define CL_RIQUADRO     5
#define CL_SEPARATORE   6
#define CL_INTESTAZIONE 7
#define CL_TERMINALE    8
#define CL_LISTA        9
#define CL_AREA        10
#define CL_MENU        11
#define CL_SPUNTA      12
#define CL_RADIO       13
#define CL_SCORRI      14
#define CL_COMBO       15
#define CL_TAB         16
#define CL_MDI         17
#define CL_MDIFIGLIO   18
#define CL_IMMAGINE    19
#define CL_VOCEMENU    20   /* 0.029, voce 122: icon button, name beside it, triangle */
#define CL_GRIGLIA     21   /* 0.034, voce 141: rows and columns, griglia.c */
#define CL_ALBERO      22   /* 0.035, voce 140: the tree, albero.c */

/* =============================================================================
 * ! AGGIUNGERE UN CONTROLLO: I SETTE POSTI, E SONO SEMPRE QUESTI
 *
 * La classe e' una stringa e non un enum apposta — aggiungere un controllo non
 * deve voler dire ricompilare chi non lo usa — ma il numero qui sopra serve
 * dentro, e i posti da toccare sono sempre gli stessi. Sono elencati qui una
 * volta sola perche' il modo di sbagliare non e' scrivere male uno di questi
 * sette: e' dimenticarne uno, e accorgersene dal fatto che il controllo si
 * vede ma non si clicca, oppure si clicca ma Tab non ci arriva.
 *
 *   1. il numero CL_* qui sopra
 *   2. classe_da_nome()      la stringa che l'applicazione scrive
 *   3. disegna_oggetto()     come si vede
 *   4. accetta_fuoco()       se i tasti hanno senso per lui
 *   5. tasto_al_fuoco()      quali tasti, se li accetta
 *   6. WIN_EV_MOUSE_GIU/SU   che cosa fa il clic, e che comando manda
 *   7. exwin.h + exwin_esporta.c + exwin_stub.c   le funzioni pubbliche
 *
 * ! E CHI NON HA BISOGNO DI UN BUFFER NON HA BISOGNO DI UNA TABELLA. La lista,
 * l'area e il terminale hanno una tabella laterale perche' hanno megabyte di
 * roba dentro; la spunta, il radio e la barra hanno tre interi, e stanno in
 * Oggetto. Le voci di un combo o di una barra di tab stanno in una tabella
 * piccola (Voci, qui sotto): stringhe che crescono a richiesta, non un
 * documento con le sue righe e il suo cursore.
 * ============================================================================= */

/* =============================================================================
 * IL TERMINALE — una shell dentro una finestra
 *
 * ! LA SHELL PARLA CON UNA PIPE, NON CON IL tty DELLA CONSOLE, ed e' tutto il
 * punto. Una shell che legge dal descrittore 0 della console si contende la
 * tastiera con chiunque altro stia su quella console — ed e' il difetto che ha
 * tenuto il server grafico senza tasti per una serata. Dietro una pipe quella
 * domanda non esiste: i tasti li da' il server alla finestra col fuoco, e da
 * li' vanno nella pipe di QUELLA shell.
 *
 * ! MA UNA PIPE NON E' UN tty, e va detto perche' si vede subito: non ha eco,
 * non ha Backspace, non ha Ctrl+C. Quelle cose le fa la line discipline, e
 * dietro una pipe non c'e' nessuna line discipline. Quindi le fa QUESTO
 * controllo: si scrive nella griglia mentre si batte, e alla shell si manda
 * solo la riga finita.
 *
 * ! IL Ctrl+C NON C'E', e non e' una dimenticanza da nascondere: mandare un
 * segnale attraverso una pipe non si puo', e finche' non c'e' un modo di
 * chiedere al kernel «interrompi quel processo» una shell in finestra non si
 * interrompe. Chi la usa deve saperlo.
 * ========================================================================== */
#define TERM_INIZIO     4       /* terminals: the first slots, then doubling */

typedef struct {
    unsigned int usato;
    ExWindow   ogg;
    int          fd_in;         /* noi scriviamo qui, la shell legge */
    int          fd_out;        /* la shell scrive qui, noi leggiamo */
    int          pid;
    unsigned int cols, righe;
    char        *griglia;
    unsigned int cx, cy;
    /* ! LA RIGA IN COSTRUZIONE NON STA PIU' QUI: sta nel pty, dove la tiene la
     * disciplina di linea. Erano i due campi che facevano di questo controllo
     * una line discipline scritta a mano — vedi term_tasto(). */
    /* 0 text, 1 after ESC, 2 inside a CSI, 4/5 an OSC or DCS (to BEL or
     * ST), 6/7 a charset's designator (0.046) */
    int          ansi;
    /* (0.046) xterm: each cell's look next to its letter (TA_*), the other
     * screen (?1049), the pen, the saved cursor, the region, the modes, the
     * CSI being read, the tab stops (one per column) */
    uint32_t    *attr;
    char        *alt_g;
    uint32_t    *alt_a;
    int          alt_su;
    uint32_t     cur_attr;
    unsigned int s_cx, s_cy;
    uint32_t     s_attr;
    int          s_g0, s_awm;
    unsigned int rtop, rbot;
    int          awm, cur_vis, decckm, irm, g0_linee, wrap;
    int          mouse, mouse_sgr;      /* 0, 1000, 1002, 1003; ?1006 */
    int          par[16];
    unsigned int npar;
    int          privata, maggiore;
    char         par_c;
    unsigned char *tab;
    unsigned int tab_n;
    unsigned int m_ult;                 /* the cell of the last motion report */
    int          m_giu;                 /* a button down, reported */
    /* ! IL PROGRAMMA DENTRO PUO' USCIRE, e prima non lo diceva nessuno: la
     * finestra restava aperta con dentro una shell morta. `finito` lo segna,
     * `detto` fa si' che l'applicazione lo senta UNA volta sola — un
     * EXM_TERM_EXITED a ogni giro del ciclo sarebbe un fiume. */
    int          finito;
    int          detto;
    /* (0.031) mouse selection: cells sa..sb (row*cols+col, either order),
     * sel 1 = pressed, 2 = shown. Copied on release, as in xterm. */
    int          sel;
    unsigned int sa, sb;
} Terminale;

/* =============================================================================
 * ! THE TABLES OF THE CONTROLS GROW (exwin.so 0.020, voce 42): terminals,
 * lists, combos and tabs, text areas, menus. They were 4, 4, 6, 2 and 2 per
 * program, and the next one was simply not created. Each table is now an
 * array of POINTERS that doubles when full; the structures themselves are
 * allocated once and never move (pointers to them are kept), and a free slot
 * keeps its buffers for the next control, as before: free() in this system
 * gives nothing back.
 * ============================================================================= */
static int ptab_cresci(void ***tab, unsigned int *posti, unsigned int inizio,
                       unsigned int byte)
{
    unsigned int n = *posti ? *posti * 2u : inizio, k;
    void       **v = (void **)realloc(*tab, n * sizeof(void *));

    if (!v) return -1;
    *tab = v;
    for (k = *posti; k < n; k++) {
        v[k] = calloc(1, byte);
        if (!v[k]) break;
    }
    if (k == *posti) return -1;
    *posti = k;
    return 0;
}

/* Room for a text of `lung` bytes plus the zero in o->titolo. 0 = no memory:
 * the text stays as it was. */
static int testo_posto(Oggetto *o, unsigned int lung)
{
    unsigned int posti;
    char        *n;

    if (lung + 1 <= o->titolo_posti) return 1;
    posti = o->titolo_posti ? o->titolo_posti : TESTO_INIZIO;
    while (posti < lung + 1) posti *= 2u;
    n = (char *)realloc(o->titolo, posti);
    if (!n) return 0;
    if (!o->titolo_posti) n[0] = '\0';
    o->titolo = n;
    o->titolo_posti = posti;
    return 1;
}

/* o->titolo = s, as much of it as memory allows. */
static void testo_metti(Oggetto *o, const char *s)
{
    unsigned int l = (unsigned int)strlen(s);

    if (!testo_posto(o, l)) l = o->titolo_posti - 1;
    memcpy(o->titolo, s, l);
    o->titolo[l] = '\0';
}

/* A scratch buffer of at least `serve` bytes, kept between calls: one static
 * pair per place that needs one, never shared between two of them. */
static char *buf_cresci(char **b, unsigned int *posti, unsigned int serve)
{
    if (serve > *posti) {
        unsigned int p = *posti ? *posti : TESTO_INIZIO;
        char        *n;

        while (p < serve) p *= 2u;
        n = (char *)realloc(*b, p);
        if (!n) return 0;
        *b = n;
        *posti = p;
    }
    return *b;
}

static Terminale  **g_term = 0;
static unsigned int g_term_posti = 0;

/* =============================================================================
 * LA LISTA A SCORRIMENTO — CL_LISTA
 *
 * ! TRE APPLICAZIONI SE L'ERANO DISEGNATA A MANO prima che esistesse: l'elenco
 * del file manager, quello del dialogo Apri/Salva, e l'area dell'editor che e'
 * la stessa cosa con dentro del testo. Tre volte vuol dire che il pezzo
 * mancante e' nel toolkit, non nelle applicazioni.
 *
 * ! LO STATO STA IN UNA TABELLA A PARTE, come per il terminale, e per la
 * stessa ragione: `Oggetto` e' una struttura fissa uguale per tutte le classi,
 * e allargarla per la lista vorrebbe dire farla pagare anche a un separatore.
 * `lista_di()` la trova dall'oggetto, esattamente come `term_di()`.
 *
 * ! LE VOCI SONO UN BLOCCO SOLO, non una voce per malloc. free() non
 * restituisce niente: allocare e liberare a ogni cambio di directory
 * perderebbe memoria per sempre. Si alloca una volta alla creazione, e si
 * riusa.
 * ============================================================================= */
#define LISTA_INIZIO     4      /* lists: the first slots, then doubling */
/* ! A LIST GROWS, since 24 September 2026: it starts with LISTA_VOCI_PRIMA
 * rows and doubles when full. It was a fixed 512, and past that
 * ex_list_add() said no — an archive of 3000 files, or a big directory,
 * showed its first 512 and nothing said the rest was missing on the screen.
 * Then the doubling stopped at 65536 rows; since exwin.so 0.020 it stops only
 * where memory does. And a row is as long as its text: the rows start
 * LISTA_TESTO_INIZIO wide (it was the fixed width, and a longer name was
 * cut), and a longer one doubles the width of all of them (lista_larg). */
#define LISTA_VOCI_PRIMA 512
#define LISTA_TESTO_INIZIO 64
#define LISTA_RIGA_H     16
#define LISTA_CAR_W       8    /* il passo del carattere: vedi ex_draw_text */

/* ! LA CORSIA DELLE ICONE E' LARGA DUE CARATTERI ESATTI, e non «quanto serve».
 * Chi incolonna a mano sopra una lista — il file manager con le sue quattro
 * colonne — calcola le posizioni in CARATTERI: una corsia larga diciotto pixel
 * sposterebbe le righe di due caratteri e un quarto, e l'intestazione non
 * starebbe piu' sopra la colonna che nomina. Due caratteri si sommano a mano e
 * tornano. L'icona e' di quattordici pixel dentro i sedici, cosi' resta
 * un'aria di un pixel per parte. */
#define LISTA_ICONA_CAR   2
#define LISTA_ICONA_LATO 14

typedef struct {
    unsigned int usato;
    ExWindow   ogg;
    char        *voci;                  /* cap * larg */
    unsigned int cap;                   /* how many rows fit now */
    unsigned int larg;                  /* bytes per row, the zero included */
    unsigned int n;                     /* quante ce ne sono */
    unsigned int sel;                   /* quale e' scelta */
    unsigned int primo;                 /* la prima visibile */
    unsigned int righe;                 /* quante ne stanno */

    /* ! UN'ICONA PER RIGA, E ZERO VUOL DIRE NESSUNA. Sono due kilobyte per
     * lista — quattro numeri ogni cinquecentododici righe — contro il
     * buffer dei testi che ne occupa trentadue: e' il caso in cui una
     * tabella laterale costerebbe piu' codice di quanto risparmi.
     *
     * ! E STANNO QUI E NON NEL TESTO. Mettere il percorso dell'icona dentro
     * la riga vorrebbe dire rileggere e ridecodificare un file a ogni
     * disegno della lista, cioe' a ogni scorrimento. Qui c'e' il numero di
     * un'icona gia' aperta. */
    ExIcon     *ic;                    /* cap of them */

    /* LA SCELTA MULTIPLA (29 settembre 2026, @LISTA-MULTI): accesa da
     * ex_list_set_multiselect. `segni` ha un byte per riga (cap), 1 = scelta; `sel`
     * resta la riga «corrente», quella del cursore; `ancora` e' dove comincia
     * uno Shift+clic. */
    int           multi;
    unsigned char *segni;
    unsigned int  ancora;
    unsigned int  trascina_n;           /* ex_list_set_drag_count, 0 = segni */
    /* (0.038) the rubber band of a multiple-choice list: it starts from the
     * empty space under the rows, and from a row at text column
     * elastico_col - 1 or further (ex_list_set_rubber_column; 0 = only
     * from the empty space) */
    int           elastico_col;
    /* (0.038, voce 127) rows dragged from another list may be dropped
     * here: the row under the pointer lights up while they travel */
    int           accetta;
    /* (0.039, voce 145) THE ICON VIEW: vista = 0 rows, else the icons' side
     * (48: icon above the name, 16: icon beside it), cells in a grid of
     * `colonne` per line. Then `primo` and `righe` count LINES of cells, not
     * rows - so the bar, the wheel and the page keys work unchanged on
     * lista_linee() */
    int           vista;
    unsigned int  colonne;
} Lista;

#define LISTA_CELLA_GRANDE_W 88         /* 48 px: 11 characters of name */
#define LISTA_CELLA_PICCOLA_W 176       /* 16 px: icon and 19 characters */

static int lista_cella_w(const Lista *L)
{
    return L->vista >= 32 ? LISTA_CELLA_GRANDE_W : LISTA_CELLA_PICCOLA_W;
}

/* a line's height: a row, or a cell (icon, two lines of name, air) */
static int lista_alto(const Lista *L)
{
    if (!L->vista) return LISTA_RIGA_H;
    return L->vista >= 32 ? L->vista + 6 + 2 * LISTA_RIGA_H + 4 : LISTA_RIGA_H + 4;
}

static unsigned int lista_linee(const Lista *L)
{
    if (!L->vista || L->colonne == 0) return L->n;
    return (L->n + L->colonne - 1) / L->colonne;
}

/* how many lines and cells fit in w x h; the bar's place is always kept in
 * the icon view, or the cells would move when it comes */
static void lista_geometria(Lista *L, int w, int h)
{
    if (!L->vista) {
        L->righe = (unsigned int)(h / LISTA_RIGA_H);
    } else {
        int c = (w - 4 - 14) / lista_cella_w(L);       /* 14 = AREA_BARRA, defined later */
        L->colonne = c > 0 ? (unsigned int)c : 1;
        L->righe   = (unsigned int)((h - 4) / lista_alto(L));
    }
    if (L->righe == 0) L->righe = 1;
}

static Lista      **g_lista = 0;
static unsigned int g_lista_posti = 0;

/* =============================================================================
 * LE VOCI DI UN COMBO O DI UNA BARRA DI TAB — CL_COMBO, CL_TAB
 *
 * ! SONO DUE CONTROLLI DIVERSI CON LO STESSO CONTENUTO: un elenco corto di
 * stringhe corte, con una scelta. Il combo lo mostra chiuso e apre una tendina;
 * la barra di tab le mostra tutte in fila. Quel che cambia e' il disegno e il
 * clic, non cio' che tengono dentro — e due tabelle uguali sarebbero due
 * tabelle da tenere d'accordo.
 *
 * ! E NON RIUSANO QUELLA DELLA LISTA, che tiene 512 voci da 64 caratteri
 * chieste con malloc: sono 32 KB per un elenco a discesa di cinque valori, e in
 * un pannello di proprieta' i combo sono molti. Here the rows start at
 * VOCI_N_INIZIO and double (exwin.so 0.020; they were 32, fixed): a combo of
 * five values costs 256 bytes, and the buffer stays with the slot, so an
 * allocator that does not free loses nothing in create-destroy rounds.
 * ============================================================================= */
#define VOCI_INIZIO      6      /* combos and tabs: the first slots, then doubling */
#define VOCI_N_INIZIO    8      /* entries per control: the first, then doubling (were 32) */
#define VOCI_RIGA_H     16      /* l'altezza di una riga nella tendina */
/* (voce 175) a drop-down shows at most this many rows and scrolls the rest:
 * a look, not a limit - the entries are as many as memory holds. 7896
 * comuni in one tall column ran 126000 pixels off the window, unreachable. */
#define VOCI_TENDINA_RIGHE 16
#define VOCI_BARRA      16      /* the drop-down's scroll bar, when it has one */

typedef struct {
    unsigned int usato;
    ExWindow   ogg;
    unsigned int n;
    unsigned int sel;
    /* (voce 175) one malloc'd string per entry, any length: they were rows of
     * 32 bytes and a comune like "San Valentino in Abruzzo Citeriore" lost
     * its tail. The pointer table is kept when the slot is reused. */
    char       **testo;                 /* testo_posti pointers */
    unsigned int testo_posti;
    unsigned int cima;                  /* the drop-down's first visible row */
    unsigned int segui;                 /* 1: bring the choice into view at the next drawing */
    /* LE SCHEDE DI DOCUMENTI (29 settembre 2026, @TOOLKIT-SCHEDE): una X su
     * ogni linguetta, le frecce quando non ci stanno tutte (`primo` e' la
     * prima che si vede), Ctrl+Tab e Ctrl+W dalla finestra intera. Vedi
     * ex_items_as_tabs(). */
    unsigned int schede;
    unsigned int primo;
} Voci;

#define TAB_CHIUDI_W    14      /* la X in fondo a una linguetta */
#define TAB_FRECCIA_W   16
#define TAB_LARG_MAX   180      /* una scheda non e' piu' larga di cosi' */

static Voci       **g_voci = 0;
static unsigned int g_voci_posti = 0;

/* ! UNA TENDINA APERTA PER VOLTA, IN TUTTO IL PROGRAMMA. Due tendine aperte
 * insieme non le apre nessuno apposta, e se capitasse per un difetto sarebbero
 * due rettangoli sovrapposti in cui il clic finisce in quello sbagliato. Con un
 * handle solo la domanda «quale?» non esiste. */
static ExWindow g_combo_aperto = 0;
static int      g_combo_presa = -1;  /* (14/12) where the drop-down's thumb was taken, -1 none */

/* A che punto del cursore si e' posato il dito: senza, il cursore salterebbe
 * col suo inizio sotto il puntatore al primo pixel di trascinamento. */
static int g_scorri_presa = 0;

/* La finestra MDI che si sta trascinando, e dove la si e' presa. */
static ExWindow g_mdi_trascina = 0;
static int        g_mdi_dx = 0, g_mdi_dy = 0;

/* (0.036, voce 142) The MDI child taken by a side or a corner, as the server
 * does for windows: a band MDI_FASCIA px outside its frame, the edge follows
 * the pointer's motion from the press. Only children with EX_RESIZABLE, the
 * same rule as top-level windows; EXM_SIZE to the child on release. */
#define MDI_FASCIA       4
#define MDI_ANGOLO      14
#define LATO_S           1
#define LATO_D           2
#define LATO_A           4
#define LATO_B           8
static ExWindow     g_mdi_ridim = 0;
static unsigned int g_mdi_lati = 0;
static int          g_mdi_px = 0, g_mdi_py = 0;
static int          g_mdi_x0 = 0, g_mdi_y0 = 0, g_mdi_w0 = 0, g_mdi_h0 = 0;

/* =============================================================================
 * L'AREA DI TESTO MULTIRIGA — CL_AREA
 *
 * ! E' LA TERZA COSA CHE L'EDITOR SI DISEGNAVA DA SE'. Un'area di testo non e'
 * una lista con dentro delle righe: ha un cursore che si muove in due
 * direzioni, si scorre anche in orizzontale, e i tasti la CAMBIANO invece di
 * limitarsi a sceglierne una riga. Ma il grosso — quali righe si vedono, dove
 * sta il cursore, come si insegue — e' identico in ogni editor mai scritto, e
 * scriverlo in ogni applicazione e' scriverlo male tre volte.
 *
 * ! LA GRIGLIA E' UN BLOCCO SOLO, E RADDOPPIA (exwin.so 0.020). L'allocatore
 * di EX-OS e' a bump su sbrk e free() non restituisce niente: righe
 * riallocate a ogni tasto premuto perderebbero memoria per sempre. So the
 * text is one grid of rows x columns, and it starts at 512 x 200; up to 0.019
 * that was also the ceiling (the 513th line of a file was refused, and a
 * key on a full line ignored). Now a full area doubles its rows, and a line
 * that does not fit doubles the columns (area_righe_posto, area_col_posto):
 * doubling keeps the memory lost to the old blocks below the size of the
 * last one.
 * ============================================================================= */
#define AREA_INIZIO     2       /* text areas: the first slots, then doubling */
#define AREA_RIGHE_INIZIO 512   /* the grid it starts with, then doubling */
#define AREA_COL_INIZIO   200
#define AREA_RIGA_H     16
#define AREA_CAR_W      8

/* =============================================================================
 * ! «areacodice» E' LA STESSA AREA CON UN'ALTRA CAPIENZA E UN COLORITORE, e
 * non e' un secondo controllo. Un editor di sorgenti ha il cursore che si muove
 * in due direzioni, la selezione, gli appunti, il clic che posiziona: sono le
 * stesse mille righe gia' scritte per l'area di testo, e una seconda copia
 * sarebbe una copia da tenere d'accordo per sempre — la ragione per cui questa
 * libreria esiste.
 *
 * Cambiano due cose, e sono tutt'e due NUMERI dell'istanza:
 *
 *   la capienza   512x200 per un'area di testo, 3000x240 per un sorgente
 *                 (to start with: both double, see above)
 *   il coloritore un gancio, che l'area di testo non ha e il codice si'
 *
 * ! LA CAPIENZA E' PER ISTANZA E NON PIU' UNA COSTANTE, ed e' il motivo per cui
 * si e' potuto fare cosi'. Prima area_riga() moltiplicava per una costante (AREA_COL_MAX):
 * adesso moltiplica per A->col_max, e la stessa funzione serve tutt'e due.
 *
 * ! 3000 RIGHE DA 240 COLONNE SONO 720 KB, chiesti una volta alla creazione.
 * La griglia rettangolare spreca — una riga di codice ne occupa quaranta e ne
 * paga 240 — ma l'allocatore di EX-OS e' a bump e free() non restituisce
 * niente: righe di lunghezza variabile riallocate a ogni tasto perderebbero
 * memoria per sempre. E' la stessa scelta dell'area di testo, con i numeri
 * portati alla misura di un sorgente vero.
 *
 * ! CHI SUPERA LA MEMORIA LO SA: ex_textarea_add_line rende 0 quando l'area
 * non puo' crescere, e chi carica un file DEVE guardarlo — caricarne meta' e
 * poi salvarlo cancellerebbe il resto senza averlo mai mostrato.
 * ============================================================================= */
#define CODICE_RIGHE_INIZIO 3000
#define CODICE_COL_INIZIO    240

/* The colours of a whole line go in ruoli_buf(), which grows with the widest
 * area; the drawing buffers grow with the widest area shown (exwin.so 0.021:
 * they were 256 columns on the stack). */

typedef struct {
    unsigned int usato;
    ExWindow   ogg;
    char        *testo;                 /* righe_max * col_max */
    unsigned int righe_max, col_max;    /* la capienza di QUESTA area */
    unsigned int n;                     /* quante righe ci sono (>= 1) */
    unsigned int cx, cy;                /* il cursore */
    unsigned int top, left;             /* la prima riga e colonna visibili */
    unsigned int tab;                   /* tab stop every `tab` columns; 0/1 = one column */
    unsigned int righe, cols;           /* quante ne stanno a video */
    int          modificato;
    /* ! LA SELEZIONE E' UN'ANCORA PIU' IL CURSORE, e non due estremi ordinati.
     * Tenendo «da qui a qui» ordinato si perde da quale parte si sta
     * allargando, e Shift+Sinistra dopo Shift+Destra restringerebbe dal lato
     * sbagliato. L'ordine si fa quando serve, in area_sel_ordina(). */
    int          sel;                   /* 1 = c'e' un'ancora posata */
    unsigned int ax, ay;                /* dove l'ancora e' stata posata */

    /* =====================================================================
     * ! IL COLORITORE NON STA NELLA LIBRERIA, STA IN CHI SA LA LINGUA. Questo
     * controllo sa DISEGNARE del testo colorato; quali parole siano chiavi e
     * dove finisca un commento lo sa chi scrive l'editor. Un gancio invece di
     * una regola incorporata vuol dire che lo stesso controllo serve al C, a
     * un file di configurazione e — il giorno che ci sara' — all'editor RTF,
     * che i suoi colori se li tiene per conto suo invece di dedurli.
     *
     * ! E LO STATO DI FINE RIGA SI TIENE, UNO PER RIGA. Un commento a blocco
     * comincia in una riga e finisce in un'altra: per colorare la riga 900
     * bisogna sapere come e' finita la 899. Ricalcolare da capo a ogni
     * ridisegno vorrebbe dire tremila chiamate per ogni tasto premuto; qui si
     * ricalcola solo da dove il testo e' cambiato in giu', e `stati_validi`
     * dice fin dove la catena e' buona.
     * ================================================================= */
    ExHighlighter       colora;
    void          *colora_dato;
    unsigned char *stato;               /* uno per riga, o 0 se non si colora */
    unsigned int   stati_validi;        /* quante righe di `stato` valgono */
    unsigned int   numeri;              /* (voce 176) 1: line numbers on the left */
    /* (0.048) a code editor's helper (excodice.so): sees every key before and
     * after the area; the box and the tip it asks for are drawn by the area */
    ExAreaHook     gancio;
    void          *gancio_dato;
    int            pop_su, tip_su;      /* this area shows them (g_pop, g_tip) */
} Area;

static Area       **g_area = 0;
static unsigned int g_area_posti = 0;

/* =============================================================================
 * IL MENU A TENDINA — CL_MENU
 *
 * ! LA TENDINA SI DISEGNA DENTRO LA ZONA DI PIXEL DELLA FINESTRA, e non e' un
 * ripiego: e' la conseguenza di come e' fatto questo sistema. Una tendina che
 * possa uscire dal bordo dovrebbe essere una FINESTRA a se' — una zona di
 * memoria condivisa in piu' per ogni menu aperto, un giro di richieste al
 * server ogni volta che si preme «File», e la domanda «chi la chiude se il
 * programma muore mentre e' aperta?». Dentro la finestra, invece, non esiste
 * nessuna di queste domande: la tendina e' pixel come tutto il resto, e quando
 * il programma muore se ne va con la sua finestra.
 *
 * ! IL PREZZO E' DICHIARATO: una tendina piu' alta della finestra viene
 * TAGLIATA, e una piu' larga dello spazio a destra si sposta a sinistra invece
 * di uscire. Con finestre da 480 pixel in su e menu di dieci voci non capita;
 * il giorno che capitera' sara' perche' il menu e' diventato troppo lungo, e
 * la risposta giusta sara' accorciarlo.
 *
 * ! E LA SCELTA ARRIVA COME EXM_COMMAND, con lo stesso id di un pulsante. Non
 * e' pigrizia: premere «Salva» nella barra dei pulsanti e sceglierlo dal menu
 * File sono LA STESSA DECISIONE presa in due modi, e chi scrive
 * l'applicazione non deve imparare due meccanismi per sentirla. E' la stessa
 * regola dell'Invio su una lista.
 * ============================================================================= */
#define MENU_INIZIO      2      /* windows with a menu: the first slots, then doubling */
/* Titles, entries per drop-down and side drop-downs start from these and
 * double (exwin.so 0.020). They were 6, 16 and 4, fixed: on 26 September the
 * editor's «Modifica» reached 13 with find and replace, and the entries went
 * from 12 to 16 by hand, because the thirteenth would have been dropped in
 * silence. */
#define MENU_TITOLI_INIZIO 6
#define MENU_VOCI_INIZIO   16
#define MENU_TESTO_MAX   28
#define MENU_RIGA_H      16
#define MENU_BARRA_H     20

typedef struct {
    char         testo[MENU_TESTO_MAX];
    unsigned int id;                    /* 0 = separatore */
    int          sub;                   /* >= 0: apre la tendina laterale sub */
    /* 0 = a plain entry; 1 = one with a check mark, off; 2 = on
     * (ex_menu_check, 30 September 2026) */
    unsigned char spunta;
    unsigned char spento;               /* 1 = grey, chooses nothing (ex_menu_enable, 0.022) */
} MenuVoce;

/* ! LE TENDINE LATERALI (27 settembre 2026, per Calctor): una voce che ne
 * apre un'altra di fianco. Si scrivono col titolo «Opzioni/Modalita»: la voce
 * «Modalita» nasce in «Opzioni», e quel che si aggiunge li' va nella tendina
 * laterale. Un livello solo — una tendina dentro una tendina dentro una
 * tendina e' un menu che nessuno ritrova. L'id della voce che apre e' questo:
 * non arriva mai all'applicazione. */
#define MENU_SUB_INIZIO  4
#define MENU_ID_SUB      0xFFFFFFFFu

typedef struct {
    char         nome[MENU_TESTO_MAX];
    int          x, w;                  /* dove sta nella barra */
    unsigned int n;
    MenuVoce    *voce;                  /* posti entries, kept on reuse */
    unsigned int posti;
} MenuTitolo;

typedef struct {
    unsigned int usato;
    ExWindow   ogg;
    unsigned int n;
    MenuTitolo  *titolo;                /* titoli_posti, kept on reuse */
    unsigned int titoli_posti;
    int          aperto;                /* quale tendina, -1 = nessuna */
    int          sotto;                 /* quale voce evidenziata, -1 = nessuna */
    unsigned int nsub;
    MenuTitolo  *sub;                   /* le tendine laterali (sub_posti) */
    unsigned int sub_posti;
    int          sub_aperta;            /* quale, -1 = nessuna */
    int          sub_sotto;             /* la voce evidenziata dentro */
} Menu;

static Menu       **g_menu = 0;
static unsigned int g_menu_posti = 0;

/* Room for one more entry in T: the entries double. 0 = no memory. */
static int menu_voce_posto(MenuTitolo *T)
{
    unsigned int posti;
    MenuVoce    *v;

    if (T->n < T->posti) return 1;
    posti = T->posti ? T->posti * 2u : MENU_VOCI_INIZIO;
    v = (MenuVoce *)realloc(T->voce, (size_t)posti * sizeof(MenuVoce));
    if (!v) return 0;
    T->voce  = v;
    T->posti = posti;
    return 1;
}

/* A new, empty title at the end of tab[0..*n), growing the array. A place
 * used before keeps its entries buffer: free() gives nothing back here. */
static MenuTitolo *menu_titolo_nuovo(MenuTitolo **tab, unsigned int *n,
                                     unsigned int *posti, unsigned int inizio)
{
    MenuTitolo  *T;
    MenuVoce    *v;
    unsigned int p;

    if (*n >= *posti) {
        unsigned int np = *posti ? *posti * 2u : inizio;
        MenuTitolo  *nt = (MenuTitolo *)realloc(*tab, (size_t)np * sizeof(MenuTitolo));

        if (!nt) return 0;
        memset(nt + *posti, 0, (size_t)(np - *posti) * sizeof(MenuTitolo));
        *tab   = nt;
        *posti = np;
    }
    T = &(*tab)[(*n)++];
    v = T->voce;
    p = T->posti;
    memset(T, 0, sizeof(*T));
    T->voce  = v;
    T->posti = p;
    return T;
}


static Oggetto    **g_ogg_blocchi = 0;     /* blocks of OGG_BLOCCO objects */
static unsigned int g_ogg_nblocchi = 0;
static unsigned int g_ogg_posti = 0;       /* = g_ogg_nblocchi * OGG_BLOCCO */
#define OGG(i) (&g_ogg_blocchi[(unsigned int)(i) / OGG_BLOCCO][(unsigned int)(i) % OGG_BLOCCO])

/* One block more. The list of blocks may move (it holds only pointers); the
 * blocks never do. 0 = done. */
static int ogg_cresci(void)
{
    Oggetto **l = (Oggetto **)realloc(g_ogg_blocchi,
                                      (g_ogg_nblocchi + 1u) * sizeof(Oggetto *));
    Oggetto  *b;

    if (!l) return -1;
    g_ogg_blocchi = l;
    b = (Oggetto *)calloc(OGG_BLOCCO, sizeof(Oggetto));
    if (!b) return -1;
    g_ogg_blocchi[g_ogg_nblocchi++] = b;
    g_ogg_posti += OGG_BLOCCO;
    return 0;
}

/* ! IL CONTROLLO CHE HA PRESO IL BOTTONE GIU' SE LO TIENE FINO AL SU, e non si
 * ricerca a ogni movimento. Cercandolo sotto il puntatore, chi trascina la
 * selezione oltre il bordo dell'area la vedrebbe passare al controllo accanto
 * — e con essa il cursore. Il trascinamento appartiene a chi l'ha cominciato,
 * che e' la stessa regola che il server applica alle finestre. */
static ExWindow g_trascinato = 0;

/* ! IL PULSANTE TENUTO GIU', e serve perche' il comando parte al RILASCIO.
 * Fra la pressione e il rilascio il puntatore puo' uscire dal pulsante, e in
 * quel caso il comando non deve partire: senza ricordarsi QUALE fosse, al
 * rilascio non ci sarebbe modo di sapere se si sta alzando il dito dallo
 * stesso pulsante su cui lo si era posato. Vedi WIN_EV_MOUSE_SU. */
static ExWindow g_premuto = 0;

/* ! LA RIGA SCELTA QUANDO IL DITO E' SCESO, per sapere al rilascio se il
 * trascinamento l'ha cambiata. Senza, chi sceglie una voce trascinando invece
 * che cliccando non lo direbbe a nessuno: la lista si vedrebbe cambiare la
 * barra blu e l'applicazione resterebbe ferma su quella di prima. */
static unsigned int g_tras_sel = 0;

/* (0.038) THE RUBBER BAND OF A LIST (voce 129; the user: "la selezione con
 * il mouse dove crea un quadrato che allargandosi seleziona tutti file e
 * cartelle che tocca il quadrato"). One at a time, like every drag here:
 * the anchor in the list's own coordinates (y counted from its first row,
 * so it stays put while the list scrolls), the pointer in the window's, the
 * choice as it was before (Ctrl adds to it), and whether the pointer moved
 * at all - a press that does not move is a click. */
static int            g_el_attivo = 0;
static int            g_el_ax, g_el_ay;        /* anchor: x in the control, y from row 0 */
static int            g_el_px, g_el_py;        /* pointer, window coordinates */
static int            g_el_mosso = 0;
static unsigned int   g_el_mod = 0;
static unsigned int   g_el_riga = 0;           /* the row pressed, for a click */
static unsigned char *g_el_base = 0;
static unsigned int   g_el_base_n = 0;
static void elastico_disegna(Oggetto *o, Lista *L, int x, int y);

/* (0.038, voce 127; the user: "quando il puntatore si sposta su una directory
 * questa venisse selezionata con un colore piu chiaro della selezione
 * normale cosi da capire su quale percorso sta agendo") the row of a list
 * that accepts drops, under the dragged rows: lit, not chosen - the choice
 * of that list does not change, and it goes dark when the pointer leaves or
 * the rows are let go. */
static ExWindow     g_meta_lista = 0;
static unsigned int g_meta_riga  = 0;
/* (0.038, D12 of 3/12/2026) since when that row is lit, and whether the
 * program was told: after a second still, EXM_DROP_HOVER (a closed folder of
 * the tree opens, as in Windows) */
static unsigned int g_meta_t     = 0;
static int          g_meta_detto = 0;
static ExWindow controllo_in(ExWindow padre, int x, int y);

/* =============================================================================
 * IL DOPPIO CLIC — riconosciuto qui, non dal server
 *
 * ! DUE CLIC SONO UN DOPPIO CLIC SOLO PER CHI LI INTERPRETA. Il server manda
 * pressioni e rilasci: quanto vicini debbano essere per «contare come uno» e'
 * una convenzione dell'interfaccia, non un fatto dell'hardware. Metterla nel
 * server vorrebbe dire un messaggio in piu' per ogni clic in una mailbox
 * profonda quattro, e una soglia unica imposta a tutti; qui costa due
 * variabili e un confronto, e ogni programma ne ha una copia sua, perche' i
 * dati di una libreria condivisa sono per processo (vedi il commento sugli
 * appunti piu' su).
 *
 * ! MA L'OROLOGIO NON E' QUELLO DI QUI, ED E' LA PARTE CHE COSTA. La prima
 * versione chiamava uptime_ms() al momento in cui l'evento veniva letto, e non
 * funzionava mai proprio dove serviva: al primo clic su una directory il file
 * manager LEGGE la directory — da un CD sono anche tre decimi di secondo — e
 * quel lavoro finiva dentro l'intervallo misurato. Due clic svelti risultavano
 * lenti, e dai pixel si vedeva solo «il doppio clic non fa niente». L'ora la
 * scrive il server dentro l'evento, nell'istante in cui il clic e' avvenuto:
 * vedi WinEvento in win_proto.h. Qui resta la SOGLIA, che e' una convenzione
 * dell'interfaccia e sta bene dov'e'.
 *
 * La risoluzione vera di quell'ora e' il tick del PIT, 10 ms: dentro una
 * soglia di 400 e' un errore del due e mezzo per cento, irrilevante rispetto
 * alla mano di chi clicca.
 *
 * ! LA DISTANZA CONTA QUANTO IL TEMPO. Due clic rapidi in due punti lontani
 * sono due decisioni diverse: chi sceglie una voce e subito dopo un'altra non
 * ha chiesto di aprire niente. Quattro pixel e' quanto si muove un mouse
 * mentre si preme di nuovo senza volerlo.
 * ============================================================================= */
#define DOPPIO_MS       400
#define DOPPIO_PIX      4

static unsigned int g_clic_ms = 0;
static int          g_clic_x = 0, g_clic_y = 0;
static ExWindow   g_clic_ogg = 0;

static int doppio_clic(ExWindow c, int x, int y, unsigned int ora)
{
    int          dx  = x - g_clic_x;
    int          dy  = y - g_clic_y;
    int          si;

    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;

    si = (g_clic_ogg == c) && (ora - g_clic_ms < DOPPIO_MS) &&
         (dx <= DOPPIO_PIX) && (dy <= DOPPIO_PIX);

    /* ! DOPO UN DOPPIO SI RICOMINCIA DA CAPO, e non e' pignoleria: senza
     * azzerare, un terzo clic vicino diventerebbe un secondo doppio clic e un
     * quarto un terzo — battere velocemente su una directory la aprirebbe piu'
     * volte di quante se ne sono chieste. */
    if (si) { g_clic_ogg = 0; g_clic_ms = 0; }
    else    { g_clic_ogg = c; g_clic_ms = ora; g_clic_x = x; g_clic_y = y; }

    return si;
}

static int     g_server = -1;
static int     g_uscita = 0;
static int     g_codice = 0;

/* -----------------------------------------------------------------------------
 * Servizio interno
 * --------------------------------------------------------------------------- */
static Oggetto *ogg(ExWindow f)
{
    if (f == 0 || f > g_ogg_posti) return 0;
    if (!OGG(f - 1)->usato) return 0;
    return OGG(f - 1);
}

/* Le tre della lista stanno QUI e non accanto alla sua tabella: usano ogg()
 * e la tabella degli oggetti, dichiarati poco sopra. */
/* Le funzioni dell'area, accanto a quelle della lista e per la stessa ragione:
 * usano ogg() e la tabella degli oggetti. */
static Area *area_di(const Oggetto *o)
{
    int i;
    ExWindow h = (ExWindow)(o->maniglia);

    for (i = 0; i < (int)g_area_posti; i++)
        if (g_area[i]->usato && g_area[i]->ogg == h) return g_area[i];
    return 0;
}

static Area *area_da_h(ExWindow f)
{
    Oggetto *o = ogg(f);
    return o ? area_di(o) : 0;
}

static char *area_riga(Area *A, unsigned int r)
{
    return &A->testo[r * A->col_max];
}

/* Room for one more row: the grid doubles its rows, the end-of-line states
 * with it (losing those only means colouring from scratch). 0 = no memory. */
static int area_righe_posto(Area *A)
{
    unsigned int righe;
    char        *nuovo;

    if (A->n < A->righe_max) return 1;
    righe = A->righe_max * 2u;
    nuovo = (char *)realloc(A->testo, (size_t)righe * A->col_max);
    if (!nuovo) return 0;
    memset(nuovo + (size_t)A->righe_max * A->col_max, 0,
           (size_t)(righe - A->righe_max) * A->col_max);
    A->testo = nuovo;
    if (A->stato) {
        unsigned char *st = (unsigned char *)realloc(A->stato, righe);

        A->stato = st;
        if (!st) A->stati_validi = 0;
    }
    A->righe_max = righe;
    return 1;
}

/* Room for a line of `lung` characters (plus the zero): the columns double,
 * and every row is copied to its new place. 0 = no memory. */
static int area_col_posto(Area *A, unsigned int lung)
{
    unsigned int col = A->col_max, r;
    char        *nuovo;

    if (lung + 1 <= col) return 1;
    while (lung + 1 > col) col *= 2u;
    nuovo = (char *)malloc((size_t)A->righe_max * col);
    if (!nuovo) return 0;
    memset(nuovo, 0, (size_t)A->righe_max * col);
    for (r = 0; r < A->righe_max; r++)
        memcpy(nuovo + (size_t)r * col, A->testo + (size_t)r * A->col_max, A->col_max);
    free(A->testo);
    A->testo   = nuovo;
    A->col_max = col;
    return 1;
}

/* The roles of one whole line, for the highlighter: as wide as the widest
 * area asked so far. */
static unsigned char *ruoli_buf(unsigned int col)
{
    static unsigned char *buf = 0;
    static unsigned int   posti = 0;

    if (col > posti) {
        unsigned char *n = (unsigned char *)realloc(buf, col);

        if (!n) return 0;
        buf = n;
        posti = col;
    }
    return buf;
}

static unsigned int area_lung(Area *A, unsigned int r)
{
    return (unsigned int)strlen(area_riga(A, r));
}

/* La vista insegue il cursore in TUTT'E DUE le direzioni: senza, le frecce
 * muoverebbero un cursore che non si vede — e chi guarda crede che il tasto
 * non funzioni. */
/* Definita fra le operazioni di selezione, ma serve anche al disegno: e' li'
 * che sta insieme a chi la usa per tagliare e copiare. */
static int area_sel_ordina(Area *A, unsigned int *y1, unsigned int *x1,
                           unsigned int *y2, unsigned int *x2);

/* ! cx IS A BYTE, left A COLUMN (exwin.so 0.021): with UTF-8 a character may
 * be more bytes, and the view scrolls by what the screen shows. */
static unsigned int area_colonna(Area *A, unsigned int y, unsigned int x);

static void area_segui(Area *A)
{
    unsigned int col = area_colonna(A, A->cy, A->cx);

    if (A->cy < A->top)                A->top = A->cy;
    if (A->cy >= A->top + A->righe)    A->top = A->cy - A->righe + 1;
    if (col < A->left)                 A->left = col;
    if (col >= A->left + A->cols)      A->left = col - A->cols + 1;
}

static Lista *lista_di(const Oggetto *o)
{
    int i;
    ExWindow h = (ExWindow)(o->maniglia);

    for (i = 0; i < (int)g_lista_posti; i++)
        if (g_lista[i]->usato && g_lista[i]->ogg == h) return g_lista[i];
    return 0;
}

static Lista *lista_da_h(ExWindow f)
{
    Oggetto *o = ogg(f);
    return o ? lista_di(o) : 0;
}

static Voci *voci_di(const Oggetto *o)
{
    int i;
    ExWindow h = (ExWindow)(o->maniglia);

    for (i = 0; i < (int)g_voci_posti; i++)
        if (g_voci[i]->usato && g_voci[i]->ogg == h) return g_voci[i];
    return 0;
}

static Voci *voci_da_h(ExWindow f)
{
    Oggetto *o = ogg(f);
    return o ? voci_di(o) : 0;
}

/* La vista insegue la scelta: senza, le frecce muoverebbero una riga che non
 * si vede, e chi guarda crede che il tasto non funzioni. */
static void lista_segui(Lista *L)
{
    unsigned int s;

    if (L->righe == 0) return;
    s = (L->vista && L->colonne) ? L->sel / L->colonne : L->sel;
    if (s < L->primo)                L->primo = s;
    if (s >= L->primo + L->righe)    L->primo = s - L->righe + 1;
}

/* La finestra di primo livello a cui un oggetto appartiene: e' li' che
 * stanno i pixel, perche' i controlli non hanno una zona propria. */
static Menu *menu_di(const Oggetto *o)
{
    int j;

    if (!o || o->classe != CL_MENU) return 0;
    for (j = 0; j < (int)g_menu_posti; j++)
        if (g_menu[j]->usato && g_menu[j]->ogg == (ExWindow)(o->maniglia))
            return g_menu[j];
    return 0;
}

static Oggetto *radice(ExWindow f)
{
    Oggetto *o = ogg(f);

    while (o && o->padre) o = ogg(o->padre);
    return o;
}

/* La maniglia della finestra di primo livello che contiene un oggetto. */
static ExWindow radice_h(ExWindow f)
{
    Oggetto *o = ogg(f);

    while (o && o->padre) { f = o->padre; o = ogg(f); }
    return o ? f : 0;
}

/* A menu item behaves as a button everywhere (press, release, Space, the
 * lit face under the pointer, no focus on click): only its look differs. */
static int come_pulsante(const Oggetto *o)
{
    return o->classe == CL_PULSANTE || o->classe == CL_VOCEMENU;
}

static unsigned int classe_da_nome(const char *c)
{
    /* I nomi inglesi (3 ottobre 2026), poi quelli italiani di prima: un
     * programma scritto prima della traduzione funziona com'era. */
    if (strcmp(c, "window")       == 0) return CL_FINESTRA;
    if (strcmp(c, "button")       == 0) return CL_PULSANTE;
    if (strcmp(c, "label")        == 0) return CL_ETICHETTA;
    if (strcmp(c, "textbox")      == 0) return CL_TESTO;
    if (strcmp(c, "frame")        == 0) return CL_RIQUADRO;
    if (strcmp(c, "separator")    == 0) return CL_SEPARATORE;
    if (strcmp(c, "header")       == 0) return CL_INTESTAZIONE;
    if (strcmp(c, "terminal")     == 0) return CL_TERMINALE;
    if (strcmp(c, "list")         == 0) return CL_LISTA;
    if (strcmp(c, "textarea")     == 0) return CL_AREA;
    if (strcmp(c, "codearea")     == 0) return CL_AREA;
    if (strcmp(c, "checkbox")     == 0) return CL_SPUNTA;
    if (strcmp(c, "scrollbar")    == 0) return CL_SCORRI;
    if (strcmp(c, "mdichild")     == 0) return CL_MDIFIGLIO;
    if (strcmp(c, "image")        == 0) return CL_IMMAGINE;
    if (strcmp(c, "menuitem")     == 0) return CL_VOCEMENU;
    if (strcmp(c, "vocemenu")     == 0) return CL_VOCEMENU;
    if (strcmp(c, "grid")         == 0) return CL_GRIGLIA;
    if (strcmp(c, "griglia")      == 0) return CL_GRIGLIA;
    if (strcmp(c, "tree")         == 0) return CL_ALBERO;
    if (strcmp(c, "albero")       == 0) return CL_ALBERO;
    if (strcmp(c, "finestra")     == 0) return CL_FINESTRA;
    if (strcmp(c, "pulsante")     == 0) return CL_PULSANTE;
    if (strcmp(c, "etichetta")    == 0) return CL_ETICHETTA;
    if (strcmp(c, "testo")        == 0) return CL_TESTO;
    if (strcmp(c, "riquadro")     == 0) return CL_RIQUADRO;
    if (strcmp(c, "separatore")   == 0) return CL_SEPARATORE;
    if (strcmp(c, "intestazione") == 0) return CL_INTESTAZIONE;
    if (strcmp(c, "terminale")    == 0) return CL_TERMINALE;
    if (strcmp(c, "lista")        == 0) return CL_LISTA;
    if (strcmp(c, "areatesto")    == 0) return CL_AREA;
    /* ! LA STESSA CLASSE, e la differenza e' solo la capienza: vedi ex_create e
     * il commento sopra CODICE_RIGHE_INIZIO. */
    if (strcmp(c, "areacodice")   == 0) return CL_AREA;
    if (strcmp(c, "menu")         == 0) return CL_MENU;
    if (strcmp(c, "spunta")       == 0) return CL_SPUNTA;
    if (strcmp(c, "radio")        == 0) return CL_RADIO;
    if (strcmp(c, "scorrimento")  == 0) return CL_SCORRI;
    if (strcmp(c, "combo")        == 0) return CL_COMBO;
    if (strcmp(c, "tab")          == 0) return CL_TAB;
    if (strcmp(c, "mdi")          == 0) return CL_MDI;
    if (strcmp(c, "mdifiglio")    == 0) return CL_MDIFIGLIO;
    if (strcmp(c, "immagine")     == 0) return CL_IMMAGINE;
    return 0;
}

/* =============================================================================
 * IL CONTENITORE MDI — finestre dentro una finestra
 *
 * ! UNA FINESTRA MDI NON E' UNA FINESTRA DEL SERVER, ed e' la decisione da cui
 * discende tutto il resto. Il server sa di zone di pixel condivise: dargliene
 * una per ogni finestra figlia vorrebbe dire una zona di memoria in piu' per
 * ognuna, un giro di richieste a ogni apertura, e — soprattutto — finestre che
 * possono uscire dal loro contenitore, perche' il server non sa che dovrebbero
 * starci dentro. Qui il figlio e' un CONTROLLO come gli altri: pixel dentro la
 * zona del padre, disegnati dalla libreria. E' la stessa scelta della tendina
 * del menu, per le stesse ragioni.
 *
 * ! IL PREZZO E' DICHIARATO: un figlio non puo' uscire dal contenitore, e
 * trascinandolo si ferma al bordo. Che e' esattamente quello che un MDI deve
 * fare — ed e' il motivo per cui lo si vuole.
 *
 * ! IL TELAIO SI DISEGNA COME QUELLO DEL SERVER, con gli stessi numeri e gli
 * stessi colori (drivers/wserver/wserver.c, funzione cornice): barra alta 20,
 * bordo 2, il blu della barra attiva, il pulsante di chiusura che sporge con
 * dentro il quadratino rosso. Due telai diversi nella stessa scrivania si
 * notano subito, e chi guarda non saprebbe dire perche'.
 * ============================================================================= */
#define MDI_BARRA_H     20
#define MDI_BORDO        2
#define MDI_C_ATTIVA    0x001E4D7D
#define MDI_C_INATTIVA  0x00808080
#define MDI_C_TITOLO    0x00FFFFFF
#define MDI_C_TIT_INA   0x00E0E0E0
#define MDI_C_CHIUDI    0x00C04040
#define MDI_C_FONDO     0x00505050  /* il fondo del contenitore, sotto tutto */

/* Il contatore che decide chi sta davanti: vedi il campo `z` di Oggetto. */
static unsigned int g_mdi_z = 0;

/* Lo spostamento di un oggetto rispetto all'AREA DEL CLIENT della sua
 * finestra: i controlli possono stare dentro un riquadro, e allora si sommano
 * gli spostamenti dei riquadri che li contengono.
 *
 * ! LA POSIZIONE DELLA FINESTRA NON ENTRA, e sommarla era un difetto solo con
 * DUE sintomi. La x,y di una finestra di primo livello e' dove sta SULLO
 * SCHERMO; i suoi figli sono relativi all'area del client, che comincia a
 * (0,0) dentro la zona di pixel condivisa. Sommandola:
 *
 *   - i controlli venivano DISEGNATI spostati di quanto la finestra distava
 *     dall'angolo dello schermo. Con la finestra a (80,60) sembrava quasi
 *     giusto — l'intestazione era larga e il taglio a destra si notava poco;
 *   - e il clic non trovava piu' niente, perche' il server manda coordinate
 *     GIA' relative al client e qui si cercava 80 pixel piu' in la'. Il
 *     sintomo era «un clic nell'area del client non da' il fuoco», che
 *     sembrava un problema di eventi e non di aritmetica.
 *
 * Percio' si sale finche' il padre ha a sua volta un padre: il primo livello
 * si ferma e non contribuisce. */
static void origine(Oggetto *o, int *ox, int *oy)
{
    int x = 0, y = 0;
    Oggetto *p = o->padre ? ogg(o->padre) : 0;

    while (p && p->padre) {
        x += p->x;
        y += p->y;
        /* ! DENTRO UNA FINESTRA MDI SI PARTE DALL'AREA DEL CLIENT, non
         * dall'angolo del telaio: chi mette un pulsante a (10,10) dentro una
         * finestra figlia lo vuole a dieci pixel dal bordo di DENTRO, come in
         * qualunque finestra. Senza questi due termini finirebbe sotto la
         * barra del titolo, e ogni applicazione dovrebbe sommarli da se'. */
        if (p->classe == CL_MDIFIGLIO) {
            x += MDI_BORDO;
            y += MDI_BARRA_H + MDI_BORDO;
        }
        p = ogg(p->padre);
    }
    *ox = x; *oy = y;
}

/* -----------------------------------------------------------------------------
 * Il fuoco
 *
 * ! IL SERVER SA QUALE FINESTRA, LA LIBRERIA QUALE CONTROLLO. Il server manda
 * i tasti alla finestra in cima e non sa che dentro ci siano dei controlli —
 * e non deve saperlo, o dovrebbe conoscere il toolkit. Chi sta dentro la
 * finestra lo decide chi la disegna, cioe' questo file.
 *
 * ! NON TUTTI I CONTROLLI LO ACCETTANO. Un'etichetta o un separatore col fuoco
 * sarebbe un buco nero: i tasti ci finirebbero dentro e non succederebbe
 * niente, e chi prova non capirebbe perche'. Tab li salta.
 * --------------------------------------------------------------------------- */
static int accetta_fuoco(const Oggetto *o)
{
    if (o->stile & EX_DISABLED) return 0;         /* ex_enable(c, 0) */
    /* ! NASCOSTO (ex_show(c, 0)) NON PRENDE IL FUOCO: Tab ci arrivava lo
     * stesso, e i tasti finivano in un controllo che non si vede (trovato
     * il 29 settembre 2026 con la barra delle schede del navigatore). */
    if (!(o->stile & EX_VISIBLE)) return 0;
    /* ! LE SCHEDE DI DOCUMENTI NON SONO UNA FERMATA DI Tab: si girano con
     * Ctrl+Tab da tutta la finestra (vedi schede_tasto), e cosi' il giro dei
     * Tab di una finestra resta quello di prima quando le schede arrivano. */
    if (o->classe == CL_TAB) {
        Voci *V = voci_di(o);
        if (V && V->schede) return 0;
    }
    return o->classe == CL_TESTO || come_pulsante(o) ||
           o->classe == CL_TERMINALE || o->classe == CL_LISTA ||
           o->classe == CL_AREA || o->classe == CL_SPUNTA ||
           o->classe == CL_RADIO || o->classe == CL_SCORRI ||
           o->classe == CL_COMBO || o->classe == CL_TAB ||
           o->classe == CL_GRIGLIA || o->classe == CL_ALBERO;
}

static void fuoco_metti(ExWindow f, ExWindow c)
{
    Oggetto *r = radice(f);
    Oggetto *o = ogg(c);

    if (!r || !o || !accetta_fuoco(o)) return;
    r->fuoco = c;
    o->cursore = (unsigned int)strlen(o->titolo);
    /* ! A TEXT BOX REACHED BY FOCUS SELECTS ITS TEXT, as Firefox's address
     * bar does: typing then replaces it. A click puts the caret where it
     * lands instead (see casella_clic). */
    o->ancora = 0;
    o->c_sel  = (o->classe == CL_TESTO && o->cursore > 0);
}

/* =============================================================================
 * ex_set_focus — dare il fuoco a un controllo, dall'esterno
 *
 * ! FINO AL 17 AGOSTO 2026 NON SI POTEVA, e il fuoco andava al PRIMO controllo
 * creato che lo accettasse. Sembra un dettaglio finche' non morde: nel dialogo
 * «Apri» di ExDlg la casella del nome si creava prima del pulsante «Su» —
 * cioe' in un ordine che non e' quello in cui si legge — soltanto per
 * prendersi il fuoco. Senza quel trucco il dialogo sembrava sordo: tutto
 * quello che si batteva finiva in un pulsante, che i tasti non li usa.
 *
 * ! CHIEDERE IL FUOCO PER UN CONTROLLO CHE NON LO ACCETTA NON E' UN ERRORE, e'
 * un no: fuoco_metti() lascia le cose come stanno. Un'etichetta col fuoco
 * sarebbe una finestra che ignora la tastiera senza dirlo, ed e' peggio di una
 * chiamata che non fa niente.
 * ============================================================================= */
/* Definita piu' in basso, dov'e' il resto del dialogo col server. */
static int server_trova(void);

/* =============================================================================
 * GLI APPUNTI — nel server a finestre (exwin.so 0.030, wserver 0.021)
 *
 * They were a 4 KB shared zone of this library: Exilla and Thunderbird never
 * saw it, and it died with the last graphic program. Now the server keeps
 * them, any length, for every client (WIN_MSG_APPUNTI_* in win_proto.h).
 * ! ONE REQUEST, ONE ANSWER, AND THE EVENTS STAY ON THE SHELF: the wait goes
 * through ipc_scegli, as for WIN_MSG_CREATA.
 * ============================================================================= */
/* ex_create's wait: the answer, and the taskbar's list (see there) */
static int filtro_creata(const IpcMessage *m, void *dato)
{
    (void)dato;
    return (m->tipo == WIN_MSG_CREATA || m->tipo == WIN_MSG_ELENCATA ||
            m->tipo == WIN_MSG_ELENCO_SEGUE) ? IPC_MIO : IPC_ALTRUI;
}

static int filtro_appunti(const IpcMessage *m, void *dato)
{
    (void)dato;
    return m->tipo == WIN_MSG_APPUNTI_DATI ? IPC_MIO : IPC_ALTRUI;
}

/* The answer to one request: the header in *r, the bytes (if they came in the
 * message) copied to dati. 0, or -1 when the server is gone. */
static int appunti_aspetta(WinAppunti *r, char *dati, unsigned int max)
{
    IpcMessage    meta;
    unsigned char buf[IPC_MSG_MAX_DATA];
    int           giri;

    /* sent once, waited for long: a late answer is not a lost one */
    for (giri = 0; giri < 30; giri++) {
        if (ipc_scegli(filtro_appunti, 0, &meta, buf, sizeof(buf), 500) < 0) continue;
        if (meta.len < sizeof(*r)) continue;
        memcpy(r, buf, sizeof(*r));
        if (dati && (r->flag & WIN_APPUNTI_DENTRO) && r->n <= max &&
            r->n <= meta.len - sizeof(*r))
            memcpy(dati, buf + sizeof(*r), r->n);
        return 0;
    }
    return -1;
}

static int appunti_zona(ShmZona *z, unsigned int n)
{
    memset(z, 0, sizeof(*z));
    win_nome_appunti(z->nome, sizeof(z->nome), (unsigned int)getpid());
    z->byte = n ? n : 1;
    z->flag = SHM_CREA;
    if (shm_apri(z) != 0) return -1;
    if (z->byte < n) { (void)shm_chiudi((void *)(uintptr_t)z->virt); return -1; }
    return 0;
}

unsigned int ex_clipboard_set(const char *testo, unsigned int n)
{
    unsigned char m[IPC_MSG_MAX_DATA];
    WinAppunti    q, r;
    ShmZona       z;
    int           zona = 0;
    unsigned int  l = sizeof(q);

    if (!testo) n = 0;
    if (!server_trova()) return 0;

    memset(&q, 0, sizeof(q));
    q.n = n;
    if (n <= sizeof(m) - sizeof(q)) {
        if (n) memcpy(m + sizeof(q), testo, n);
        l += n;
    } else {
        if (appunti_zona(&z, n) != 0) return 0;
        zona = 1;
        memcpy((void *)(uintptr_t)z.virt, testo, n);
        q.flag = WIN_APPUNTI_ZONA;
    }
    memcpy(m, &q, sizeof(q));

    if (ipc_send((unsigned int)g_server, WIN_MSG_APPUNTI_METTI, m, l) < 0 ||
        appunti_aspetta(&r, 0, 0) != 0 || r.esito != 0)
        n = 0;
    /* ! THE ZONE GOES ONLY AFTER THE ANSWER: the server reads it before */
    if (zona) (void)shm_chiudi((void *)(uintptr_t)z.virt);
    return n;
}

char *ex_clipboard_take(unsigned int *quanti)
{
    WinAppunti q, r;
    char      *t;
    int        prove;

    if (quanti) *quanti = 0;
    if (!server_trova()) return 0;

    /* a small text comes with the first answer */
    t = (char *)malloc(IPC_MSG_MAX_DATA + 1);
    if (!t) return 0;
    memset(&q, 0, sizeof(q));
    if (ipc_send((unsigned int)g_server, WIN_MSG_APPUNTI_CHIEDI, &q, sizeof(q)) < 0 ||
        appunti_aspetta(&r, t, IPC_MSG_MAX_DATA) != 0 || r.esito != 0) {
        free(t);
        return 0;
    }
    if (r.flag & WIN_APPUNTI_DENTRO) {
        t[r.n] = '\0';
        if (quanti) *quanti = r.n;
        return t;
    }
    free(t);

    /* a big one through a zone; it may grow in between, then again */
    for (prove = 0; prove < 4; prove++) {
        ShmZona z;
        unsigned int n = r.n;

        if (appunti_zona(&z, n) != 0) return 0;
        q.passo = 1;
        if (ipc_send((unsigned int)g_server, WIN_MSG_APPUNTI_CHIEDI, &q, sizeof(q)) < 0 ||
            appunti_aspetta(&r, 0, 0) != 0) {
            (void)shm_chiudi((void *)(uintptr_t)z.virt);
            return 0;
        }
        if (r.esito == -2) { (void)shm_chiudi((void *)(uintptr_t)z.virt); continue; }
        t = (r.esito == 0) ? (char *)malloc(r.n + 1) : 0;
        if (t) {
            memcpy(t, (void *)(uintptr_t)z.virt, r.n);
            t[r.n] = '\0';
            if (quanti) *quanti = r.n;
        }
        (void)shm_chiudi((void *)(uintptr_t)z.virt);
        return t;
    }
    return 0;
}

unsigned int ex_clipboard_get(char *out, unsigned int max)
{
    unsigned int n = 0;
    char        *t;

    if (!out || max == 0) return 0;
    out[0] = '\0';
    t = ex_clipboard_take(&n);
    if (!t) return 0;
    if (n > max - 1) n = max - 1;
    memcpy(out, t, n);
    out[n] = '\0';
    free(t);
    return n;
}

void ex_shutdown_desktop(void)
{
    if (!server_trova()) return;
    ipc_send((unsigned int)g_server, WIN_MSG_SPEGNI, 0, 0);
}

/* -----------------------------------------------------------------------------
 * The open windows, for a taskbar (see exwin.h and WIN_MSG_ELENCO)
 *
 * ! THE LIST ARRIVES IN THE MESSAGE LOOP, NOT AS AN ANSWER WAITED FOR. The
 * server sends it whenever it changes; prendi_msg() keeps a copy and hands
 * EXM_WINDOW_LIST to the follower. A synchronous «ask and wait» would throw
 * away the clicks that arrive during the wait — see the loop in ex_create.
 * --------------------------------------------------------------------------- */
static ExWindow   g_segui = 0;        /* who receives EXM_WINDOW_LIST */
/* ! THE LIST ARRIVES IN PIECES and has no fixed length (wserver 0.013):
 * WIN_MSG_ELENCATA starts it, WIN_MSG_ELENCO_SEGUE goes on, and the piece
 * with fewer than WIN_ELENCO_MAX entries is the last one. g_el_voci grows by
 * doubling. elenco_prendi returns 1 when the list is complete. */
static WinVoce     *g_el_voci = 0;      /* the last list received */
static unsigned int g_el_n = 0, g_el_posti = 0;
static unsigned int g_el_nuovo = 0;     /* arrived while nobody was reading */

static int elenco_prendi(unsigned int tipo, const unsigned char *buf, unsigned int len)
{
    WinElenco    el;
    unsigned int n;

    memset(&el, 0, sizeof(el));
    if (len > sizeof(el)) len = sizeof(el);
    memcpy(&el, buf, len);
    n = el.n;
    if (n > WIN_ELENCO_MAX) n = WIN_ELENCO_MAX;
    if (tipo == WIN_MSG_ELENCATA) g_el_n = 0;

    if (g_el_n + n > g_el_posti) {
        unsigned int posti = g_el_posti ? g_el_posti : WIN_ELENCO_MAX;
        WinVoce     *nuovo;

        while (posti < g_el_n + n) posti *= 2u;
        nuovo = (WinVoce *)realloc(g_el_voci, posti * sizeof(WinVoce));
        if (!nuovo) n = 0;              /* no memory: the list stays shorter */
        else { g_el_voci = nuovo; g_el_posti = posti; }
    }
    if (n) memcpy(&g_el_voci[g_el_n], el.v, n * sizeof(WinVoce));
    g_el_n += n;

    if (el.n >= WIN_ELENCO_MAX) return 0;   /* more pieces are coming */
    g_el_nuovo = 1;
    return 1;
}

void ex_track_windows(ExWindow f)
{
    g_segui = f;
    if (!server_trova()) return;
    ipc_send((unsigned int)g_server, WIN_MSG_ELENCO, 0, 0);
}

/* The list once (WIN_MSG_ELENCO_UNA): EXM_WINDOW_LIST to f, the taskbar's
 * subscription untouched. 17 October 2026, for /exwin/bin/attesa. */
static ExWindow g_chiede = 0;

void ex_ask_windows(ExWindow f)
{
    g_chiede = f;
    if (!server_trova()) return;
    ipc_send((unsigned int)g_server, WIN_MSG_ELENCO_UNA, 0, 0);
}

int ex_list_windows(ExWindowEntry *v, int max)
{
    int i, n = (int)g_el_n;

    if (!v || max <= 0) return n;
    for (i = 0; i < n && i < max; i++) {
        v[i].id    = g_el_voci[i].id;
        v[i].pid   = g_el_voci[i].pid;
        v[i].stato = (g_el_voci[i].stato & WIN_VOCE_RIDOTTA ? EX_WE_MINIMIZED : 0) |
                     (g_el_voci[i].stato & WIN_VOCE_FUOCO   ? EX_WE_FOCUSED   : 0) |
                     (g_el_voci[i].stato & WIN_VOCE_ATTENZIONE ? EX_WE_ATTENTION : 0);
        memcpy(v[i].titolo, g_el_voci[i].titolo, sizeof(v[i].titolo));
        v[i].titolo[sizeof(v[i].titolo) - 1] = '\0';
    }
    return n;
}

/* =============================================================================
 * ! THE TITLE GOES WHOLE (wserver 0.013). WinCrea and WinTitolo end with the
 * title, and the server keeps as much as the message carries (see
 * WIN_TITOLO_LEN in win_proto.h): the structure is copied into a message
 * buffer and the title written from its field on, as long as it is, within
 * IPC_MSG_MAX_DATA. Never shorter than the structure: a server older than
 * 0.013 wants at least that, and reads the first WIN_TITOLO_LEN - 1 bytes.
 * Returns the length of the message.
 * ============================================================================= */
static unsigned int titolo_nel_messaggio(unsigned char *buf, const void *st,
                                         unsigned int st_byte, unsigned int campo,
                                         const char *titolo)
{
    unsigned int l = (unsigned int)strlen(titolo);

    if (campo + l + 1u > IPC_MSG_MAX_DATA) l = IPC_MSG_MAX_DATA - campo - 1u;
    memcpy(buf, st, st_byte);
    memset(buf + campo, 0, st_byte - campo);
    memcpy(buf + campo, titolo, l);
    buf[campo + l] = 0;
    return (campo + l + 1u > st_byte) ? campo + l + 1u : st_byte;
}

static void finestra_chiedi(unsigned int tipo, unsigned int id)
{
    WinRegione w;

    if (!server_trova()) return;
    memset(&w, 0, sizeof(w));
    w.id = id;
    ipc_send((unsigned int)g_server, tipo, &w, sizeof(w));
}

void ex_activate_window_id(unsigned int id) { finestra_chiedi(WIN_MSG_ATTIVA, id); }

/* One control drawn again and shown, alone: see ridisegna_controllo for
 * which ones can (terminal, text area, list, label). 0 = it could not: the
 * caller redraws the window, as it would have. */
static int ridisegna_controllo(Oggetto *o);
int ex_redraw(ExWindow c)
{
    return ridisegna_controllo(ogg(c));
}

/* A menu entry with a check mark: `acceso` 1 shows it, 0 hides it; the entry
 * keeps the room for it either way, so it does not move when it changes. The
 * application decides what the mark means and flips it on EXM_COMMAND. */
void ex_menu_check(ExWindow menu, unsigned int id, int acceso)
{
    Menu *M = menu_di(ogg(menu));
    unsigned int t, i;

    if (!M || id == 0) return;
    for (t = 0; t < M->n; t++)
        for (i = 0; i < M->titolo[t].n; i++)
            if (M->titolo[t].voce[i].id == id)
                M->titolo[t].voce[i].spunta = acceso ? 2 : 1;
    for (t = 0; t < M->nsub; t++)
        for (i = 0; i < M->sub[t].n; i++)
            if (M->sub[t].voce[i].id == id)
                M->sub[t].voce[i].spunta = acceso ? 2 : 1;
}

/* A grey entry: drawn, chooses nothing. Same search as ex_menu_check. */
void ex_menu_enable(ExWindow menu, unsigned int id, int si)
{
    Menu *M = menu_di(ogg(menu));
    unsigned int t, i;

    if (!M || id == 0) return;
    for (t = 0; t < M->n; t++)
        for (i = 0; i < M->titolo[t].n; i++)
            if (M->titolo[t].voce[i].id == id) M->titolo[t].voce[i].spento = !si;
    for (t = 0; t < M->nsub; t++)
        for (i = 0; i < M->sub[t].n; i++)
            if (M->sub[t].voce[i].id == id) M->sub[t].voce[i].spento = !si;
}

void ex_track_mouse_hover(ExWindow f, int si)
{
    Oggetto   *r = radice(f);
    WinRegione w;

    if (!r || !r->win_id || !server_trova()) return;
    memset(&w, 0, sizeof(w));
    w.id = r->win_id;
    w.x  = si ? 1u : 0u;
    ipc_send((unsigned int)g_server, WIN_MSG_PASSAGGIO, &w, sizeof(w));
}

/* =============================================================================
 * ex_open_file — un file si apre col suo programma (29 settembre 2026,
 * @ASSOCIAZIONI)
 *
 * ! LA REGOLA E' UNA, IN /exwin/lib/tipi.txt, E LA LEGGE UNA FUNZIONE SOLA.
 * Fino a oggi la leggeva il file manager (nel suo apri_file) e la scrivania
 * ne aveva una SUA, scritta nel codice e diversa: le immagini le apriva col
 * navigatore, tipi.txt dice Immagini. Due verita' divergono al primo file che
 * si aggiunge a una sola. Adesso il file manager e la scrivania chiamano
 * questa, e chi verra' dopo pure. Cio' che tipi.txt non elenca si apre con
 * l'editor. Dal CD i programmi si cercano anche sotto /cdrom.
 * ============================================================================= */
/* ! THE USER'S CHOICES WIN, AND THEY LIVE OUTSIDE tipi.txt (voce 109, 21
 * November 2026). tipi.txt is a system file: netupdate rewrites it, and a
 * choice written there would die with the next update. Impostazioni >
 * Applicazioni writes /boot/tipi.cfg, beside the other system settings, in
 * the same syntax; it is read first.
 *
 * The syntax, for both: "ext ext | program". A "[Name]" line opens a group
 * (the tab of the settings shows them), a type ending in ':' is an address
 * (http:), an empty program means none yet. A reader older than this skips
 * the "[...]" lines (no bar) and never asks for "http:" - nothing breaks.
 * The whole file is read, however long: no 4 KB buffer any more. */
static const char *const TIPI_DEF[2] = { "/exwin/lib/tipi.txt", "/cdrom/exwin/lib/tipi.txt" };
static const char *const TIPI_CFG    = "/boot/tipi.cfg";

static char *tipi_leggi(const char *a, const char *b)
{
    size_t cap = 4096, n = 0;
    char  *buf, *nb;
    int    fd = open(a, O_RDONLY, 0), r;

    if (fd < 0 && b) fd = open(b, O_RDONLY, 0);
    if (fd < 0) return 0;
    buf = (char *)malloc(cap);
    while (buf) {
        if (n + 1 >= cap) {
            nb = (char *)realloc(buf, cap * 2);
            if (!nb) { free(buf); buf = 0; break; }
            buf = nb; cap *= 2;
        }
        r = (int)read(fd, buf + n, (unsigned int)(cap - 1 - n));
        if (r <= 0) { buf[n] = '\0'; break; }
        n += (size_t)r;
    }
    close(fd);
    return buf;
}

typedef void (*TipoFn)(const char *gruppo, const char *tipo, const char *prog, void *u);

/* Every type of every line, with its group and program; buf is cut up. */
static void tipi_scorri(char *buf, TipoFn fn, void *u)
{
    char   *riga, *fine, gruppo[32];
    size_t  k;

    gruppo[0] = '\0';
    for (riga = buf; riga && *riga; riga = fine) {
        char *barra, *p, *q;

        fine = strchr(riga, '\n');
        if (fine) *fine++ = '\0';
        while (*riga == ' ' || *riga == '\t') riga++;
        k = strlen(riga);
        while (k && (riga[k - 1] == ' ' || riga[k - 1] == '\t' || riga[k - 1] == '\r')) riga[--k] = '\0';
        if (riga[0] == '#') continue;
        if (riga[0] == '[') {
            if ((q = strchr(riga, ']')) != 0) { *q = '\0'; snprintf(gruppo, sizeof(gruppo), "%s", riga + 1); }
            continue;
        }
        if (!(barra = strchr(riga, '|'))) continue;
        *barra = '\0';
        for (q = barra + 1; *q == ' ' || *q == '\t'; q++) ;
        for (p = riga; *p; ) {
            char *t;

            while (*p == ' ' || *p == '\t') p++;
            if (!*p) break;
            t = p;
            while (*p && *p != ' ' && *p != '\t') p++;
            if (*p) *p++ = '\0';
            fn(gruppo, t, q, u);
        }
    }
}

typedef struct { const char *tipo; char *out; unsigned int max; int trovato; } TipoCerca;

static void tipo_cerca(const char *gruppo, const char *tipo, const char *prog, void *u)
{
    TipoCerca *c = (TipoCerca *)u;

    (void)gruppo;
    if (c->trovato || strcmp(tipo, c->tipo)) return;
    c->trovato = 1;                       /* the first line that names it decides */
    snprintf(c->out, c->max, "%s", prog);
}

static int tipi_cerca_in(const char *a, const char *b, const char *tipo, char *out, unsigned int max)
{
    TipoCerca c;
    char     *buf = tipi_leggi(a, b);

    if (!buf) return 0;
    c.tipo = tipo; c.out = out; c.max = max; c.trovato = 0;
    tipi_scorri(buf, tipo_cerca, &c);
    free(buf);
    return c.trovato;
}

int ex_type_program(const char *tipo, char *prog, unsigned int max)
{
    char t[200];

    if (!tipo || !tipo[0]) return 0;
    if (!tipi_cerca_in(TIPI_CFG, 0, tipo, t, sizeof(t)) &&
        !tipi_cerca_in(TIPI_DEF[0], TIPI_DEF[1], tipo, t, sizeof(t))) return 0;
    if (prog && max) snprintf(prog, max, "%s", t);
    return t[0] != '\0';
}

static int tipi_programma(const char *e, char *out, unsigned int max)
{
    return ex_type_program(e, out, max);
}

/* --- the list for Impostazioni > Applicazioni ------------------------------ */
typedef struct { ExTipo *v; int n, cap, scelte; } TipiTutti;

static ExTipo *tipi_trova(TipiTutti *T, const char *tipo)
{
    int i;

    for (i = 0; i < T->n; i++) if (!strcmp(T->v[i].tipo, tipo)) return &T->v[i];
    return 0;
}

static void tipo_aggiungi(const char *gruppo, const char *tipo, const char *prog, void *u)
{
    TipiTutti *T = (TipiTutti *)u;
    ExTipo    *t = tipi_trova(T, tipo);

    if (T->scelte) {                       /* /boot/tipi.cfg: the user's */
        if (t) { if (!t->scelto[0]) snprintf(t->scelto, sizeof(t->scelto), "%s", prog); return; }
    } else if (t) return;
    if (T->n == T->cap) {
        int     c = T->cap ? T->cap * 2 : 32;
        ExTipo *nv = (ExTipo *)realloc(T->v, (size_t)c * sizeof(ExTipo));

        if (!nv) return;
        T->v = nv; T->cap = c;
    }
    t = &T->v[T->n++];
    memset(t, 0, sizeof(*t));
    snprintf(t->gruppo, sizeof(t->gruppo), "%s", T->scelte || !gruppo[0] ? "Altri" : gruppo);
    snprintf(t->tipo, sizeof(t->tipo), "%s", tipo);
    snprintf(T->scelte ? t->scelto : t->predefinito, sizeof(t->scelto), "%s", prog);
}

int ex_types(ExTipo *v, int max)
{
    TipiTutti T;
    char     *buf;
    int       i;

    memset(&T, 0, sizeof(T));
    if ((buf = tipi_leggi(TIPI_DEF[0], TIPI_DEF[1])) != 0) { tipi_scorri(buf, tipo_aggiungi, &T); free(buf); }
    T.scelte = 1;
    if ((buf = tipi_leggi(TIPI_CFG, 0)) != 0) { tipi_scorri(buf, tipo_aggiungi, &T); free(buf); }
    for (i = 0; v && i < T.n && i < max; i++) v[i] = T.v[i];
    free(T.v);
    return T.n;
}

/* The choices file rewritten whole: every other choice kept, this one
 * changed, or dropped when prog is empty (back to tipi.txt). */
typedef struct { const char *tipo; char *testo; size_t n, cap; } TipiScrivi;

static void tipo_tieni(const char *gruppo, const char *tipo, const char *prog, void *u)
{
    TipiScrivi *S = (TipiScrivi *)u;
    size_t      l = strlen(tipo) + strlen(prog) + 8;

    (void)gruppo;
    if (!strcmp(tipo, S->tipo) || !S->testo) return;
    if (S->n + l >= S->cap) {
        char *nt = (char *)realloc(S->testo, S->cap * 2 + l);

        if (!nt) { free(S->testo); S->testo = 0; return; }
        S->testo = nt; S->cap = S->cap * 2 + l;
    }
    S->n += (size_t)snprintf(S->testo + S->n, S->cap - S->n, "%s | %s\n", tipo, prog);
}

/* (0.039) one "type | value" line of a choices file, the rest kept */
static int tipi_cfg_metti(const char *file, const char *testa, const char *tipo, const char *prog)
{
    TipiScrivi S;
    char      *buf;
    int        fd, ok;

    if (!tipo || !tipo[0] || strchr(tipo, '|') || strchr(tipo, ' ') || (prog && strchr(prog, '\n'))) return 0;
    S.tipo = tipo; S.cap = 1024; S.n = 0;
    if (!(S.testo = (char *)malloc(S.cap))) return 0;
    S.n = (size_t)snprintf(S.testo, S.cap, "%s", testa);
    if ((buf = tipi_leggi(file, 0)) != 0) { tipi_scorri(buf, tipo_tieni, &S); free(buf); }
    if (S.testo && prog && prog[0]) {
        S.tipo = "";                       /* so that tipo_tieni writes it */
        tipo_tieni("", tipo, prog, &S);
    }
    if (!S.testo) return 0;
    fd = open(file, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    ok = fd >= 0 && write(fd, S.testo, (unsigned int)S.n) == (int)S.n;
    if (fd >= 0) close(fd);
    free(S.testo);
    return ok;
}

int ex_type_set(const char *tipo, const char *prog)
{
    return tipi_cfg_metti(TIPI_CFG,
        "# /boot/tipi.cfg - the programs chosen in Impostazioni > Applicazioni.\n"
        "# Rewritten by it; read before /exwin/lib/tipi.txt. \"type | program\".\n", tipo, prog);
}

/* =============================================================================
 * THE ICON OF A FILE (0.039, voce 145, D3)
 *
 * The user: the list of types is fine, and "se un giorno ci fosse un nuovo
 * tipo si dovrebbe poter aggiungere dalla finestra opzioni tipi di file".
 * So the type of a name is DATA: /exwin/lib/tipi-icone.txt (rewritten by
 * netupdate) and /boot/tipi-icone.cfg (the user's, read first), lines
 * "ext ext | icon" as tipi.txt; three special types: "/" a folder, "!x" a
 * file with an x bit and no known extension, "*" anything else. The icon is
 * /exwin/icon/tipi/<icon>.ico at 48, <icon>16.ico at 16 and below, opened
 * once per process and shared by every row that shows it.
 * ============================================================================= */
static const char *const TIPI_ICONE_DEF[2] = { "/exwin/lib/tipi-icone.txt",
                                              "/cdrom/exwin/lib/tipi-icone.txt" };
static const char *const TIPI_ICONE_CFG = "/boot/tipi-icone.cfg";

typedef struct { char *tipo; char *icona; } TipoIcona;
static TipoIcona   *g_ti = 0;
static unsigned int g_ti_n = 0, g_ti_cap = 0;
static int          g_ti_letti = 0;
typedef struct { char nome[32]; int piccola; ExIcon ic; } IconaTipo;
static IconaTipo   *g_it = 0;
static unsigned int g_it_n = 0, g_it_cap = 0;

static void ti_aggiungi(const char *gruppo, const char *tipo, const char *icona, void *u)
{
    unsigned int i;

    (void)gruppo; (void)u;
    for (i = 0; i < g_ti_n; i++) if (!strcmp(g_ti[i].tipo, tipo)) return;   /* first wins */
    if (g_ti_n == g_ti_cap) {
        unsigned int c = g_ti_cap ? g_ti_cap * 2 : 64;
        TipoIcona   *nv = (TipoIcona *)realloc(g_ti, c * sizeof(TipoIcona));

        if (!nv) return;
        g_ti = nv; g_ti_cap = c;
    }
    g_ti[g_ti_n].tipo  = strdup(tipo);
    g_ti[g_ti_n].icona = strdup(icona);
    if (g_ti[g_ti_n].tipo && g_ti[g_ti_n].icona) g_ti_n++;
}

void ex_file_icons_reload(void)
{
    unsigned int i;
    char        *buf;

    for (i = 0; i < g_ti_n; i++) { free(g_ti[i].tipo); free(g_ti[i].icona); }
    g_ti_n = 0;
    g_ti_letti = 1;
    if ((buf = tipi_leggi(TIPI_ICONE_CFG, 0)) != 0) { tipi_scorri(buf, ti_aggiungi, 0); free(buf); }
    if ((buf = tipi_leggi(TIPI_ICONE_DEF[0], TIPI_ICONE_DEF[1])) != 0) {
        tipi_scorri(buf, ti_aggiungi, 0);
        free(buf);
    }
}

static const char *ti_cerca(const char *tipo)
{
    unsigned int i;

    for (i = 0; i < g_ti_n; i++) if (!strcmp(g_ti[i].tipo, tipo)) return g_ti[i].icona;
    return 0;
}

const char *ex_file_icon_name(const char *nome, unsigned int modo)
{
    const char  *pt, *r;
    char         e[24];
    unsigned int k = 0;

    if (!g_ti_letti) ex_file_icons_reload();
    if (S_ISDIR(modo)) return (r = ti_cerca("/")) ? r : "cartella";
    if (nome && (pt = strrchr(nome, '.')) != 0 && pt != nome && pt[-1] != '/') {
        for (pt++; *pt && k + 1 < sizeof(e); pt++, k++)
            e[k] = (*pt >= 'A' && *pt <= 'Z') ? (char)(*pt + 32) : *pt;
        e[k] = '\0';
        if (k && (r = ti_cerca(e)) != 0) return r;
    }
    if ((modo & 0111) && (r = ti_cerca("!x")) != 0) return r;
    return (r = ti_cerca("*")) ? r : "file";
}

ExIcon ex_file_icon(const char *nome, unsigned int modo, int lato)
{
    const char  *icona = ex_file_icon_name(nome, modo);
    int          piccola = lato <= 24;
    unsigned int i;
    char         p[128];

    for (i = 0; i < g_it_n; i++)
        if (g_it[i].piccola == piccola && !strcmp(g_it[i].nome, icona)) return g_it[i].ic;
    if (g_it_n == g_it_cap) {
        unsigned int c = g_it_cap ? g_it_cap * 2 : 16;
        IconaTipo   *nv = (IconaTipo *)realloc(g_it, c * sizeof(IconaTipo));

        if (!nv) return 0;
        g_it = nv; g_it_cap = c;
    }
    snprintf(g_it[g_it_n].nome, sizeof(g_it[g_it_n].nome), "%s", icona);
    g_it[g_it_n].piccola = piccola;
    snprintf(p, sizeof(p), "/exwin/icon/tipi/%s%s.ico", icona, piccola ? "16" : "");
    g_it[g_it_n].ic = ex_icon_open(p);
    if (!g_it[g_it_n].ic) {
        snprintf(p, sizeof(p), "/cdrom/exwin/icon/tipi/%s%s.ico", icona, piccola ? "16" : "");
        g_it[g_it_n].ic = ex_icon_open(p);
    }
    return g_it[g_it_n++].ic;          /* 0 kept too: not looked for again */
}

int ex_file_icon_set(const char *tipo, const char *icona)
{
    int ok = tipi_cfg_metti(TIPI_ICONE_CFG,
        "# /boot/tipi-icone.cfg - the icons of the types added in Impostazioni >\n"
        "# Applicazioni. Read before /exwin/lib/tipi-icone.txt. \"type | icon\".\n", tipo, icona);

    ex_file_icons_reload();
    return ok;
}

/* =============================================================================
 * ex_spawn_program — start a program; a BIG one with "loading, please wait"
 * (17 October 2026, @ATTESA-CARICAMENTO)
 *
 * The user: Firefox takes long to load on old machines; when it is clicked a
 * box must say at once that it is loading, with an animated hourglass, and
 * the same box serves every big program. A program file of EX_ATTESA_SOGLIA
 * bytes or more is started by /exwin/bin/attesa, which shows that box, starts
 * the program and closes when the program's first window appears (or the
 * program ends). Smaller ones start directly: a box that flashes for a tenth
 * of a second is worse than none. Returns the pid started (attesa's for a big
 * one), or <0.
 * ============================================================================= */
#define EX_ATTESA_SOGLIA (8u * 1024u * 1024u)

/* through attesa: the box, and EXWIN_LOG written; <0 if attesa is missing */
static int spawn_con_attesa(const char *path, char *const argv[], const char *nome)
{
    static const char *const attese[2] = { "/exwin/bin/attesa", "/cdrom/exwin/bin/attesa" };
    int i;

    {
        char *av[32];
        int   n = 0, k;

        av[n++] = 0;
        if (nome && nome[0]) { av[n++] = (char *)"-n"; av[n++] = (char *)nome; }
        av[n++] = (char *)"--";
        av[n++] = (char *)path;
        for (k = 1; argv[k] && n < 31; k++) av[n++] = argv[k];
        av[n] = 0;
        for (i = 0; i < 2; i++) {
            int pid;

            if (access(attese[i], F_OK) != 0) continue;
            av[0] = (char *)attese[i];
            pid = spawn_ex(av[0], av, environ, 0, 0);
            if (pid >= 0) return pid;
        }
    }
    return -1;
}

int ex_spawn_program(const char *path, char *const argv[], const char *nome)
{
    struct stat st;
    int         pid;

    if (!path || !argv) return -1;
    if (stat(path, &st) == 0 && (unsigned long)st.st_size >= EX_ATTESA_SOGLIA &&
        (pid = spawn_con_attesa(path, argv, nome)) >= 0)
        return pid;
    return spawn_ex(path, argv, environ, 0, 0);
}

/* ! A SMALL FILE CAN BE A BIG PROGRAM (exwin.so 0.033, 30 November 2026):
 * since Exilla and Exbird use shared libraries the firefox/thunderbird file
 * is 460 KB and libxul.so 200 MB - ex_spawn_program started them directly,
 * with no box and no log (attesa writes EXWIN_LOG). The caller knows. */
int ex_spawn_big(const char *path, char *const argv[], const char *nome)
{
    int pid;

    if (!path || !argv) return -1;
    pid = spawn_con_attesa(path, argv, nome);
    return pid >= 0 ? pid : spawn_ex(path, argv, environ, 0, 0);
}

int ex_open_file(const char *percorso, char *prog, unsigned int max)
{
    static char copia[256], p[200], dal_cd[216];
    const char *nome, *punto;
    char        e[12], *argv[3];
    unsigned int k = 0;
    int         i, pid;

    if (!percorso || !percorso[0]) return -1;
    /* ! A DIRECTORY IS THE TYPE "/" (exwin 0.024, voce 118): it went to the
     * editor, having no extension. The file manager when tipi.txt is older. */
    {
        struct stat st;

        if (stat(percorso, &st) == 0 && S_ISDIR(st.st_mode)) {
            if (!tipi_programma("/", p, sizeof(p))) snprintf(p, sizeof(p), "/exwin/bin/filemgr");
            goto lancia;
        }
    }
    nome  = strrchr(percorso, '/');
    nome  = nome ? nome + 1 : percorso;
    punto = strrchr(nome, '.');
    e[0] = '\0';
    if (punto && punto != nome) {
        for (punto++; *punto && k + 1 < sizeof(e); punto++, k++)
            e[k] = (*punto >= 'A' && *punto <= 'Z') ? (char)(*punto + 32) : *punto;
        e[k] = '\0';
    }
    if (!tipi_programma(e, p, sizeof(p))) snprintf(p, sizeof(p), "/exwin/bin/exeditor");
lancia:
    if (prog && max) snprintf(prog, max, "%s", p);

    snprintf(copia, sizeof(copia), "%s", percorso);
    snprintf(dal_cd, sizeof(dal_cd), "/cdrom%s", p);
    argv[1] = copia;
    argv[2] = 0;
    for (i = 0; i < 2; i++) {
        argv[0] = i ? dal_cd : p;
        pid = ex_spawn_program(argv[0], argv, 0);
        if (pid >= 0) return pid;
    }
    return -1;
}

/* =============================================================================
 * ex_popup_menu — il menu del tasto destro (29 settembre 2026, @MOUSE-DESTRO)
 *
 * ! UNA FINESTRA SUA E NON UNA TENDINA DISEGNATA NEL PADRE. Le tendine della
 * barra dei menu stanno dentro i pixel della finestra, e un menu del tasto
 * destro deve poter uscire dal bordo (la scrivania e' tutta finestra, ma un
 * file manager piccolo no). Una finestra senza titolo, sopra e modale, con
 * una lista: si sceglie col clic o con Invio, le frecce si spostano, Esc e
 * la crocetta rinunciano. E' lo stesso ciclo dei dialoghi di exdlg.
 * ============================================================================= */
static int        g_cm_scelta;
static ExWindow g_cm_lista;
static int        g_cm_n;
/* riga della lista -> voce: as many as the entries (exwin.so 0.020; the
 * seventeenth entry was dropped before) */
static int       *g_cm_indice = 0;
static int        g_cm_posti = 0;

static long cm_proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    switch (msg) {
    case EXM_COMMAND:
        if (wp == 1 && (EX_IS_OPEN(lp) || EX_COLUMN(lp) >= 0)) {
            unsigned int r = ex_list_get_selected(g_cm_lista);
            if (r < (unsigned int)g_cm_n) g_cm_scelta = g_cm_indice[r];
        }
        return 0;
    case EXM_KEY:
        if ((wp & KBD_KEY_MASK) == 27) { g_cm_scelta = -1; return 0; }
        break;
    case EXM_CLOSE:
        g_cm_scelta = -1;
        return 0;
    }
    return ex_default_proc(f, msg, wp, lp);
}

void ex_list_set_multiselect(ExWindow f, int si)
{
    Lista *L = lista_da_h(f);
    if (!L) return;
    L->multi = si ? 1 : 0;
    memset(L->segni, 0, L->cap);
    if (L->multi && L->sel < L->n) L->segni[L->sel] = 1;
}

int ex_list_get_selection(ExWindow f, unsigned int *righe, int max)
{
    Lista       *L = lista_da_h(f);
    unsigned int i;
    int          n = 0;

    if (!L || !righe || max < 1 || L->n == 0) return 0;
    if (L->multi)
        for (i = 0; i < L->n && n < max; i++) if (L->segni[i]) righe[n++] = i;
    if (n == 0) { righe[0] = L->sel; n = 1; }
    return n;
}

/* (0.038, voce 127) a list where rows of another list may be dropped */
/* (0.039, voce 145) rows or icons: 0 = rows, 16 or 48 (any side from 16
 * up; from 32 the name goes under the icon) = cells in a grid. The texts
 * and the icons are the same; the program fills the rows with the names
 * alone for the icons. */
void ex_list_set_view(ExWindow f, int lato)
{
    Oggetto *co = ogg(f);
    Lista   *L  = co ? lista_di(co) : 0;

    if (!L) return;
    if (lato < 0) lato = 0;
    if (lato > 0 && lato < 16) lato = 16;
    if (lato > 128) lato = 128;
    L->vista = lato;
    L->primo = 0;
    lista_geometria(L, co->w, co->h);
    lista_segui(L);
}

int ex_list_get_view(ExWindow f)
{
    Lista *L = lista_da_h(f);

    return L ? L->vista : 0;
}

void ex_list_set_drop_target(ExWindow f, int si)
{
    Lista *L = lista_da_h(f);

    if (L) L->accetta = si ? 1 : 0;
}

/* (0.038) from which text column a press on a row starts the rubber band;
 * -1 (the start) = only from the empty space under the rows */
void ex_list_set_rubber_column(ExWindow f, int colonna)
{
    Lista *L = lista_da_h(f);

    if (L) L->elastico_col = colonna < 0 ? 0 : colonna + 1;
}

void ex_list_set_drag_count(ExWindow f, unsigned int n)
{
    Lista *L = lista_da_h(f);

    if (L) L->trascina_n = n;
}

int ex_list_row_at(ExWindow f, int y)
{
    Oggetto     *co = ogg(f);
    Lista       *L  = co ? lista_di(co) : 0;
    int          ox, oy, d;
    unsigned int r;

    if (!L || L->n == 0 || L->vista) return -1;   /* icons: ex_list_item_at */
    origine(co, &ox, &oy);
    (void)ox;
    d = y - (oy + co->y) - 2;
    if (d < 0) return -1;
    r = L->primo + (unsigned int)(d / LISTA_RIGA_H);
    return r < L->n ? (int)r : -1;
}

int ex_popup_menu(ExWindow f, int x, int y, const char *const *voci, int n)
{
    Oggetto     *r = radice(f);
    ExWindow   p;
    ExMsg        m;
    unsigned int sw = 0, sh = 0;
    int          i, w = 60, h, sx, sy;

    if (!r || !voci || n < 1) return -1;
    if (n > g_cm_posti) {
        int *v = (int *)realloc(g_cm_indice, (size_t)n * sizeof(int));

        if (!v) return -1;
        g_cm_indice = v;
        g_cm_posti  = n;
    }
    g_cm_n = 0;
    for (i = 0; i < n; i++) {
        int lw;
        if (!voci[i] || !strcmp(voci[i], "-")) continue;   /* separatori: niente */
        lw = ex_text_width(0, voci[i]) + 24;
        if (lw > w) w = lw;
        g_cm_indice[g_cm_n++] = i;
    }
    if (g_cm_n == 0) return -1;
    h = g_cm_n * LISTA_RIGA_H + 8;

    /* dove si e' cliccato, sullo schermo, e dentro lo schermo */
    ex_screen_size(&sw, &sh);
    sx = r->x + x;
    sy = r->y + y;
    if (sw && sx + w > (int)sw) sx = (int)sw - w;
    if (sh && sy + h > (int)sh) sy = (int)sh - h;
    if (sx < 0) sx = 0;
    if (sy < 0) sy = 0;

    g_cm_scelta = -2;
    p = ex_create("window", "", EX_BORDER | EX_TOPMOST | EX_MODAL | EX_POPUP,
                sx, sy, w, h, 0, 0, cm_proc);
    if (!p) return -1;
    g_cm_lista = ex_create("list", "", EX_CHILD, 2, 2, w - 4, h - 4, p, 1, 0);
    for (i = 0; i < g_cm_n; i++) ex_list_add(g_cm_lista, voci[g_cm_indice[i]]);
    ex_list_select(g_cm_lista, 0);
    ex_set_focus(g_cm_lista);
    ex_default_proc(p, EXM_PAINT, 0, 0);
    ex_update(p);

    while (g_cm_scelta == -2 && ex_get_message(&m)) ex_dispatch(&m);

    ex_destroy(p);
    /* ! THE REDRAW GOES THROUGH THE WINDOW'S OWN PROCEDURE, not the base
     * (30 September 2026). The base fills the window with grey and draws the
     * controls: right for a window made of controls, wrong for one that paints
     * its own pixels. The desktop turned grey as soon as «Nuova cartella» was
     * chosen, and stayed grey while it asked for the name. The same lesson as
     * ex_dispatch (18 August 2026); a procedure that does not handle
     * EXM_PAINT falls back to the base by itself. */
    {
        ExWindow rh = radice_h(f);
        Oggetto   *ro = ogg(rh);

        long       esito = 1;

        if (ro && ro->proc) esito = ro->proc(rh, EXM_PAINT, 0, 0);
        if (esito != 0 && esito != EX_NO_REDRAW)
            ex_default_proc(rh, EXM_PAINT, 0, 0);
        ex_update(rh);
    }
    return g_cm_scelta < 0 ? -1 : g_cm_scelta;
}

/* Brings one of OUR windows to the front with the keyboard focus, by its
 * handle: the program does not know the server's id, the toolkit does. */
void ex_activate(ExWindow f)
{
    Oggetto *r = radice(f);

    if (r && r->win_id) finestra_chiedi(WIN_MSG_ATTIVA, r->win_id);
}

void ex_close_others(void)
{
    if (!server_trova()) return;
    ipc_send((unsigned int)g_server, WIN_MSG_CHIUDI_ALTRE, 0, 0);
}
void ex_minimize_window_id(unsigned int id) { finestra_chiedi(WIN_MSG_RIDUCI, id); }

void ex_clear_focus(ExWindow f)
{
    Oggetto *r = radice(f);

    if (!r) return;
    r->fuoco = 0;
}

/* =============================================================================
 * ex_tab_content — Tab from the last control into the window's own content
 *
 * ! ASKED BY THE BROWSER, 23 September 2026. The toolkit ate every Tab and
 * cycled among its own controls, so a page drawn by the application — links
 * and form fields that are rectangles, not toolkit objects — could never be
 * reached from the keyboard. Firefox goes from the toolbar into the page; with
 * this switch on, a Tab on the LAST control (or with nothing focused) takes
 * the focus away from the toolkit and reaches the application as EXM_KEY.
 * The application gives it back with ex_set_focus() when its own stops end.
 *
 * ! OFF BY DEFAULT: a dialog made only of controls keeps cycling as before.
 * ============================================================================= */
void ex_tab_content(ExWindow f, int si)
{
    Oggetto *r = radice(f);

    if (r) r->tab_contenuto = (unsigned char)(si != 0);
}

void ex_set_focus(ExWindow f)
{
    Oggetto *o = ogg(f);

    if (!o) return;

    /* Si passa la RADICE come prima cosa: il fuoco e' un campo della finestra
     * di primo livello, non del controllo. Chi chiama ha in mano il controllo
     * e non deve sapere anche chi sia suo padre. */
    fuoco_metti(radice_h(f), f);
}

/* Chi ha il fuoco adesso, o 0. Vale la radice, non il controllo che si passa:
 * il fuoco e' un campo della finestra di primo livello. */
ExWindow ex_get_focus(ExWindow f)
{
    Oggetto *r = radice(f);

    return r ? r->fuoco : 0;
}

/* Il prossimo controllo che accetta il fuoco, in ordine di creazione. */
/* La finestra MDI che contiene questo oggetto, se ce n'e' una: definita piu'
 * avanti, insieme alle altre di servizio dell'MDI. */
static ExWindow mdi_di(ExWindow c);

/* ! TAB GIRA DENTRO LA FINESTRA ATTIVA, non per tutta l'applicazione. In un
 * MDI i controlli sono quelli di tutte le finestre messi insieme, e un Tab che
 * uscisse dalla finestra su cui si sta lavorando per finire in una dietro
 * sarebbe un fuoco che si perde: si vedrebbe un cursore lampeggiare in una
 * finestra che non si sta guardando. Il giro si chiude dentro quella attiva. */
static ExWindow fuoco_mdi_di(ExWindow f)
{
    Oggetto *r = radice(f);

    return r ? mdi_di(r->fuoco) : 0;
}

/* Is there a focusable control AFTER the one that has the focus now? The same
 * walk as fuoco_avanti, without moving anything. */
static int fuoco_ce_dopo(ExWindow f)
{
    Oggetto *r = radice(f);
    ExWindow dentro = fuoco_mdi_di(f);
    int i, partenza = -1;

    if (!r || !r->fuoco) return 0;
    for (i = 0; i < (int)g_ogg_posti; i++) {
        if (!(*OGG(i)).usato || (*OGG(i)).padre == 0) continue;
        if (radice((ExWindow)(i + 1)) != r) continue;
        if (!accetta_fuoco(&(*OGG(i)))) continue;
        if (mdi_di((ExWindow)(i + 1)) != dentro) continue;
        if ((ExWindow)(i + 1) == r->fuoco) { partenza = i; continue; }
        if (partenza >= 0) return 1;
    }
    return 0;
}

static void fuoco_avanti(ExWindow f)
{
    Oggetto *r = radice(f);
    ExWindow dentro = fuoco_mdi_di(f);
    int i, partenza = -1, primo = -1;

    if (!r) return;

    for (i = 0; i < (int)g_ogg_posti; i++) {
        if (!(*OGG(i)).usato || (*OGG(i)).padre == 0) continue;
        if (radice((ExWindow)(i + 1)) != r) continue;
        if (!accetta_fuoco(&(*OGG(i)))) continue;
        if (mdi_di((ExWindow)(i + 1)) != dentro) continue;
        if (primo < 0) primo = i;
        if ((ExWindow)(i + 1) == r->fuoco) { partenza = i; continue; }
        if (partenza >= 0) { fuoco_metti(f, (ExWindow)(i + 1)); return; }
    }
    if (primo >= 0) fuoco_metti(f, (ExWindow)(primo + 1));
}

/* Shift+Tab: the one before, wrapping to the last (27 September 2026). Both
 * keys went FORWARD until then, which nobody expects — and the test of the
 * editor's «Sostituisci» picked a button it did not mean. */
static void fuoco_indietro(ExWindow f)
{
    Oggetto *r = radice(f);
    ExWindow dentro = fuoco_mdi_di(f);
    int i, prima = -1, ultimo = -1, trovato = 0;

    if (!r) return;

    for (i = 0; i < (int)g_ogg_posti; i++) {
        if (!(*OGG(i)).usato || (*OGG(i)).padre == 0) continue;
        if (radice((ExWindow)(i + 1)) != r) continue;
        if (!accetta_fuoco(&(*OGG(i)))) continue;
        if (mdi_di((ExWindow)(i + 1)) != dentro) continue;
        if ((ExWindow)(i + 1) == r->fuoco) trovato = 1;
        else if (!trovato) prima = i;
        ultimo = i;
    }
    if (trovato && prima >= 0) fuoco_metti(f, (ExWindow)(prima + 1));
    else if (ultimo >= 0)      fuoco_metti(f, (ExWindow)(ultimo + 1));
}

/* =============================================================================
 * IL RITAGLIO — una finestra dentro una finestra deve stare dentro
 *
 * ! FINO A OGGI IL DISEGNO SI RITAGLIAVA SU UNA COSA SOLA: la zona di pixel
 * della finestra di primo livello. Bastava, perche' un controllo sta dove chi
 * scrive il programma l'ha messo e non si muove. Una finestra MDI si MUOVE, e
 * puo' essere trascinata mezza fuori dal suo contenitore: senza ritaglio, la
 * meta' di fuori si disegnerebbe sopra i controlli che stanno accanto al
 * contenitore — e il difetto si vedrebbe solo trascinando.
 *
 * ! E' UNO SOLO E NON UNA PILA, apposta. Un ritaglio annidato servirebbe se il
 * disegno fosse ricorsivo su piu' livelli di finestre dentro finestre; qui i
 * livelli sono due — il contenitore e i suoi figli — e chi disegna calcola
 * l'INTERSEZIONE dei due prima di posarlo. Una pila sarebbe un'altra struttura
 * da svuotare quando qualcuno esce da un ramo per errore.
 *
 * ! IL COSTO E' UN CONFRONTO PER PIXEL QUANDO E' ACCESO, e zero quando e'
 * spento — il caso di ogni finestra che non usa l'MDI.
 * ============================================================================= */
static int g_clip = 0;
static int g_clip_x1, g_clip_y1, g_clip_x2, g_clip_y2;

static void clip_metti(int x, int y, int w, int h)
{
    g_clip = 1;
    g_clip_x1 = x; g_clip_y1 = y;
    g_clip_x2 = x + w; g_clip_y2 = y + h;
}

/* L'intersezione con quello che c'e' gia': chi disegna dentro un figlio non
 * deve ricordarsi del contenitore. */
static void clip_stringi(int x, int y, int w, int h)
{
    if (!g_clip) { clip_metti(x, y, w, h); return; }
    if (x > g_clip_x1) g_clip_x1 = x;
    if (y > g_clip_y1) g_clip_y1 = y;
    if (x + w < g_clip_x2) g_clip_x2 = x + w;
    if (y + h < g_clip_y2) g_clip_y2 = y + h;
}

static void clip_togli(void) { g_clip = 0; }

/* The same clip, for a program that draws a part of its window by itself and
 * must not spill out of it (30 September 2026): exide's canvas, where a form
 * wider than the canvas covered the property list. One rectangle, in the
 * window's pixels as ex_fill_rect takes them; w or h 0 takes it away, and a
 * program that sets it takes it away before returning from its drawing -
 * the toolkit's own drawing comes after. */
void ex_set_clip(ExWindow f, int x, int y, int w, int h)
{
    (void)f;
    if (w <= 0 || h <= 0) clip_togli();
    else clip_metti(x, y, w, h);
}

static int clip_dentro(int x, int y)
{
    if (!g_clip) return 1;
    return x >= g_clip_x1 && y >= g_clip_y1 && x < g_clip_x2 && y < g_clip_y2;
}

/* =============================================================================
 * ritaglia() — i limiti si calcolano UNA VOLTA, non una volta per pixel
 *
 * ! E' LA DIFFERENZA FRA MEZZO MILIONE DI CONFRONTI E QUATTRO. Il disegno di
 * questo toolkit passava da punto(), che per OGNI pixel fa due controlli sul
 * puntatore, quattro confronti di limiti e una chiamata a clip_dentro(). Un
 * riempimento a schermo pieno sono 480000 chiamate di funzione con cinque
 * salti condizionali ciascuna, per scrivere 480000 parole: il lavoro utile
 * era la parte piccola.
 *
 * Un rettangolo pero' o e' dentro o e' fuori nella stessa misura per tutti i
 * suoi pixel. Si interseca una volta con l'oggetto e con il ritaglio attivo,
 * e quello che resta si scrive senza piu' chiedere niente a nessuno.
 *
 * Rende 0 se dell'intersezione non resta niente — e allora non si scrive
 * proprio, che e' l'altra meta' del guadagno: una finestra coperta non paga
 * un ciclo.
 *
 * ! IL RETTANGOLO SI MODIFICA SUL POSTO. Chi chiama deve tenersi da parte
 * l'angolo di partenza se gli serve — ex_pixmap lo fa, perche' di quanto il
 * ritaglio ha spostato l'angolo si deve spostare anche la sorgente.
 * ============================================================================= */
static int ritaglia(const Oggetto *r, int *x, int *y, int *w, int *h)
{
    int x1, y1, x2, y2;

    if (!r || !r->pix) return 0;
    if (*w <= 0 || *h <= 0) return 0;

    x1 = *x; y1 = *y; x2 = *x + *w; y2 = *y + *h;

    if (x1 < 0)     x1 = 0;
    if (y1 < 0)     y1 = 0;
    if (x2 > r->w)  x2 = r->w;
    if (y2 > r->h)  y2 = r->h;

    if (g_clip) {
        if (x1 < g_clip_x1) x1 = g_clip_x1;
        if (y1 < g_clip_y1) y1 = g_clip_y1;
        if (x2 > g_clip_x2) x2 = g_clip_x2;
        if (y2 > g_clip_y2) y2 = g_clip_y2;
    }

    if (x1 >= x2 || y1 >= y2) return 0;

    *x = x1; *y = y1; *w = x2 - x1; *h = y2 - y1;
    return 1;
}

/* =============================================================================
 * ! THE THEME (exwin.so 0.026, debug/implementazione_TEMA001). The colours
 * and the relief of the controls come from an ExTema (extema.c): today the
 * classic one, the one the user chose. The toolkit keeps everything that
 * decides WHERE things are - sizes, rows, the caret, the clicks - and the
 * text, which the engine would write with the 8x16 font only (no UTF-8, no
 * TrueType): the engine paints the surfaces under it.
 * ============================================================================= */
static const ExTema *g_tema = &extema_classico;
#define TC (g_tema->c)

/* the canvas of the top-level window of f, with the current clip */
static int tela_di(ExWindow f, ExTela *t)
{
    Oggetto *r = radice(f);

    if (!r || !r->pix) return 0;
    ext_tela(t, r->pix, r->w, r->h, (int)r->passo_px);
    if (g_clip) ext_ritaglio(t, g_clip_x1, g_clip_y1,
                             g_clip_x2 - g_clip_x1, g_clip_y2 - g_clip_y1);
    return 1;
}

/* the theme's relief: two rings in the classic theme */
static void rilievo_tema(ExWindow f, int x, int y, int w, int h, int incavato)
{
    ExTela t;

    if (w < 4 || h < 4 || !tela_di(f, &t)) return;
    ext_bordo3d(&t, g_tema, x, y, w, h, incavato);
}

/* a pressable piece (scroll arrows, the thumb, the combo button): the face of
 * the theme's button */
static void tasto_tema(ExWindow f, int x, int y, int w, int h, int premuto)
{
    ExTela t;

    if (w < 4 || h < 4 || !tela_di(f, &t)) return;
    ext_pulsante_fondo(&t, g_tema, x, y, w, h, premuto ? EXT_PREMUTO : 0);
}

unsigned int ex_tema_colore(int quale)
{
    switch (quale) {
    case EX_TC_FONDO:          return TC.fondo;
    case EX_TC_TESTO:          return TC.testo;
    case EX_TC_TESTO_SPENTO:   return TC.testo_spento;
    case EX_TC_CAMPO:          return TC.campo;
    case EX_TC_CAMPO_TESTO:    return TC.campo_testo;
    case EX_TC_ACCENTO:        return TC.accento;
    case EX_TC_ACCENTO_TESTO:  return TC.accento_testo;
    case EX_TC_LUCE:           return TC.luce;
    case EX_TC_OMBRA:          return TC.ombra;
    case EX_TC_BORDO:          return TC.bordo;
    case EX_TC_SCRIVANIA:      return TC.desktop_a;
    default:                   return TC.fondo;
    }
}

const char *ex_tema_nome(void) { return g_tema->nome; }

/* -----------------------------------------------------------------------------
 * Disegnare
 * --------------------------------------------------------------------------- */
static void punto(Oggetto *r, int x, int y, unsigned int c)
{
    if (!r || !r->pix) return;
    if (x < 0 || y < 0 || x >= r->w || y >= r->h) return;
    if (!clip_dentro(x, y)) return;
    r->pix[(unsigned int)y * r->passo_px + (unsigned int)x] = c;
}

/* =============================================================================
 * ! FONDERE VUOL DIRE LEGGERE IL PIXEL CHE C'E' GIA', e fino a oggi il disegno
 * di questo toolkit non ha mai letto niente: scriveva e basta. E' il cambio
 * che l'antialiasing porta con se' e che vale la pena dire, perche' ha una
 * conseguenza — cio' che sta sotto una lettera deve essere gia' disegnato
 * quando la lettera arriva. Per un'etichetta su un pannello grigio e' sempre
 * vero; per chi disegnasse il testo prima dello sfondo, non piu'.
 *
 * ! LA DIVISIONE PER 255 NON SI FA, e non e' pignoleria da ottimizzatore:
 * questa funzione gira per ogni pixel di ogni lettera di ogni ridisegno, e su
 * un Pentium 133 una divisione costa quaranta cicli. L'identita' usata qui —
 * sommare al numero il suo ottavo di spostamento e poi spostare — rende
 * esattamente v/255 per ogni v che puo' uscire da questo prodotto, con due
 * addizioni e due spostamenti.
 * ============================================================================= */
static unsigned int fondi_canale(unsigned int davanti, unsigned int dietro,
                                 unsigned int a)
{
    unsigned int v = davanti * a + dietro * (255u - a) + 128u;

    return (v + (v >> 8)) >> 8;
}

static void punto_fuso(Oggetto *r, int x, int y, unsigned int c, unsigned int a)
{
    unsigned int i, d;

    if (!r || !r->pix) return;
    if (x < 0 || y < 0 || x >= r->w || y >= r->h) return;
    if (!clip_dentro(x, y)) return;
    if (a == 0) return;

    i = (unsigned int)y * r->passo_px + (unsigned int)x;

    /* Copertura piena: si scrive e basta, come si e' sempre fatto. E' il caso
     * piu' frequente dentro una lettera, e non deve pagare la fusione. */
    if (a >= 255) { r->pix[i] = c; return; }

    d = r->pix[i];
    r->pix[i] =
        (fondi_canale((c >> 16) & 0xFFu, (d >> 16) & 0xFFu, a) << 16) |
        (fondi_canale((c >>  8) & 0xFFu, (d >>  8) & 0xFFu, a) <<  8) |
         fondi_canale( c        & 0xFFu,  d        & 0xFFu, a);
}

void ex_fill_rect(ExWindow f, int x, int y, int w, int h, unsigned int c)
{
    Oggetto      *r = radice(f);
    unsigned int *riga;
    int           i, j;

    if (!ritaglia(r, &x, &y, &w, &h)) return;

    riga = r->pix + (unsigned int)y * r->passo_px + (unsigned int)x;

    for (j = 0; j < h; j++) {
        for (i = 0; i < w; i++) riga[i] = c;
        riga += r->passo_px;
    }
}

/* =============================================================================
 * ex_pixmap — posare un rettangolo di pixel gia' pronti
 *
 * ! SENZA QUESTA, UN'IMMAGINE SI DISEGNAVA UN PIXEL PER CHIAMATA. Il lettore
 * BMP faceva `ex_fill_rect(f, x+i, y+j, 1, 1, c)`: per un'immagine 800x600 sono
 * 480000 chiamate di funzione, ognuna con il suo controllo dei limiti — e
 * attraverso i ponti della libreria condivisa, ognuna anche un salto
 * indiretto. Qui i limiti si controllano una volta e si copia per righe.
 *
 * ! I PIXEL SONO ARGB A 32 BIT, come dappertutto nel toolkit: chi decodifica
 * un formato produce quello, e non deve sapere com'e' fatto lo schermo. La
 * conversione a 16 o 24 bit la fa il server, in un posto solo.
 *
 * `passo` e' quanti pixel c'e' fra l'inizio di una riga e l'inizio della
 * successiva: serve a posare un RITAGLIO di un'immagine piu' grande senza
 * doverla ricopiare.
 * ============================================================================= */
void ex_pixmap(ExWindow f, int x, int y, int w, int h,
               const unsigned int *px, unsigned int passo)
{
    Oggetto *r = radice(f);
    int j;

    int x0 = x, y0 = y;

    if (!r || !r->pix || !px || w <= 0 || h <= 0) return;
    if (passo == 0) passo = (unsigned int)w;

    /* ! IL RITAGLIO SI FA UNA VOLTA, E POI SI COPIA PER RIGHE INTERE. Prima
     * il ritaglio orizzontale era dentro il ciclo dei pixel: due confronti
     * per pixel, cioe' un milione di confronti per un'immagine a schermo
     * pieno, per copiare mezzo milione di parole. */
    if (!ritaglia(r, &x, &y, &w, &h)) return;

    /* Di quanto il ritaglio ha spostato l'angolo si sposta anche la
     * sorgente, altrimenti si posa il pezzo sbagliato dell'immagine. */
    px += (unsigned int)(y - y0) * passo + (unsigned int)(x - x0);

    for (j = 0; j < h; j++)
        memcpy(r->pix + (unsigned int)(y + j) * r->passo_px + (unsigned int)x,
               px + (unsigned int)j * passo,
               (unsigned int)w * sizeof(unsigned int));
}

/* The same, blending each pixel by its alpha over what is already there
 * (30 September 2026, @IMG-FORMATI): a transparent logo of a web page over
 * the page's own background, whatever colour it is. Alpha 255 is copied, 0
 * is skipped: a photo costs one test per pixel. */
void ex_pixmap_blend(ExWindow f, int x, int y, int w, int h,
                    const unsigned int *px, unsigned int passo)
{
    Oggetto *r = radice(f);
    int i, j, x0 = x, y0 = y;

    if (!r || !r->pix || !px || w <= 0 || h <= 0) return;
    if (passo == 0) passo = (unsigned int)w;
    if (!ritaglia(r, &x, &y, &w, &h)) return;
    px += (unsigned int)(y - y0) * passo + (unsigned int)(x - x0);
    for (j = 0; j < h; j++) {
        const unsigned int *s = px + (unsigned int)j * passo;
        unsigned int       *d = r->pix + (unsigned int)(y + j) * r->passo_px + (unsigned int)x;

        for (i = 0; i < w; i++) {
            unsigned int v = s[i], a = v >> 24, o = d[i];
            if (a == 255) { d[i] = v; continue; }
            if (a == 0) continue;
            d[i] = (fondi_canale((v >> 16) & 0xFFu, (o >> 16) & 0xFFu, a) << 16) |
                   (fondi_canale((v >> 8) & 0xFFu, (o >> 8) & 0xFFu, a) << 8) |
                   fondi_canale(v & 0xFFu, o & 0xFFu, a);
        }
    }
}

void ex_draw_rect(ExWindow f, int x, int y, int w, int h, unsigned int c)
{
    ex_fill_rect(f, x, y, w, 1, c);
    ex_fill_rect(f, x, y + h - 1, w, 1, c);
    ex_fill_rect(f, x, y, 1, h, c);
    ex_fill_rect(f, x + w - 1, y, 1, h, c);
}

/* =============================================================================
 * IL RILIEVO — il perche' sta in exwin.h, qui c'e' solo l'aritmetica
 *
 * ! GLI ANGOLI APPARTENGONO ALLA LUCE, e non e' un dettaglio da lasciare al
 * caso: le due righe si incontrano in due angoli, e chi dei due ci arriva per
 * ultimo decide come si vede lo spigolo. Disegnando prima l'ombra e poi la
 * luce, l'angolo in alto a destra e quello in basso a sinistra restano chiari
 * — che e' come si vede uno spigolo illuminato da sopra a sinistra. Al
 * contrario si ottiene un rettangolo che sembra ritagliato male.
 * ============================================================================= */
static void bordo3d(ExWindow f, int x, int y, int w, int h,
                    unsigned int sopra, unsigned int sotto)
{
    if (w <= 0 || h <= 0) return;

    ex_fill_rect(f, x, y + h - 1, w, 1, sotto);            /* il fondo   */
    ex_fill_rect(f, x + w - 1, y, 1, h, sotto);            /* la destra  */
    ex_fill_rect(f, x, y, w, 1, sopra);                    /* la cima    */
    ex_fill_rect(f, x, y, 1, h, sopra);                    /* la sinistra*/
}

/* one ring, as always (programs draw inside it), in the theme's colours */
void ex_draw_raised(ExWindow f, int x, int y, int w, int h)
{
    bordo3d(f, x, y, w, h, TC.luce, TC.ombra);
}

void ex_draw_sunken(ExWindow f, int x, int y, int w, int h)
{
    bordo3d(f, x, y, w, h, TC.ombra, TC.luce);
}

/* =============================================================================
 * I FONT
 *
 * ! IL FONT DI SISTEMA E' DESCRITTO DALLA STESSA STRUTTURA DI QUELLI CHE SI
 * CARICANO, e non e' un vezzo: e' cio' che tiene UNO SOLO il ciclo che accende
 * i pixel. Con due strade — una per l'8x16 compilato dentro e una per i file —
 * la seconda nascerebbe copiando la prima, e da quel momento un difetto andrebbe
 * corretto due volte. Qui l'8x16 e' semplicemente un font a larghezza fissa 8,
 * alto 16, che sta in memoria invece che su disco.
 *
 * ! LA LINEA DI BASE E' 14, ED E' MISURATA DAI GLIFI, non scelta. A, H, X
 * finiscono alla riga 13; la coda di Q scende alla 14 e le discendenti di g, p,
 * q, y arrivano alla 15. Serve a chi deve allineare due font diversi sulla
 * stessa riga di testo — cioe' al browser, il giorno che ne usera' due.
 *
 * ! LE LARGHEZZE SONO ZERO PERCHE' IL FONT E' FISSO, e chi legge questa riga
 * deve poterlo verificare senza fidarsi: exfont_larghezza_car() con `fisso`
 * rende larg_max e non tocca mai la tabella. Un font non fisso con le larghezze
 * a zero sarebbe invece un disegno tutto sovrapposto nell'angolo.
 * ============================================================================= */
/* ! OTTO NON BASTAVANO, E IL MODO IN CUI SI SCOPRIVA ERA IL PEGGIORE. Il nono
 * `ex_font_open` rendeva 0 — che E' il font di sistema, non un errore — quindi
 * il programma continuava e disegnava con un carattere diverso. `fontprova` su
 * una directory con dodici facce ne apriva otto e dichiarava «NON aperto» le
 * altre quattro: sembrava che quattro FILE fossero guasti, e invece era la
 * tabella che era finita.
 *
 * ! MA IL NUMERO NON E' IL PUNTO: OGNI VOCE TENEVA UNA COPIA DEL FILE. Un
 * TrueType di Liberation pesa fra i 280 e i 410 kilobyte, e il browser apre la
 * STESSA faccia a cinque o sei corpi diversi — cinque copie degli stessi
 * quattrocento kilobyte, su una macchina che ne ha trentadue milioni. Alzare
 * il limite e basta avrebbe trasformato un difetto visibile in un esaurimento
 * di memoria, che si vede molto piu' tardi e molto peggio.
 *
 * Adesso i BYTE del file stanno in una riserva a parte, con un contatore: la
 * stessa faccia a sei corpi e' un file solo in memoria e sei voci qui. E le
 * voci possono essere molte, perche' una voce da sola non pesa niente. */
/* ! 96 E NON 48 DAL 28 SETTEMBRE 2026: il navigatore da solo ne vuole fino a
 * 64 (una faccia per corpo), e con la voce intera di Wikipedia i 24 che si
 * teneva finivano — il titolo usciva col carattere normale. Un posto costa
 * poco: il file e' condiviso, e i glifi si fanno solo quando servono. */
#define FONT_INIZIO     96      /* the first slots, then doubling (exwin.so 0.020) */

/* ! E DODICI FILE ERANO «LE NOSTRE DODICI FACCE», cioe' un CONTO e non un
 * confine: lo stesso errore dell'otto qui sopra, rifatto un piano piu' in la'.
 * In /exwin/font i file sono TREDICI — le dodici Liberation piu' DejaVuSans,
 * che sta li' come riserva per i caratteri che le altre non hanno.
 *
 * ! E IL TREDICESIMO E' IL PEGGIORE CHE POTESSE TOCCARE. I file si aprono
 * nell'ordine in cui la directory li rende, cioe' alfabetico, e ultimo di
 * quell'ordine viene LiberationSerif-Regular.ttf: il carattere con cui il
 * browser scrive il testo normale. `fontprova` lo dichiarava «NON CARICATO» in
 * rosso — sembrava un file guasto, o una copia sbagliata dall'installatore —
 * mentre gli altri dodici si aprivano benissimo. Non era il file: era questa
 * tabella, finita.
 *
 * ! VENTIQUATTRO NON E' «TREDICI PIU' UN MARGINE». Una voce qui pesa
 * centoquaranta byte e NON tiene piu' i byte del font — quelli stanno nella
 * riserva condivisa, contati — quindi il tetto puo' stare largo senza costare
 * niente. Chi copia un .ttf dentro /exwin/font, che fontprova.c dichiara come
 * cosa da fare, non deve tornare qui a contare. */
#define FILE_INIZIO     24      /* the first slots, then doubling (exwin.so 0.020) */

typedef struct {
    int            usato;
    int            file;        /* indice in g_file, -1 = nessuno */
    int            corpo;       /* a che misura e' aperto: serve al ripiego */
    ExFontDati     f;           /* se e' un EXFN */
    ExTtf          ttf;         /* se e' un TrueType: sta in exfont.so */
} FontAperto;

/* Pointer tables: font_di() hands out g_font[i]->f, so an entry never
 * moves; the table of pointers does. */
static FontAperto  **g_font = 0;
static unsigned int  g_font_posti = 0;

/* I byte dei file, condivisi fra tutti i corpi della stessa faccia. */
typedef struct {
    char           percorso[128];
    unsigned char *dati;
    int            n;
    int            quanti;      /* quante voci di g_font lo usano */
} FontFile;

static FontFile    **g_file = 0;
static unsigned int  g_file_posti = 0;

static const ExFontDati g_sistema = {
    16,     /* altezza   */
    14,     /* base      */
    0,      /* primo     */
    256,    /* quanti    */
    8,      /* larg_max  */
    1,      /* passo     */
    1,      /* fisso     */
    0,      /* larghezze: non si guarda, il font e' fisso */
    font8x16
};

/* ! UN MANICO CHE NON VALE PIU' RENDE IL FONT DI SISTEMA, non zero. Chi scrive
 * un'etichetta con un font che nel frattempo e' stato chiuso vedra' un
 * carattere diverso da quello che voleva; se rendesse zero non vedrebbe NIENTE,
 * e una finestra vuota non dice da dove cominciare a cercare. */
static const ExFontDati *font_di(ExFont h)
{
    if (h == 0 || h > g_font_posti) return &g_sistema;
    if (!g_font[h - 1]->usato)   return &g_sistema;
    return &g_font[h - 1]->f;
}

/* =============================================================================
 * IL TRUETYPE STA IN exfont.so, E SI APRE AL PRIMO FONT CHE LO CHIEDE
 *
 * ! STESSO PATTO DI eximg.so, per la stessa ragione. Il contenitore TrueType,
 * l'appiattimento delle curve, il rasterizzatore e la cache sono «qualcosa che
 * costa»: una barra delle applicazioni o un orologio non ne aprono uno mai, e
 * non devono pagarlo. Il lettore dei font BITMAP invece sta qui dentro, perche'
 * quello lo usano tutti — vedi il commento in lib/exfont/exfont.h.
 *
 * ! E SE exfont.so NON C'E', NON SI MUORE: il font non si apre, ex_font_open()
 * rende 0, e zero e' il font di sistema. Il testo esce con un carattere diverso
 * da quello voluto e il programma continua. Farlo morire vorrebbe dire che
 * installare mezza libreria grafica spegne applicazioni che funzionerebbero.
 * ============================================================================= */
static struct {
    int    cercata;
    ExTtf  (*apri)(const unsigned char *, unsigned int, int);
    void   (*chiudi)(ExTtf);
    int    (*altezza)(ExTtf);
    int    (*base)(ExTtf);
    int    (*larghezza_car)(ExTtf, unsigned int);
    const unsigned char *(*glifo)(ExTtf, unsigned int, int *, int *, int *, int *);
    int    (*ha_glifo)(ExTtf, unsigned int);
} T;

static int exfont_pronta(void)
{
    static const char *const dove[] = {
        "/exwin/lib/exfont.so",
        "/cdrom/exwin/lib/exfont.so"
    };
    const ExLibTesta *t;

    if (!T.cercata) {
        T.cercata = 1;      /* prima del tentativo: se manca, non si ricerca */
        t = exlib_apri_fra(dove, (int)(sizeof dove / sizeof dove[0]));
        if (t) {
            T.apri = (ExTtf (*)(const unsigned char *, unsigned int, int))
                     exlib_simbolo(t, "exttf_apri");
            T.chiudi = (void (*)(ExTtf))exlib_simbolo(t, "exttf_chiudi");
            T.altezza = (int (*)(ExTtf))exlib_simbolo(t, "exttf_altezza");
            T.base = (int (*)(ExTtf))exlib_simbolo(t, "exttf_base");
            T.larghezza_car = (int (*)(ExTtf, unsigned int))
                              exlib_simbolo(t, "exttf_larghezza_car");
            T.glifo = (const unsigned char *(*)(ExTtf, unsigned int,
                                                int *, int *, int *, int *))
                      exlib_simbolo(t, "exttf_glifo");

            /* ! QUESTO NON SI PRETENDE, ed e' voluto: una exfont.so piu'
             * vecchia di questo toolkit non ce l'ha, e senza di lui il
             * ripiego non si fa — ma tutto il resto continua a funzionare
             * esattamente come prima. Metterlo fra gli obbligatori qui sotto
             * avrebbe reso illeggibile ogni testo su un sistema misto. */
            T.ha_glifo = (int (*)(ExTtf, unsigned int))
                         exlib_simbolo(t, "exttf_ha_glifo");
        }
    }

    /* Uno solo senza gli altri vuol dire una exfont.so piu' vecchia di questo
     * toolkit: si rinuncia invece di chiamare un indirizzo nullo. */
    return T.apri && T.chiudi && T.altezza && T.base &&
           T.larghezza_car && T.glifo;
}

/* ! IL FORMATO SI RICONOSCE DAI PRIMI BYTE, NON DAL NOME. Un file di font
 * arriva anche dalla rete, e li' il nome lo sceglie chi sta dall'altra parte.
 * 0x00010000 e' TrueType, 'true' e' la variante di Apple. */
static int e_truetype(const unsigned char *d, int n)
{
    if (n < 4) return 0;
    if (d[0] == 0 && d[1] == 1 && d[2] == 0 && d[3] == 0) return 1;
    return d[0] == 't' && d[1] == 'r' && d[2] == 'u' && d[3] == 'e';
}

/* Legge un file intero in memoria fresca. Rende il buffer e scrive quanti byte
 * sono, oppure 0. */
static unsigned char *file_intero(const char *percorso, int *quanti)
{
    int            fd, n, k;
    long           misura;
    unsigned char *d;

    *quanti = 0;

    fd = open(percorso, O_RDONLY);
    if (fd < 0) return 0;

    /* ! LA MISURA SI CHIEDE AL FILE, NON SI INDOVINA. Qui c'era un tetto di
     * 256 KB copiato da ex_draw_image(), e i font Liberation ne pesano da 280 a
     * 420: si leggevano TRONCATI, e non se ne apriva nemmeno uno. Il difetto
     * non si e' visto come «buffer piccolo» ma come «nessun font si carica»,
     * ed e' stato il controllo di troncamento dentro ttf_apri() a fermarli —
     * cioe' la cosa giusta e' successa per la ragione giusta, ma il tetto
     * restava sbagliato.
     *
     * ! IL TETTO C'E' ANCORA, ED E' PIU' ALTO PERCHE' NON SI CARICA UN FILE
     * QUALUNQUE IN MEMORIA. Un font di sedici megabyte non e' un font: e' un
     * modo di far finire la memoria a chi lo apre. */
    misura = lseek(fd, 0, SEEK_END);
    if (misura <= 0 || misura > 8L * 1024L * 1024L) { close(fd); return 0; }
    (void)lseek(fd, 0, SEEK_SET);

    d = (unsigned char *)malloc((unsigned int)misura);
    if (!d) { close(fd); return 0; }

    n = 0;
    while (n < (int)misura &&
           (k = (int)read(fd, d + n, (unsigned int)((int)misura - n))) > 0)
        n += k;
    close(fd);

    /* Letto meno di quanto il file dichiara: meglio niente che un font a meta'. */
    if (n != (int)misura) { free(d); return 0; }

    *quanti = n;
    return d;
}

/* =============================================================================
 * ! UN FONT SI CERCA IN DUE POSTI, COME TUTTO IL RESTO DI /exwin, e questa
 * riga mancava. Su un sistema installato l'albero sta in /exwin; avviando dal
 * FLOPPY col CD dentro, la radice e' il floppy e /exwin sta sotto /cdrom. E'
 * la stessa regola che seguono gli stub del toolkit, eximg, exfont.so e
 * l'elenco delle applicazioni del program manager.
 *
 * ! IL DIFETTO E' PASSATO PERCHE' LE PROVE ERANO TUTTE CON EXOS_NO_FLOPPY=1,
 * dove la radice E' il CD e quindi /exwin/font esiste davvero. Avviando in
 * modo normale non se ne apriva NESSUNO. E' il genere di cosa che una prova
 * fatta sempre nella stessa configurazione non puo' trovare.
 *
 * ! E STA QUI, NON DENTRO LE APPLICAZIONI. Ogni programma che apre un font
 * avrebbe dovuto conoscere questa faccenda e ricopiarla; chi se ne dimentica
 * scrive un programma che funziona sul suo banco e non sul CD di qualcun
 * altro. Un posto solo, e le applicazioni scrivono il percorso naturale.
 * ============================================================================= */
/* Rende l'indice del file in riserva, caricandolo se serve, o -1. Chi lo
 * ottiene ha gia' un riferimento contato. */
static int file_font(const char *percorso)
{
    int            i, slot = -1, n;
    unsigned char *d;

    for (i = 0; i < (int)g_file_posti; i++) {
        if (g_file[i]->dati && strcmp(g_file[i]->percorso, percorso) == 0) {
            g_file[i]->quanti++;
            return i;
        }
        if (!g_file[i]->dati && slot < 0) slot = i;
    }
    if (slot < 0) {
        slot = (int)g_file_posti;
        if (ptab_cresci((void ***)&g_file, &g_file_posti, FILE_INIZIO, sizeof(FontFile)) != 0)
            return -1;
    }

    d = file_intero(percorso, &n);

    /* ! IL RIPIEGO SU /cdrom STA QUI E NON NELLE APPLICAZIONI. Avviando dal CD
     * la radice E' il CD e «/exwin/font/...» si apre da solo; ma un programma
     * del CD lanciato mentre gira un sistema installato deve trovare i propri
     * dati sotto /cdrom, e chi scrive il programma non deve saperlo. */
    if (!d && percorso[0] == '/') {
        char alt[160];

        strcpy(alt, "/cdrom");
        strncat(alt, percorso, sizeof(alt) - 8);
        d = file_intero(alt, &n);
    }

    /* =========================================================================
     * ! E IL SECONDO RIPIEGO E' IL NOME TUTTO MINUSCOLO, che e' come i font si
     * sono trovati sui dischi installati fino ad agosto 2026.
     *
     * L'installatore abbassava OGNI nome che copiava — regola nata sul floppy,
     * dove FAT in 8.3 rende «KERNEL.BIN» e il caso vero non esiste piu'. Dal CD
     * pero' i nomi vengono da Joliet, che il caso lo conserva: sul disco
     * finivano dodici «liberationserif-regular.ttf» mentre chiunque li apre li
     * chiede con le maiuscole. Su ext2, dove il caso conta, non si apriva
     * NIENTE — e la pagina usciva tutta col font di sistema.
     *
     * ! L'INSTALLATORE E' STATO CORRETTO, MA I DISCHI GIA' INSTALLATI RESTANO
     * COM'ERANO. Questo ripiego e' il ponte: costa una `open` in piu' solo
     * quando la prima e' gia' fallita, e vale anche per chi si copia un .ttf a
     * mano passando da una chiavetta FAT.
     * ===================================================================== */
    if (!d) {
        char alt[160];
        int  i, taglio = 0;

        for (i = 0; percorso[i] && i < (int)sizeof(alt) - 1; i++) {
            alt[i] = percorso[i];
            if (percorso[i] == '/') taglio = i + 1;
        }
        alt[i] = '\0';

        for (i = taglio; alt[i]; i++)
            if (alt[i] >= 'A' && alt[i] <= 'Z')
                alt[i] = (char)(alt[i] - 'A' + 'a');

        if (strcmp(alt, percorso) != 0) d = file_intero(alt, &n);
    }

    if (!d || n <= 0) return -1;

    strncpy(g_file[slot]->percorso, percorso, sizeof(g_file[slot]->percorso) - 1);
    g_file[slot]->percorso[sizeof(g_file[slot]->percorso) - 1] = '\0';
    g_file[slot]->dati   = d;
    g_file[slot]->n      = n;
    g_file[slot]->quanti = 1;
    return slot;
}

static void file_font_lascia(int i)
{
    if (i < 0 || i >= (int)g_file_posti || !g_file[i]->dati) return;
    if (--g_file[i]->quanti > 0) return;

    free(g_file[i]->dati);
    g_file[i]->dati = 0;
    g_file[i]->n    = 0;
    g_file[i]->percorso[0] = '\0';
}

ExFont ex_font_open(const char *percorso, int corpo)
{
    int slot, fi;

    if (!percorso) return 0;

    for (slot = 0; slot < (int)g_font_posti && g_font[slot]->usato; slot++) { }
    if (slot >= (int)g_font_posti &&
        ptab_cresci((void ***)&g_font, &g_font_posti, FONT_INIZIO, sizeof(FontAperto)) != 0)
        return 0;

    fi = file_font(percorso);
    if (fi < 0) return 0;

    if (e_truetype(g_file[fi]->dati, g_file[fi]->n)) {
        if (!exfont_pronta()) { file_font_lascia(fi); return 0; }

        /* Un corpo non chiesto vuol dire «quello di sistema», che e' 16: un
         * font scalabile una misura deve pur averla. */
        g_font[slot]->ttf = T.apri(g_file[fi]->dati, (unsigned int)g_file[fi]->n,
                                  corpo > 0 ? corpo : 16);
        if (!g_font[slot]->ttf) { file_font_lascia(fi); return 0; }
    } else if (!exfont_apri(g_file[fi]->dati, (unsigned int)g_file[fi]->n,
                            &g_font[slot]->f)) {
        file_font_lascia(fi);
        return 0;
    }

    g_font[slot]->file  = fi;
    g_font[slot]->corpo = corpo > 0 ? corpo : 16;
    g_font[slot]->usato = 1;
    return (ExFont)(slot + 1);
}

/* =============================================================================
 * ex_font_find / ex_font_name
 * ========================================================================== */

/* Le dodici facce che EX-OS porta con se'. L'ordine e' famiglia * 4 + stile,
 * con lo stile = grassetto + corsivo * 2: cosi' l'indice e' un conto e non una
 * ricerca. */
static const char *const FACCE[12] = {
    "/exwin/font/LiberationSerif-Regular.ttf",
    "/exwin/font/LiberationSerif-Bold.ttf",
    "/exwin/font/LiberationSerif-Italic.ttf",
    "/exwin/font/LiberationSerif-BoldItalic.ttf",
    "/exwin/font/LiberationSans-Regular.ttf",
    "/exwin/font/LiberationSans-Bold.ttf",
    "/exwin/font/LiberationSans-Italic.ttf",
    "/exwin/font/LiberationSans-BoldItalic.ttf",
    "/exwin/font/LiberationMono-Regular.ttf",
    "/exwin/font/LiberationMono-Bold.ttf",
    "/exwin/font/LiberationMono-Italic.ttf",
    "/exwin/font/LiberationMono-BoldItalic.ttf"
};

#define TROVA_INIZIO 24         /* the first slots, then doubling (exwin.so 0.020) */

typedef struct {
    unsigned char usato, fam, stile;
    short         corpo;
    ExFont        f;
} Trovato;
static Trovato     **g_trovati = 0;
static unsigned int  g_trovati_posti = 0;

static int indice_faccia(int famiglia, int grassetto, int corsivo)
{
    int fam = famiglia;
    int st  = (grassetto ? 1 : 0) + (corsivo ? 2 : 0);

    if (fam < 0 || fam > 2) fam = EX_FAMILY_SANS;
    return fam * 4 + st;
}

const char *ex_font_name(int famiglia, int grassetto, int corsivo)
{
    return FACCE[indice_faccia(famiglia, grassetto, corsivo)];
}

ExFont ex_font_find(int famiglia, int corpo, int grassetto, int corsivo)
{
    int    fam = (famiglia < 0 || famiglia > 2) ? EX_FAMILY_SANS : famiglia;
    int    st  = (grassetto ? 1 : 0) + (corsivo ? 2 : 0);
    int    i, slot = -1;
    ExFont f;

    if (corpo <= 0) corpo = 16;

    for (i = 0; i < (int)g_trovati_posti; i++) {
        if (g_trovati[i]->usato && g_trovati[i]->fam == (unsigned char)fam &&
            g_trovati[i]->stile == (unsigned char)st &&
            g_trovati[i]->corpo == (short)corpo)
            return g_trovati[i]->f;
        if (!g_trovati[i]->usato && slot < 0) slot = i;
    }

    /* ! I RIPIEGHI IN ORDINE, e ognuno e' una rinuncia dichiarata: la faccia
     * chiesta, la normale della stessa famiglia, il sans normale. L'ultimo
     * ripiego e' 0, che E' il font di sistema — non un errore. */
    f = ex_font_open(FACCE[fam * 4 + st], corpo);
    if (!f && st != 0) f = ex_font_open(FACCE[fam * 4], corpo);
    if (!f && fam != EX_FAMILY_SANS) f = ex_font_open(FACCE[EX_FAMILY_SANS * 4], corpo);

    if (slot < 0) {
        unsigned int prima = g_trovati_posti;

        if (ptab_cresci((void ***)&g_trovati, &g_trovati_posti, TROVA_INIZIO, sizeof(Trovato)) == 0)
            slot = (int)prima;
    }
    if (slot >= 0) {
        g_trovati[slot]->usato = 1;
        g_trovati[slot]->fam   = (unsigned char)fam;
        g_trovati[slot]->stile = (unsigned char)st;
        g_trovati[slot]->corpo = (short)corpo;
        g_trovati[slot]->f     = f;
    }
    return f;
}

void ex_font_close(ExFont h)
{
    if (h == 0 || h > g_font_posti) return;
    if (!g_font[h - 1]->usato) return;

    /* ! IL FONT SI CHIUDE PRIMA DI LIBERARE I SUOI BYTE, e l'ordine conta: la
     * cache dentro exfont.so tiene puntatori DENTRO questo buffer (vedi
     * exfont_ttf.h, «non si copia»). Liberarlo prima lascerebbe la libreria a
     * leggere memoria restituita, e il guasto comparirebbe alla prossima
     * allocazione di qualcun altro. */
    if (g_font[h - 1]->ttf && T.chiudi) T.chiudi(g_font[h - 1]->ttf);

    /* ! I BYTE SE NE VANNO SOLO QUANDO NON LI USA PIU' NESSUNO. Erano di
     * questa voce e basta; adesso la stessa faccia a corpi diversi li
     * condivide, e liberarli qui toglierebbe il file da sotto agli altri
     * corpi — che continuerebbero a disegnare da memoria restituita. */
    file_font_lascia(g_font[h - 1]->file);
    memset(g_font[h - 1], 0, sizeof(FontAperto));
    g_font[h - 1]->file = -1;
}

/* Il TrueType di quel manico, o 0 se e' un bitmap. Un posto solo per la
 * domanda: i quattro rami qui sotto la fanno tutti. */
static ExTtf ttf_di(ExFont h)
{
    if (h == 0 || h > g_font_posti) return 0;
    if (!g_font[h - 1]->usato) return 0;
    return g_font[h - 1]->ttf;
}

/* =============================================================================
 * IL FONT DI RIPIEGO
 *
 * ! LIBERATION COPRE DUEMILATRECENTO CODICI, DEJAVU QUASI SEIMILA, e la
 * differenza si vede sulla colonna delle lingue di Wikipedia: col solo
 * Liberation l'arabo esce come una fila di collegamenti VUOTI — sottolineati e
 * senza lettere — e chi guarda pensa che il collegamento sia rotto, non che
 * manchi un carattere.
 *
 * ! MA NON SI SOSTITUISCE IL FONT: SI RIPIEGA CARATTERE PER CARATTERE. Sono
 * due cose diverse. Sostituirlo vorrebbe dire cambiare l'aspetto di OGNI
 * pagina — le forme, le larghezze, l'impaginazione — per via di una manciata
 * di caratteri che quasi nessuna pagina usa. Ripiegare lascia il testo com'e' e
 * riempie solo i buchi, che e' quel che fa ogni sistema con un fontconfig.
 *
 * ! E RESTA FUORI IL CINESE, IL GIAPPONESE, IL COREANO, il devanagari e il
 * thai: DejaVu non li ha, e chi li ha (Noto CJK) pesa venti megabyte su un CD
 * che ne pesa dieci. E' un limite DICHIARATO, non una dimenticanza.
 * ========================================================================== */
#define RIPIEGO_FILE  "/exwin/font/DejaVuSans.ttf"
/* one per size asked, as many as there are (exwin.so 0.020; they were 8) */
typedef struct { int corpo; ExFont f; } Ripiego;
static Ripiego *g_ripiego = 0;
static int g_ripiego_n = 0, g_ripiego_posti = 0;
static int g_ripiego_no = 0;    /* il file non c'e': non si richiede piu' */

/* Il ripiego a quel corpo, aperto la prima volta che serve davvero.
 *
 * ! NON SI APRE ALL'AVVIO, e non e' pigrizia: sono settecento kilobyte, e la
 * stragrande maggioranza delle pagine non ha un solo carattere che li chieda.
 * Chi non ne ha bisogno non li paga. */
static ExTtf ripiego_ttf(int corpo)
{
    int i;

    if (g_ripiego_no || corpo <= 0) return 0;

    for (i = 0; i < g_ripiego_n; i++)
        if (g_ripiego[i].corpo == corpo) return ttf_di(g_ripiego[i].f);

    if (g_ripiego_n >= g_ripiego_posti) {
        int      posti = g_ripiego_posti ? g_ripiego_posti * 2 : 8;
        Ripiego *v = (Ripiego *)realloc(g_ripiego, (size_t)posti * sizeof(Ripiego));

        if (!v) return 0;
        g_ripiego = v;
        g_ripiego_posti = posti;
    }

    {
        ExFont f = ex_font_open(RIPIEGO_FILE, corpo);

        /* ex_font_open rende 0 anche per «il file non c'e'»: si smette di
         * chiedere, o ogni parola tornerebbe a cercarlo sul disco. */
        if (!f) { if (g_ripiego_n == 0) g_ripiego_no = 1; return 0; }

        g_ripiego[g_ripiego_n].corpo = corpo;
        g_ripiego[g_ripiego_n].f     = f;
        g_ripiego_n++;
        return ttf_di(f);
    }
}

/* Quale font disegna DAVVERO questo carattere: il suo, o il ripiego.
 *
 * ! LA MISURA E IL DISEGNO CHIAMANO QUESTA STESSA FUNZIONE. Se si separassero
 * — uno che ripiega e l'altro no — le larghezze non tornerebbero e il testo si
 * sovrapporrebbe, con l'aria di un difetto d'impaginazione. E' lo stesso
 * motivo per cui il decodificatore UTF-8 sta in un posto solo. */
static ExTtf ttf_per_codice(ExFont h, ExTtf suo, unsigned int ch)
{
    ExTtf r;

    if (!suo || !T.ha_glifo) return suo;
    if (T.ha_glifo(suo, ch)) return suo;

    /* Lo spazio e i caratteri di servizio non si ripiegano: non hanno un
     * disegno da nessuna parte, e cercarlo aprirebbe il ripiego per niente. */
    if (ch < 0x80) return suo;

    r = ripiego_ttf(h && h <= g_font_posti ? g_font[h - 1]->corpo : 0);
    if (r && r != suo && T.ha_glifo(r, ch)) return r;
    return suo;
}

int ex_font_height(ExFont h)
{
    ExTtf t = ttf_di(h);

    if (t) return T.altezza(t);
    return (int)font_di(h)->altezza;
}

int ex_font_baseline(ExFont h)
{
    ExTtf t = ttf_di(h);

    if (t) return T.base(t);
    return (int)font_di(h)->base;
}

/* =============================================================================
 * UTF-8 — perche' senza, una pagina web moderna e' illeggibile
 *
 * ! IL PROBLEMA NON E' TEORICO, SI VEDE. Il browser su una pagina vera
 * mostrava «RISC-V â» dove c'era un trattino lungo: il testo era UTF-8, il
 * disegno prendeva un BYTE per volta, e i tre byte del trattino diventavano
 * tre glifi presi da dove capita. Tutto il web di oggi e' UTF-8.
 *
 * ! MA LE STRINGHE DI EX-OS NON LO SONO, e questa e' la parte delicata: la
 * tastiera emette CP437 — la `a` accentata e' il byte 0x85 — e un editor che
 * mostra un file scritto qui dentro non deve peggiorare. Percio' la regola e'
 * INDULGENTE, come quella di un browser vero:
 *
 *     sequenza UTF-8 valida  ->  si decodifica
 *     byte che non ne fa parte  ->  vale per se stesso (CP437/Latin-1)
 *
 * Un byte CP437 isolato non forma quasi mai una sequenza valida, quindi le due
 * cose convivono senza che nessuno debba dichiarare la codifica.
 *
 * ! E LA MISURA DEVE DECODIFICARE COME IL DISEGNO. Se ex_text_width conta
 * i byte e ex_draw_text_font conta i caratteri, l'impaginazione del browser e il
 * disegno non sono piu' d'accordo: il testo si sovrappone o lascia buchi, e il
 * difetto sembra dell'impaginazione. Le due funzioni usano lo stesso
 * decodificatore, ed e' il motivo per cui sta qui in mezzo.
 * ============================================================================= */
static unsigned int prossimo_codice(const char **p)
{
    const unsigned char *s = (const unsigned char *)*p;
    unsigned int         c = s[0], n = 0, i, v;

    if (c < 0x80) { *p = (const char *)(s + 1); return c; }

    if      ((c & 0xE0) == 0xC0) { n = 1; v = c & 0x1F; }
    else if ((c & 0xF0) == 0xE0) { n = 2; v = c & 0x0F; }
    else if ((c & 0xF8) == 0xF0) { n = 3; v = c & 0x07; }
    else                         { *p = (const char *)(s + 1); return c; }

    for (i = 1; i <= n; i++) {
        if ((s[i] & 0xC0) != 0x80) {        /* troncata o non e' UTF-8 */
            *p = (const char *)(s + 1);
            return c;                        /* il byte vale per se' */
        }
        v = (v << 6) | (unsigned int)(s[i] & 0x3F);
    }
    *p = (const char *)(s + n + 1);
    return v;
}

/* =============================================================================
 * THE EDITING CONTROLS SPEAK UTF-8 TOO (exwin.so 0.021, voce 42 point 2)
 *
 * The text box and the text area typed ASCII only: an accented letter from
 * the keyboard (a CP437 byte, see keymaps.h) went past them to the program,
 * and the editor could not write «perche'» with its accent. Now a key above
 * 0x7F is written as UTF-8, and the caret, Backspace and Delete move over a
 * whole character, not over a byte.
 *
 * ! WHERE A CHARACTER ENDS IS DECIDED BY THE SAME DECODER THAT DRAWS:
 * u8_dopo goes through prossimo_codice, so a lone CP437 byte of an old file
 * is one character to the caret as it is one glyph on the screen. Looking
 * only at the 10xxxxxx bits would glue the CP437 «a`» (0x85) to the letter
 * before it.
 * ============================================================================= */
static unsigned int u8_dopo(const char *t, unsigned int i)
{
    const char *p = t + i;

    if (!t[i]) return i;
    (void)prossimo_codice(&p);
    return (unsigned int)(p - t);
}

static unsigned int u8_prima(const char *t, unsigned int i)
{
    unsigned int k;

    if (i == 0) return 0;
    for (k = (i < 4) ? i : 4; k > 1; k--)
        if (((unsigned char)t[i - k] & 0xC0) != 0x80 && u8_dopo(t, i - k) == i)
            return i - k;
    return i - 1;
}

/* How many characters the first `i` bytes of `t` are: the column. */
static unsigned int u8_colonna(const char *t, unsigned int i)
{
    unsigned int j = 0, c = 0;

    while (j < i && t[j]) { j = u8_dopo(t, j); c++; }
    return c;
}

/* The byte where column `c` starts, or the end of `t`. */
static unsigned int u8_byte(const char *t, unsigned int c)
{
    unsigned int j = 0;

    while (c > 0 && t[j]) { j = u8_dopo(t, j); c--; }
    return j;
}

/* A code point as UTF-8 in `out` (4 bytes at most): its length. */
static unsigned int u8_scrivi(unsigned int u, char *out)
{
    if (u < 0x80)    { out[0] = (char)u; return 1; }
    if (u < 0x800)   { out[0] = (char)(0xC0 | (u >> 6));
                       out[1] = (char)(0x80 | (u & 0x3F)); return 2; }
    if (u < 0x10000) { out[0] = (char)(0xE0 | (u >> 12));
                       out[1] = (char)(0x80 | ((u >> 6) & 0x3F));
                       out[2] = (char)(0x80 | (u & 0x3F)); return 3; }
    out[0] = (char)(0xF0 | (u >> 18));
    out[1] = (char)(0x80 | ((u >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((u >> 6) & 0x3F));
    out[3] = (char)(0x80 | (u & 0x3F));
    return 4;
}

/* The character a key types, as UTF-8 in `out`: 0 = it types nothing a text
 * control takes. The Unicode of ex_key_info when the key came that way,
 * otherwise the CP437 byte of the keymap translated (the same table as
 * kbd.drv's). */
static unsigned int tasto_utf8(unsigned int c, char *out)
{
    static const unsigned short da437[128] = {
        0x00C7,0x00FC,0x00E9,0x00E2,0x00E4,0x00E0,0x00E5,0x00E7,
        0x00EA,0x00EB,0x00E8,0x00EF,0x00EE,0x00EC,0x00C4,0x00C5,
        0x00C9,0x00E6,0x00C6,0x00F4,0x00F6,0x00F2,0x00FB,0x00F9,
        0x00FF,0x00D6,0x00DC,0x00A2,0x00A3,0x00A5,0x20A7,0x0192,
        0x00E1,0x00ED,0x00F3,0x00FA,0x00F1,0x00D1,0x00AA,0x00BA,
        0x00BF,0x2310,0x00AC,0x00BD,0x00BC,0x00A1,0x00AB,0x00BB,
        0x2591,0x2592,0x2593,0x2502,0x2524,0x2561,0x2562,0x2556,
        0x2555,0x2563,0x2551,0x2557,0x255D,0x255C,0x255B,0x2510,
        0x2514,0x2534,0x252C,0x251C,0x2500,0x253C,0x255E,0x255F,
        0x255A,0x2554,0x2569,0x2566,0x2560,0x2550,0x256C,0x2567,
        0x2568,0x2564,0x2565,0x2559,0x2558,0x2552,0x2553,0x256B,
        0x256A,0x2518,0x250C,0x2588,0x2584,0x258C,0x2590,0x2580,
        0x03B1,0x00DF,0x0393,0x03C0,0x03A3,0x03C3,0x00B5,0x03C4,
        0x03A6,0x0398,0x03A9,0x03B4,0x221E,0x03C6,0x03B5,0x2229,
        0x2261,0x00B1,0x2265,0x2264,0x2320,0x2321,0x00F7,0x2248,
        0x00B0,0x2219,0x00B7,0x221A,0x207F,0x00B2,0x25A0,0x00A0
    };
    ExKeyInfo ki;

    /* the euro and whatever else CP437 has not: only the Unicode says which */
    if ((c & KBD_KEY_MASK) == KBD_K_UNICODE)
        return (ex_key_info(&ki) && ki.unicode >= 0x20) ? u8_scrivi(ki.unicode, out) : 0;
    if (c < 0x20 || c == 0x7F || c >= 0x100) return 0;
    if (ex_key_info(&ki) && ki.unicode >= 0x20) return u8_scrivi(ki.unicode, out);
    return u8_scrivi(c < 0x80 ? c : da437[c - 0x80], out);
}

/* =============================================================================
 * ! THE TAB, AS WIDE AS THE NEXT STOP (exwin.so 0.022, ex_textarea_set_tab).
 * The columns below are SCREEN columns: a tab reaches the next multiple of
 * A->tab. With tab 0 or 1 it is one column, as every area had before, and
 * these two are u8_colonna and u8_byte again - cursor, click and drawing all
 * go through them, so they cannot say three different things.
 * ============================================================================= */
static unsigned int area_vcol(const Area *A, const char *t, unsigned int i)
{
    unsigned int j = 0, c = 0;

    if (A->tab <= 1) return u8_colonna(t, i);
    while (j < i && t[j]) {
        c = t[j] == '\t' ? (c / A->tab + 1) * A->tab : c + 1;
        j = u8_dopo(t, j);
    }
    return c;
}

/* The byte of the character covering screen column `c` (a tab covers all of
 * its columns), or the end of `t`. */
static unsigned int area_vbyte(const Area *A, const char *t, unsigned int c)
{
    unsigned int j = 0, v = 0;

    if (A->tab <= 1) return u8_byte(t, c);
    while (t[j]) {
        unsigned int dopo = t[j] == '\t' ? (v / A->tab + 1) * A->tab : v + 1;

        if (c < dopo) return j;
        v = dopo;
        j = u8_dopo(t, j);
    }
    return j;
}

/* The column of byte `x` in line `y` of a text area (see area_segui). */
static unsigned int area_colonna(Area *A, unsigned int y, unsigned int x)
{
    return area_vcol(A, area_riga(A, y), x);
}

/* Da codice Unicode al byte che il font 8x16 disegna (CP437).
 *
 * ! IL FONT DI SISTEMA HA 256 GLIFI E NON DI PIU', quindi qui si SCEGLIE cosa
 * perdere. Le lettere accentate ci sono davvero; i segni tipografici del web —
 * trattini lunghi, virgolette curve, puntini di sospensione — non ci sono, e
 * si sostituiscono con il loro parente ASCII. Meglio un trattino corto al posto
 * di uno lungo che tre glifi a caso: e' la stessa scelta che il progetto ha
 * gia' fatto rendendo ASCII le proprie stringhe. */
static unsigned char codice_a_cp437(unsigned int u)
{
    static const struct { unsigned short u; unsigned char b; } T437[] = {
        {0x00E0,0x85},{0x00E8,0x8A},{0x00E9,0x82},{0x00EC,0x8D},{0x00F2,0x95},
        {0x00F9,0x97},{0x00E1,0xA0},{0x00ED,0xA1},{0x00F3,0xA2},{0x00FA,0xA3},
        {0x00E2,0x83},{0x00EA,0x88},{0x00EE,0x8C},{0x00F4,0x93},{0x00FB,0x96},
        {0x00E4,0x84},{0x00EB,0x89},{0x00EF,0x8B},{0x00F6,0x94},{0x00FC,0x81},
        {0x00E7,0x87},{0x00F1,0xA4},{0x00C7,0x80},{0x00D1,0xA5},{0x00C4,0x8E},
        {0x00D6,0x99},{0x00DC,0x9A},{0x00C9,0x90},{0x00DF,0xE1},{0x00B0,0xF8},
        {0x00A3,0x9C},{0x00A5,0x9D},{0x00A7,0x15},{0x00BF,0xA8},{0x00A1,0xAD},
        {0x00AB,0xAE},{0x00BB,0xAF},{0x00BD,0xAB},{0x00BC,0xAC},{0x00B5,0xE6},
        /* i segni del web che il font non ha: il parente ASCII piu' vicino */
        {0x2013,'-'}, {0x2014,'-'}, {0x2018,'\''},{0x2019,'\''},{0x201C,'"'},
        {0x201D,'"'}, {0x2026,'.'}, {0x2022,'*'}, {0x2192,'>'}, {0x00A0,' '},
        {0x00AD,'-'}, {0x2212,'-'}, {0x00D7,'x'}, {0x00F7,'/'}
    };
    unsigned int i;

    if (u < 0x80) return (unsigned char)u;
    for (i = 0; i < sizeof(T437) / sizeof(T437[0]); i++)
        if (T437[i].u == u) return T437[i].b;

    /* ! UN CODICE CHE NON SI SA DISEGNARE DIVENTA '?', NON SPARISCE. Un buco
     * silenzioso fa sembrare la pagina scritta male; un punto interrogativo
     * dice che li' c'era qualcosa che non sappiamo mostrare. */
    return (u < 0x100) ? (unsigned char)u : (unsigned char)'?';
}

/* ! THE EURO IN THE SYSTEM FONT (exwin.so 0.021). font8x16 is CP437 and has
 * no euro, and the keyboard types one since the keymaps are Unicode: here is
 * its glyph, drawn like the capitals of the font (rows 2..11). Another
 * bitmap font without it shows '?', as for every code it has not. */
static const unsigned char g_euro8x16[16] = {
    0x00, 0x00, 0x1C, 0x36, 0x60, 0xFC, 0x60, 0xF8,
    0x60, 0x60, 0x36, 0x1C, 0x00, 0x00, 0x00, 0x00
};

/* The glyph of code point `u` in a bitmap font, and in `ch` the byte whose
 * width it takes. */
static const unsigned char *glifo_codice(const ExFontDati *fo, unsigned int u,
                                         unsigned char *ch)
{
    *ch = codice_a_cp437(u);
    if (u == 0x20AC && fo == &g_sistema) return g_euro8x16;
    return exfont_glifo(fo, *ch);
}

int ex_text_width(ExFont h, const char *s)
{
    ExTtf t = ttf_di(h);
    int   w = 0;

    if (!s) return 0;

    if (!t) {
        const ExFontDati *fo = font_di(h);

        while (*s) w += (int)exfont_larghezza_car(fo, codice_a_cp437(prossimo_codice(&s)));
        return w;
    }

    while (*s) {
        unsigned int ch = prossimo_codice(&s);

        w += T.larghezza_car(ttf_per_codice(h, t, ch), ch);
    }
    return w;
}

/* Quanto e' larga una stringa nel font di sistema. Dentro il toolkit si scrive
 * spesso, e `ex_text_width(0, s)` ripetuto trenta volte direbbe meno di
 * questa. */
static int larg(const char *s)
{
    int w = 0;

    /* ! BY CHARACTER, NOT BY BYTE (exwin.so 0.021), like the drawing: with
     * UTF-8 in the text boxes an accented letter is two bytes and one glyph,
     * and the caret went one column right for each. */
    if (!s) return 0;
    while (*s) w += (int)exfont_larghezza_car(&g_sistema, codice_a_cp437(prossimo_codice(&s)));
    return w;
}

/* the text box's own helpers, further down with its keys */
static int casella_sel(const Oggetto *o, unsigned int *a, unsigned int *b);
static int larg_n(const char *s, unsigned int k);

/* =============================================================================
 * THE TEXT OF A LABEL INSIDE ITS RECTANGLE (exwin.so 0.039, voce 119; the
 * user: "le textbox scorrono all'interno ma le label si perdono"; choice of
 * 3/12/2026, D10 proposal 1)
 *
 * It used to be drawn whole: what did not fit wrote over the controls beside
 * or ran out of the window. Now:
 *   - a label one line tall: cut at its width, "..." at the end (as Windows'
 *     SS_ENDELLIPSIS, GTK's ellipsize);
 *   - two lines or more: wrapped on the words, as Windows' static text; the
 *     last line that fits ends with "..." if the text goes on;
 *   - EX_NOWRAP: cut also on a tall label (each '\n' still starts a line).
 * Where the text fits nothing changes. A word longer than the line is broken
 * between letters, never inside a UTF-8 letter.
 * ============================================================================= */
static void etichetta_riga(Oggetto *o, int x, int y, const char *t, unsigned int k,
                           int w, int puntini)
{
    static char        *b = 0;
    static unsigned int posti = 0;
    int                 tre = larg_n("...", 3);

    if (!buf_cresci(&b, &posti, k + 4)) return;
    if (puntini || larg_n(t, k) > w) {
        /* as many whole letters as leave room for the dots */
        unsigned int n = 0;

        while (n < k) {
            unsigned int d = u8_dopo(t, n);

            if (d > k || larg_n(t, d) + tre > w) break;
            n = d;
        }
        memcpy(b, t, n);
        memcpy(b + n, "...", 4);
    } else {
        memcpy(b, t, k);
        b[k] = '\0';
    }
    ex_draw_text(o->padre, x, y, b, TC.testo);
}

/* (voce 175) One line inside w pixels, "..." when it does not fit: the
 * combo's choice and its drop-down rows wrote past the button and out of
 * the window. Whole UTF-8 letters only, as etichetta_riga. */
static void testo_puntini(ExWindow f, int x, int y, const char *t, int w, unsigned int colore)
{
    static char        *b = 0;
    static unsigned int posti = 0;
    unsigned int        k, n = 0;
    int                 tre;

    if (!t || !*t || w <= 0) return;
    if (larg(t) <= w) { ex_draw_text(f, x, y, t, colore); return; }
    k = (unsigned int)strlen(t);
    tre = larg_n("...", 3);
    if (!buf_cresci(&b, &posti, k + 4)) return;
    while (n < k) {
        unsigned int d = u8_dopo(t, n);

        if (d > k || larg_n(t, d) + tre > w) break;
        n = d;
    }
    memcpy(b, t, n);
    memcpy(b + n, "...", 4);
    ex_draw_text(f, x, y, b, colore);
}

static void etichetta_testo(Oggetto *o, int x, int y, int w)
{
    const char  *t = o->titolo;
    int          lh = ex_font_height(0), righe, r;

    if (!t || !*t || w <= 0) return;
    if (lh <= 0) lh = 16;
    righe = (int)o->h / lh;
    if (righe < 1) righe = 1;
    for (r = 0; r < righe && *t; r++) {
        unsigned int fine = 0, taglio = 0, k;
        int          ultima = (r == righe - 1);

        while (t[fine] && t[fine] != '\n') fine++;
        if (righe == 1 || (o->stile & EX_NOWRAP) || larg_n(t, fine) <= w) {
            k = fine;                       /* the whole line (or cut) */
        } else {
            /* the longest run that fits, ended at a space if there is one */
            unsigned int i = 0;

            while (i < fine) {
                unsigned int d = u8_dopo(t, i);

                if (larg_n(t, d) > w) break;
                if (t[i] == ' ') taglio = i;
                i = d;
            }
            k = taglio > 0 ? taglio : (i > 0 ? i : u8_dopo(t, 0));
        }
        etichetta_riga(o, x, y + r * lh, t, k, w,
                       ultima && (t[k] != '\0' && !(t[k] == '\n' && t[k + 1] == '\0')));
        t += k;
        if (*t == ' ' && k < fine) t++;     /* the space the line broke at */
        else if (*t == '\n') t++;
    }
}

/* =============================================================================
 * ex_draw_text_buffer — il testo nei PIXEL di chi chiama, non nella finestra
 * (28 settembre 2026, @PAINT: lo strumento Testo di Pennello)
 *
 * Gli stessi glifi e la stessa fusione dei bordi di ex_draw_text_font, ma dentro
 * un bitmap ARGB (w x h, una riga dopo l'altra). Un pixel toccato diventa
 * opaco: l'inchiostro copre, anche su un PNG trasparente. La y e' la cima
 * della riga, come per ex_draw_text_font.
 * ============================================================================= */
static void px_fuso(unsigned int *px, int w, int h, int x, int y,
                    unsigned int c, unsigned int a)
{
    unsigned int d;

    if (x < 0 || y < 0 || x >= w || y >= h || a == 0) return;
    if (a >= 255) { px[y * w + x] = 0xFF000000u | (c & 0xFFFFFFu); return; }
    d = px[y * w + x];
    px[y * w + x] = 0xFF000000u |
        (fondi_canale((c >> 16) & 0xFFu, (d >> 16) & 0xFFu, a) << 16) |
        (fondi_canale((c >>  8) & 0xFFu, (d >>  8) & 0xFFu, a) <<  8) |
         fondi_canale( c        & 0xFFu,  d        & 0xFFu, a);
}

void ex_draw_text_buffer(unsigned int *px, int w, int h, ExFont f, int x, int y,
                  const char *s, unsigned int c)
{
    const ExFontDati *fo;
    ExTtf             t = ttf_di(f);

    if (!px || !s || w <= 0 || h <= 0) return;
    if (t) {
        int base = T.base(t);

        while (*s) {
            unsigned int         ch = prossimo_codice(&s);
            ExTtf                q  = ttf_per_codice(f, t, ch);
            int                  gw, gh, sx, sy, qx, qy, b2;
            const unsigned char *cop = T.glifo(q, ch, &gw, &gh, &sx, &sy);

            b2 = (q == t) ? base : T.base(q);
            if (cop && gw > 0 && gh > 0)
                for (qy = 0; qy < gh; qy++)
                    for (qx = 0; qx < gw; qx++)
                        px_fuso(px, w, h, x + sx + qx, y + b2 - sy + qy, c, cop[qy * gw + qx]);
            x += T.larghezza_car(q, ch);
        }
        return;
    }
    fo = font_di(f);
    while (*s) {
        unsigned char        ch;
        const unsigned char *g  = glifo_codice(fo, prossimo_codice(&s), &ch);
        unsigned int         cw = exfont_larghezza_car(fo, ch), rr, b;

        if (g)
            for (rr = 0; rr < fo->altezza; rr++)
                for (b = 0; b < cw; b++)
                    if (g[rr * fo->passo + (b >> 3)] & (0x80u >> (b & 7)))
                        px_fuso(px, w, h, x + (int)b, y + (int)rr, c, 255);
        x += (int)cw;
    }
}

void ex_draw_text_font(ExWindow f, ExFont h, int x, int y,
                   const char *s, unsigned int c)
{
    const ExFontDati *fo;
    Oggetto          *r  = radice(f);
    ExTtf             t  = ttf_di(h);

    if (!s) return;

    /* ! LA y RESTA LA CIMA DELLA RIGA, ANCHE COL TRUETYPE, e non diventa la
     * linea di base. Chi ha scritto ex_draw_text(f, x, y, ...) per un'etichetta
     * ha in mente il bordo alto del testo: cambiare significato al parametro
     * a seconda del font vorrebbe dire che lo stesso codice mette la scritta
     * in due posti diversi. La linea di base si ricava, e la ricava questa. */
    if (t) {
        int base = T.base(t);

        while (*s) {
            unsigned int         ch = prossimo_codice(&s);
            ExTtf                q  = ttf_per_codice(h, t, ch);
            int                  gw, gh, sx, sy, px, py;
            const unsigned char *cop;
            int                  b2;

            cop = T.glifo(q, ch, &gw, &gh, &sx, &sy);

            /* ! LA BASE E' QUELLA DEL FONT CHE DISEGNA, non del suo. Due facce
             * diverse hanno due linee di base diverse, e allinearle alla cima
             * farebbe ballare le lettere ripiegate mezza riga piu' su. */
            b2 = (q == t) ? base : T.base(q);

            if (cop && gw > 0 && gh > 0) {
                for (py = 0; py < gh; py++)
                    for (px = 0; px < gw; px++)
                        punto_fuso(r, x + sx + px, y + b2 - sy + py, c,
                                   cop[py * gw + px]);
            }
            x += T.larghezza_car(q, ch);
        }
        return;
    }

    fo = font_di(h);

    while (*s) {
        unsigned char        ch;
        const unsigned char *g  = glifo_codice(fo, prossimo_codice(&s), &ch);
        unsigned int         w  = exfont_larghezza_car(fo, ch);
        unsigned int         rr, b;

        /* ! UN CODICE CHE IL FONT NON HA AVANZA E BASTA. Saltarlo senza
         * avanzare stringerebbe la riga proprio dove manca qualcosa, e chi
         * guarda vedrebbe un testo storto invece di un buco. */
        if (g) {
            for (rr = 0; rr < fo->altezza; rr++)
                for (b = 0; b < w; b++)
                    if (g[rr * fo->passo + (b >> 3)] & (0x80u >> (b & 7)))
                        punto(r, x + (int)b, y + (int)rr, c);
        }
        x += (int)w;
    }
}

void ex_draw_text(ExWindow f, int x, int y, const char *s, unsigned int c)
{
    ex_draw_text_font(f, 0, x, y, s, c);
}

/* Le due tendine — quella del menu e quella di un combo — si disegnano dopo
 * tutto il resto: definite piu' avanti, chiamate qui. */
static void menu_sopra(ExWindow f);
static void combo_sopra(ExWindow f);
static void avviso_sopra(ExWindow f);

/* =============================================================================
 * ! LA TENDINA SI DISEGNA QUI, PER ULTIMA DI TUTTO, e non insieme ai controlli.
 *
 * Il difetto: aperto un menu, bastava muovere il mouse sopra la finestra e la
 * tendina spariva sotto quel che c'era prima. La ragione e' l'ordine, non il
 * server. `ex_default_proc` disegna i controlli e poi la tendina; ma
 * un'applicazione che disegna anche DEL PROPRIO — il navigatore con la pagina,
 * exide con la maschera, chiunque abbia una tela — lo fa DOPO aver chiamato la
 * base, e ci passa sopra. Con il mouse fermo non si notava: e' il movimento che
 * fa arrivare EXM_MOUSE_MOVE e quindi un ridisegno.
 *
 * ! E IL POSTO GIUSTO E' ex_update(), non «alla fine del disegno»: questa
 * funzione e' la riga con cui CHIUNQUE dice «ho finito di disegnare, mostralo».
 * Qualunque cosa abbia disegnato prima, e chiunque l'abbia disegnata, la
 * tendina viene dopo. Non c'e' un altro punto del toolkit che abbia questa
 * proprieta'.
 *
 * ! DISEGNARLA DUE VOLTE NON FA DANNO, e capita: chi chiama ex_update piu'
 * volte ridisegna gli stessi pixel sopra se stessi.
 * ============================================================================= */
/* =============================================================================
 * presenta — copy a FINISHED rectangle to the pixels the server reads
 * (29 September 2026, @GRAFICA-FLUIDA)
 *
 * ! THE SERVER READS THE SHARED ZONE WHENEVER IT LIKES: when the pointer
 * moves over the window, when another window changes, when this one is
 * uncovered. Until today the toolkit drew straight into that zone, background
 * first and controls after, so a composition that fell in the middle showed
 * the window half drawn — the empty background, the old text half gone. It
 * is the flicker the user saw "depending on the load", worst in the biggest
 * programs (EXBrowser), because those stay half drawn the longest.
 *
 * ! IT IS WHAT WINDOWS AND WAYLAND DO, and both wrote it down. Windows GDI
 * called it double buffering (WS_EX_COMPOSITED, BeginBufferedPaint): draw
 * off screen, copy the result in one go. Wayland made it the rule: a client
 * draws in its own buffer and "commits" it, and the compositor never shows a
 * buffer that was not committed ("every frame is perfect").
 *
 * The copy is RAM to RAM, about 357 MB/s measured on the Acer (see
 * @GRAFICA-SCATTI): 640x400 is under 3 ms, and only the declared rectangle
 * is copied. What remains possible is a composition during THIS copy, which
 * can show old rows above new ones for one frame: two complete images, not
 * a half-drawn one — and the next composition fixes it.
 * ============================================================================= */
static void presenta(const Oggetto *r, int x, int y, int w, int h)
{
    int j;

    if (!r || !r->pix || !r->zona || r->pix == r->zona) return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > r->w) w = r->w - x;
    if (y + h > r->h) h = r->h - y;
    if (w <= 0 || h <= 0) return;

    for (j = 0; j < h; j++) {
        unsigned int o = (unsigned int)(y + j) * r->passo_px + (unsigned int)x;
        memcpy(r->zona + o, r->pix + o, (unsigned int)w * sizeof(unsigned int));
    }
}

/* The private buffer for a zone of `passo` x `alt` pixels, or the zone itself
 * if there is no memory for it: then the window draws in place, as it did
 * before double buffering, instead of not drawing at all. */
static unsigned int *retro_nuovo(unsigned int *zona, unsigned int passo,
                                 unsigned int alt)
{
    unsigned int *b = (unsigned int *)malloc((size_t)passo * alt * sizeof(unsigned int));

    if (!b) return zona;
    memcpy(b, zona, (size_t)passo * alt * sizeof(unsigned int));
    return b;
}

/* One zone, cut to the clip rectangle (cx, cy, cw, ch); nothing if empty or
 * the message is full. */
static void zona_metti(WinPuntZona *z, unsigned int *n, int x, int y, int w, int h,
                       unsigned int forma, int cx, int cy, int cw, int ch)
{
    if (*n >= WIN_PUNT_ZONE_MAX) return;
    if (x < cx) { w -= cx - x; x = cx; }
    if (y < cy) { h -= cy - y; y = cy; }
    if (x + w > cx + cw) w = cx + cw - x;
    if (y + h > cy + ch) h = cy + ch - y;
    if (w <= 0 || h <= 0) return;
    z[*n].x = x;
    z[*n].y = y;
    z[*n].w = (unsigned int)w;
    z[*n].h = (unsigned int)h;
    z[*n].forma = forma;
    (*n)++;
}

static void griglia_zone(Oggetto *o, WinPuntZona *z, unsigned int *n);

/* The controls of window r that sit in MDI child `fig` (0 = in none): text
 * boxes get the beam, grids the left-right arrow on their header edges. */
static void zone_controlli(Oggetto *r, ExWindow fig, WinPuntZona *z, unsigned int *n)
{
    int i;

    for (i = 0; i < (int)g_ogg_posti && *n < WIN_PUNT_ZONE_MAX; i++) {
        Oggetto *o = &(*OGG(i));
        int ox, oy;

        if (!o->usato || o->padre == 0 || !(o->stile & EX_VISIBLE)) continue;
        if (o->stile & EX_DISABLED) continue;
        if (o->classe != CL_TESTO && o->classe != CL_AREA && o->classe != CL_TERMINALE &&
            o->classe != CL_GRIGLIA) continue;
        if (radice((ExWindow)(i + 1)) != r) continue;
        if (mdi_di((ExWindow)(i + 1)) != fig) continue;
        if (o->classe == CL_GRIGLIA) { griglia_zone(o, z, n); continue; }
        origine(o, &ox, &oy);
        /* (14/12/2026, the user: the I stayed over the scroll bars) a text
         * area's bars keep the arrow: the I only over the text */
        if (o->classe == CL_AREA) {
            int b = 14 + 1;             /* AREA_BARRA, defined later, and the edge */

            zona_metti(z, n, ox + o->x, oy + o->y, o->w - b, o->h - b, WIN_PUNT_TESTO,
                       ox + o->x, oy + o->y, o->w, o->h);
            continue;
        }
        zona_metti(z, n, ox + o->x, oy + o->y, o->w, o->h, WIN_PUNT_TESTO,
                   ox + o->x, oy + o->y, o->w, o->h);
    }
}

/* The zones of an MDI child: its band (four sides, then the four corners,
 * which win), an arrow over the rest of it so that what lies below does not
 * show through, then its own controls. */
static void zone_mdi(Oggetto *r, Oggetto *c, ExWindow fig, WinPuntZona *z, unsigned int *n)
{
    Oggetto *o = ogg(fig);
    int ox, oy, x0, y0, x1, y1, cx, cy, F = MDI_FASCIA, A = MDI_ANGOLO;

    origine(c, &cx, &cy);
    cx += c->x;
    cy += c->y;
    origine(o, &ox, &oy);
    x0 = ox + o->x; y0 = oy + o->y; x1 = x0 + o->w; y1 = y0 + o->h;
    if (o->stile & EX_RESIZABLE) {
        zona_metti(z, n, x0 - F, y0 - F, F + MDI_BORDO, y1 - y0 + 2 * F, WIN_PUNT_OE, cx, cy, c->w, c->h);
        zona_metti(z, n, x1 - MDI_BORDO, y0 - F, F + MDI_BORDO, y1 - y0 + 2 * F, WIN_PUNT_OE, cx, cy, c->w, c->h);
        zona_metti(z, n, x0 - F, y0 - F, x1 - x0 + 2 * F, F + MDI_BORDO, WIN_PUNT_NS, cx, cy, c->w, c->h);
        zona_metti(z, n, x0 - F, y1 - MDI_BORDO, x1 - x0 + 2 * F, F + MDI_BORDO, WIN_PUNT_NS, cx, cy, c->w, c->h);
        zona_metti(z, n, x0 - F, y0 - F, F + A, F + MDI_BORDO, WIN_PUNT_NOSE, cx, cy, c->w, c->h);
        zona_metti(z, n, x0 - F, y0 - F, F + MDI_BORDO, F + A, WIN_PUNT_NOSE, cx, cy, c->w, c->h);
        zona_metti(z, n, x1 - A, y1 - MDI_BORDO, A + F, F + MDI_BORDO, WIN_PUNT_NOSE, cx, cy, c->w, c->h);
        zona_metti(z, n, x1 - MDI_BORDO, y1 - A, F + MDI_BORDO, A + F, WIN_PUNT_NOSE, cx, cy, c->w, c->h);
        zona_metti(z, n, x1 - A, y0 - F, A + F, F + MDI_BORDO, WIN_PUNT_NESO, cx, cy, c->w, c->h);
        zona_metti(z, n, x1 - MDI_BORDO, y0 - F, F + MDI_BORDO, F + A, WIN_PUNT_NESO, cx, cy, c->w, c->h);
        zona_metti(z, n, x0 - F, y1 - MDI_BORDO, F + A, F + MDI_BORDO, WIN_PUNT_NESO, cx, cy, c->w, c->h);
        zona_metti(z, n, x0 - F, y1 - A, F + MDI_BORDO, A + F, WIN_PUNT_NESO, cx, cy, c->w, c->h);
        zona_metti(z, n, x0 + MDI_BORDO, y0 + MDI_BORDO, x1 - x0 - 2 * MDI_BORDO,
                   y1 - y0 - 2 * MDI_BORDO, WIN_PUNT_FRECCIA, cx, cy, c->w, c->h);
    } else
        zona_metti(z, n, x0, y0, x1 - x0, y1 - y0, WIN_PUNT_FRECCIA, cx, cy, c->w, c->h);
    zone_controlli(r, fig, z, n);
}

static int combo_tendina_dove(Oggetto *o, int *tx, int *ty, int *tw, int *th,
                              unsigned int *righe);
static int menu_tendina_dove(Menu *M, int *tx, int *ty, int *tw, int *th);
static Menu *menu_della_finestra(ExWindow f);

/* (14/12/2026, the user: "il mouse ... diventa modalita' testo anche quando
 * si trova sulla barra di scorrimento") An open drop-down covers what is
 * under it, a text box too, and the server showed the box's I over the
 * drop-down's scroll bar: an arrow zone over an open combo's list and an
 * open menu, last, so it wins. */
static void zone_tendine(Oggetto *r, WinPuntZona *z, unsigned int *n)
{
    Oggetto     *c = ogg(g_combo_aperto);
    Menu        *M = menu_della_finestra((ExWindow)(r->maniglia));
    int          tx, ty, tw, th;
    unsigned int righe;

    if (c && c->classe == CL_COMBO && radice(c->padre) == r &&
        combo_tendina_dove(c, &tx, &ty, &tw, &th, &righe))
        zona_metti(z, n, tx, ty, tw, th, WIN_PUNT_FRECCIA, 0, 0, (int)r->w, (int)r->h);
    if (M && menu_tendina_dove(M, &tx, &ty, &tw, &th))
        zona_metti(z, n, tx, ty, tw, th, WIN_PUNT_FRECCIA, 0, 0, (int)r->w, (int)r->h);
}

/* =============================================================================
 * punt_zone - the controls of a window, told to the server with their pointer
 * shape (exwin.so 0.032, voce 139; 0.036 grids and MDI children, voce 142).
 * The server shows the shape over them by itself: no message at every mouse
 * move, as the user's README of the crystal pointers asks. The last zone that
 * contains the pointer wins, so MDI children go from the bottom one up. Sent
 * from ex_update, and only when the list changed (a fingerprint of it).
 * ============================================================================= */
static void punt_zone(Oggetto *r)
{
    unsigned char buf[IPC_MSG_MAX_DATA];
    WinPuntZone *t = (WinPuntZone *)buf;
    WinPuntZona *z = (WinPuntZona *)(buf + sizeof(WinPuntZone));
    unsigned int n = 0, imp = 2166136261u, k;
    int i;

    zone_controlli(r, 0, z, &n);
    for (i = 0; i < (int)g_ogg_posti && n < WIN_PUNT_ZONE_MAX; i++) {
        Oggetto *c = &(*OGG(i));
        unsigned int ultimo = 0;
        int primo = 1;

        if (!c->usato || c->classe != CL_MDI || !(c->stile & EX_VISIBLE)) continue;
        if (radice((ExWindow)(i + 1)) != r) continue;
        /* the children by rising z: each time the lowest above the last */
        for (;;) {
            int j, scelto = -1;

            for (j = 0; j < (int)g_ogg_posti; j++) {
                Oggetto *o = &(*OGG(j));

                if (!o->usato || o->classe != CL_MDIFIGLIO || o->padre != (ExWindow)(i + 1)) continue;
                if (!(o->stile & EX_VISIBLE)) continue;
                if (!primo && o->z <= ultimo) continue;
                if (scelto < 0 || o->z < (*OGG(scelto)).z) scelto = j;
            }
            if (scelto < 0) break;
            ultimo = (*OGG(scelto)).z;
            primo = 0;
            zone_mdi(r, c, (ExWindow)(scelto + 1), z, &n);
        }
    }
    zone_tendine(r, z, &n);
    for (k = 0; k < n * sizeof(WinPuntZona); k++)
        imp = (imp ^ ((unsigned char *)z)[k]) * 16777619u;
    imp = (imp ^ n) | 1u;               /* never 0: 0 is "nothing sent yet" */
    if (imp == r->punt_impronta) return;
    if (r->punt_impronta == 0 && n == 0) { r->punt_impronta = imp; return; }
    t->id = r->win_id;
    t->n  = n;
    if (ipc_send((unsigned int)g_server, WIN_MSG_PUNTATORE_ZONE, buf,
                 sizeof(WinPuntZone) + n * sizeof(WinPuntZona)) >= 0)
        r->punt_impronta = imp;
}

/* WIN_MSG_PUNTATORE: the shape over the whole window (see exwin.h); id 0 of
 * ex_pointer_busy is the whole screen */
void ex_window_pointer(ExWindow f, int forma)
{
    Oggetto   *r = radice(f);
    WinRegione w;

    if (!r || !r->win_id || !server_trova()) return;
    memset(&w, 0, sizeof(w));
    w.id = r->win_id;
    w.x  = (unsigned int)forma;
    (void)ipc_send((unsigned int)g_server, WIN_MSG_PUNTATORE, &w, sizeof(w));
}

/* (0.045, voce 166) the taskbar entry blinks until the window gets the
 * keyboard: wserver 0.031 */
void ex_window_attention(ExWindow f, int on)
{
    Oggetto   *r = radice(f);
    WinRegione w;

    if (!r || !r->win_id || !server_trova()) return;
    memset(&w, 0, sizeof(w));
    w.id = r->win_id;
    w.x  = on ? 1u : 0u;
    (void)ipc_send((unsigned int)g_server, WIN_MSG_ATTENZIONE, &w, sizeof(w));
}

/* (0.039, voce 139 D14) the pointer's size for the whole screen: 32 or 48
 * pixels, 0 = by the screen (48 above 1600 of width). pm sends the user's
 * choice; wserver 0.024 or later. */
void ex_pointer_size(int lato)
{
    WinRegione w;

    if (!server_trova()) return;
    memset(&w, 0, sizeof(w));
    w.x = (unsigned int)(lato == 32 || lato == 48 ? lato : 0);
    (void)ipc_send((unsigned int)g_server, WIN_MSG_PUNTATORE_MISURA, &w, sizeof(w));
}

void ex_pointer_busy(int forma)
{
    WinRegione w;

    if (!server_trova()) return;
    memset(&w, 0, sizeof(w));
    w.x = (unsigned int)forma;
    (void)ipc_send((unsigned int)g_server, WIN_MSG_PUNTATORE, &w, sizeof(w));
}

/* The controls of a window into its buffer, without ex_update (0.042, the
 * login screen of the .253 flashed white): for a window that paints its own
 * background instead of ex_default_proc's - which sends the light theme
 * background to the screen before the application covers it. */
static void disegna_figli(ExWindow padre);
void ex_draw_children(ExWindow f)
{
    ExWindow r = radice_h(f);

    if (!ogg(r)) return;
    disegna_figli(r);
    menu_sopra(r);
    combo_sopra(r);
}

void ex_update(ExWindow f)
{
    Oggetto   *r = radice(f);
    WinRegione w;

    if (!r || g_server < 0) return;
    if (r->win_id) punt_zone(r);

    {
        ExWindow rh = radice_h(f);

        menu_sopra(rh);
        /* E la tendina di un combo dopo il menu: se per disgrazia si
         * sovrapponessero, quella aperta per ultima e' la tendina. */
        combo_sopra(rh);
        /* E il riquadro accanto al puntatore sopra a tutto: e' il piu' piccolo
         * e il piu' effimero. */
        avviso_sopra(rh);
    }

    presenta(r, 0, 0, r->w, r->h);

    w.id = r->win_id;
    w.x = 0; w.y = 0;
    w.larghezza = (unsigned int)r->w;
    w.altezza   = (unsigned int)r->h;
    (void)ipc_send((unsigned int)g_server, WIN_MSG_AGGIORNA, &w, sizeof(w));
}

/* (debug/bug_EXIDE001) ex_update for one rectangle: only it is copied to the
 * zone and declared to the server. For a program that draws a part of its
 * window by itself many times a second - exide dragging a control on its
 * canvas - instead of the whole window each time. */
void ex_update_rect(ExWindow f, int x, int y, int w, int h)
{
    Oggetto   *r = radice(f);
    WinRegione u;

    if (!r || g_server < 0) return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > r->w) w = r->w - x;
    if (y + h > r->h) h = r->h - y;
    if (w <= 0 || h <= 0) return;

    {
        ExWindow rh = radice_h(f);

        menu_sopra(rh);                 /* as ex_update: what floats stays on top */
        combo_sopra(rh);
        avviso_sopra(rh);
    }
    presenta(r, x, y, w, h);

    u.id = r->win_id;
    u.x = (unsigned int)x; u.y = (unsigned int)y;
    u.larghezza = (unsigned int)w;
    u.altezza   = (unsigned int)h;
    (void)ipc_send((unsigned int)g_server, WIN_MSG_AGGIORNA, &u, sizeof(u));
}

/* =============================================================================
 * ridisegna_controllo — ONE control redrawn, and only its rectangle declared
 * (22 September 2026)
 *
 * Until today every change inside a window — a line of output in a
 * terminal, a selection dragged in a text area — redrew the WHOLE window
 * here and declared the whole window to the server, which copied it all
 * to the screen again. For a terminal that is 640x400 pixels for a line.
 *
 * ! THE RECTANGLE TRAVELS IN WIN_MSG_AGGIORNA, THE SAME MESSAGE AS BEFORE,
 * in the x/y/larghezza/altezza that until now were always the whole window.
 * A wserver older than 0.003 ignores them and repaints everything, which is
 * what it always did: a new toolkit on an old server still works.
 *
 * ! IT ONLY DOES IT WHEN IT CAN PROMISE THE RESULT, and returns 0 otherwise
 * so the caller redraws the whole window as before. Three conditions:
 *   - a control that paints ALL of its rectangle (terminal, text area,
 *     list: each starts with ex_fill_rect of the whole of itself). One that
 *     leaves holes would show whatever was under it;
 *   - a direct child of the window. Inside an MDI child, siblings of the
 *     child window may cover it (see ex_default_proc, EXM_PAINT);
 *   - no sibling created after it overlaps it: those are drawn on top of
 *     it (disegna_figli goes in creation order), and drawing it alone would
 *     cover them.
 * The open menu and combo drop-downs are drawn again on top, as in
 * ex_update(): they may lie over the control.
 * ============================================================================= */
static void disegna_oggetto(Oggetto *o);

/* =============================================================================
 * (0.043) THE BLINKING CARET of the text box with the focus. One for the
 * whole process: only one box has the keys. g_lamp_h is the box drawn last
 * with the caret; drawing it with another caret position or another text
 * lights it again (typing never blinks it away). The message loop flips it
 * every LAMP_MS and redraws that box alone (lampeggia_casella).
 * ============================================================================= */
#define LAMP_MS 500
static ExWindow     g_lamp_h = 0;
static unsigned int g_lamp_t = 0, g_lamp_cur = 0, g_lamp_n = 0;
static int          g_lamp_spento = 0;

/* The box redrawn and only its rectangle sent; 0 when that cannot be
 * promised - a later sibling over it would be painted under - and then the
 * caret simply stays lit, never a whole window twice a second. */
static int lampeggia_casella(Oggetto *o)
{
    ExWindow h = (ExWindow)(o->maniglia), rh;
    Oggetto *r;
    int ox, oy, x0, y0, i;

    if (!o->usato || !(o->stile & EX_VISIBLE) || g_server < 0) return 0;
    rh = radice_h(h);
    r  = ogg(rh);
    if (!r || !r->pix || !r->win_id) return 0;
    for (i = (int)o->maniglia; i < (int)g_ogg_posti; i++) {
        const Oggetto *s = &(*OGG(i));

        if (!s->usato || s->padre != o->padre || !(s->stile & EX_VISIBLE)) continue;
        if (s->x < o->x + o->w && s->x + s->w > o->x && s->y < o->y + o->h && s->y + s->h > o->y)
            return 0;
    }
    origine(o, &ox, &oy);
    x0 = ox + o->x;
    y0 = oy + o->y;
    disegna_oggetto(o);
    ex_update_rect(rh, x0, y0, o->w, o->h);
    return 1;
}

/* The scroll bars of a text area (30 September 2026): see area_barre_disegna. */
#define AREA_BARRA  14

/* (voce 176) The line numbers' strip: as many digits as the last line has,
 * three at least (so the text does not hop at line 10 and 100), a letter
 * and a half of air. 0 without numbers. */
static int area_margine(const Area *A)
{
    unsigned int n, cifre = 1;

    if (!A || !A->numeri) return 0;
    for (n = A->n; n >= 10; n /= 10) cifre++;
    if (cifre < 3) cifre = 3;
    return (int)cifre * AREA_CAR_W + 12;
}

/* The columns that fit, the strip and the bar taken away. */
static void area_colonne(Area *A, int w)
{
    int c = (w - 4 - AREA_BARRA - area_margine(A)) / AREA_CAR_W;

    A->cols = (c > 0) ? (unsigned int)c : 1;
}
static void area_barre_disegna(const Oggetto *o, Area *A, int x, int y);
static void area_aiuto_disegna(const Oggetto *o, Area *A, int x, int y, int gx);
static int  area_aiuto_riga(Area *A, int px, int py);
static int  g_area_barra = 0;       /* 1 vertical, 2 horizontal: a thumb dragged */
static int  g_area_presa = 0;       /* where the thumb was taken */
/* The scroll bar of a list (23 October 2026): see lista_barra_clic. */
static void lista_barra_disegna(const Oggetto *o, Lista *L, int x, int y);
static void elastico_disegna(Oggetto *o, Lista *L, int x, int y);

/* (0.039, voce 145) one line of a name, centred in w pixels or from x */
static void cella_testo(ExWindow f, int x, int y, int w, const char *s, unsigned int l,
                        int centro, unsigned int colore)
{
    char t[64];

    if (l > sizeof(t) - 1) l = sizeof(t) - 1;
    memcpy(t, s, l);
    t[l] = '\0';
    ex_draw_text(f, centro ? x + (w - (int)l * LISTA_CAR_W) / 2 : x, y, t, colore);
}

/* the icon view: the cells of the lines on show. 48 px: icon on top and the
 * name on two lines under it, broken at a space, a dot or a dash, "..."
 * when it goes on; 16 px: icon and name on one line. The choice is the
 * cell's background, as a row's. */
static void lista_celle_disegna(Oggetto *o, Lista *L, int x, int y, int col_fuoco)
{
    int          cw = lista_cella_w(L), ch = lista_alto(L);
    int          grande = L->vista >= 32;
    unsigned int k, c, maxc = (unsigned int)((grande ? cw - 4 : cw - L->vista - 8) / LISTA_CAR_W);

    for (k = 0; k < L->righe; k++)
        for (c = 0; c < L->colonne; c++) {
            unsigned int v = (L->primo + k) * L->colonne + c;
            int          cx = x + 2 + (int)c * cw, cy = y + 2 + (int)k * ch;
            unsigned int fondo = TC.campo, testo_col = TC.campo_testo;
            const char  *s;
            unsigned int l;
            int          scelta;

            if (v >= L->n) return;
            s = &L->voci[v * L->larg];
            l = (unsigned int)strlen(s);
            scelta = v == L->sel || (L->multi && L->segni[v]);
            if (scelta) {
                fondo = col_fuoco ? TC.accento : TC.accento_chiaro;
                if (col_fuoco) testo_col = TC.accento_testo;
            }
            if (g_meta_lista == (ExWindow)(o->maniglia) && v == g_meta_riga)
                fondo = ext_mescola(TC.accento, TC.campo, 160);
            if (fondo != TC.campo) ex_fill_rect(o->padre, cx + 2, cy + 1, cw - 4, ch - 2, fondo);

            if (grande) {
                unsigned int a = l, b = 0;

                if (L->ic[v])
                    ex_icon_draw(o->padre, L->ic[v], cx + (cw - L->vista) / 2, cy + 3,
                                 (unsigned int)L->vista, fondo);
                if (l > maxc) {
                    unsigned int j;

                    a = maxc;
                    for (j = maxc; j > maxc / 2; j--)
                        if (s[j - 1] == ' ' || s[j - 1] == '.' || s[j - 1] == '-' || s[j - 1] == '_') {
                            a = j;
                            break;
                        }
                    b = l - a;
                }
                cella_testo(o->padre, cx, cy + L->vista + 6, cw, s, a, 1, testo_col);
                if (b) {
                    if (b > maxc) {
                        char t[64];

                        if (maxc > sizeof(t) - 1 || maxc < 4) b = maxc;
                        else {
                            memcpy(t, s + a, maxc - 3);
                            memcpy(t + maxc - 3, "...", 3);
                            cella_testo(o->padre, cx, cy + L->vista + 6 + LISTA_RIGA_H, cw,
                                        t, maxc, 1, testo_col);
                            continue;
                        }
                    }
                    cella_testo(o->padre, cx, cy + L->vista + 6 + LISTA_RIGA_H, cw, s + a, b, 1,
                                testo_col);
                }
            } else {
                int tx = cx + 4 + L->vista + 4;

                if (L->ic[v])
                    ex_icon_draw(o->padre, L->ic[v], cx + 4, cy + 2, (unsigned int)L->vista, fondo);
                if (l > maxc && maxc >= 4) {
                    char t[64];

                    if (maxc > sizeof(t) - 1) maxc = sizeof(t) - 1;
                    memcpy(t, s, maxc - 3);
                    memcpy(t + maxc - 3, "...", 3);
                    cella_testo(o->padre, tx, cy + 2, 0, t, maxc, 0, testo_col);
                } else {
                    cella_testo(o->padre, tx, cy + 2, 0, s, l, 0, testo_col);
                }
            }
        }
}
static int  g_lista_barra = 0;      /* 1: a list's thumb is being dragged */
static int  g_lista_presa = 0;
static void disegna_figli(ExWindow padre);
/* The grid (0.034, voce 141): lib/exwin/griglia.c, included at the end. */
static int  griglia_nuova(Oggetto *o);
static void griglia_via(Oggetto *o);
static void griglia_disegna(Oggetto *o, int x, int y);
static int  griglia_tasto(Oggetto *o, unsigned int k);
static long griglia_giu(Oggetto *o, int px, int py, int doppio);
static int  griglia_trascina(Oggetto *o, int px, int py);
static void griglia_su(void);
static void griglia_altrove(ExWindow f, ExWindow c);
static int  griglia_rotella(Oggetto *o, int passo);
static void griglia_destro(Oggetto *o, int px, int py);
static int  griglia_e_editore(const Oggetto *o);
static int  griglia_tasto_ed(Oggetto *eo, unsigned int k);
static int  albero_nuovo(Oggetto *o);
static void albero_via(Oggetto *o);
static void albero_disegna(Oggetto *o, int x, int y);
static int  albero_tasto(Oggetto *o, unsigned int k);
static long albero_giu(Oggetto *o, int px, int py, int doppio);
static int  albero_trascina(Oggetto *o, int px, int py);
static long albero_su(Oggetto *o);
static int  albero_rotella(Oggetto *o, int passo);
static void albero_destro(Oggetto *o, int px, int py);

static int ridisegna_controllo(Oggetto *o)
{
    ExWindow h, rh;
    Oggetto   *r;
    WinRegione w;
    int x0, y0, x1, y1, i;

    if (!o || !o->usato || !(o->stile & EX_VISIBLE) || g_server < 0) return 0;
    /* ! A LABEL IS ACCEPTED TOO (30 September 2026), with its background
     * painted grey first: it does not paint its own rectangle, but in this
     * toolkit a label always sits on the grey of its window (see the note on
     * blending in punto_fuso). It is what lets a status line change without
     * redrawing the window it sits in — EXBrowser's page. */
    if (o->classe != CL_TERMINALE && o->classe != CL_AREA &&
        o->classe != CL_LISTA && o->classe != CL_ETICHETTA) return 0;

    h  = (ExWindow)(o->maniglia);
    rh = radice_h(h);
    r  = ogg(rh);
    if (!r || o->padre != rh) return 0;

    x0 = o->x; y0 = o->y; x1 = o->x + o->w; y1 = o->y + o->h;

    for (i = (int)o->maniglia; i < (int)g_ogg_posti; i++) {
        const Oggetto *s = &(*OGG(i));

        if (!s->usato || s->padre != rh || !(s->stile & EX_VISIBLE)) continue;
        if (s->x < x1 && s->x + s->w > x0 && s->y < y1 && s->y + s->h > y0)
            return 0;
    }

    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > r->w) x1 = r->w;
    if (y1 > r->h) y1 = r->h;
    if (x1 <= x0 || y1 <= y0) return 1;         /* nothing of it is visible */

    if (o->classe == CL_ETICHETTA) ex_fill_rect(rh, o->x, o->y, o->w, o->h, TC.fondo);
    disegna_oggetto(o);
    disegna_figli(h);
    menu_sopra(rh);
    combo_sopra(rh);
    presenta(r, x0, y0, x1 - x0, y1 - y0);

    w.id = r->win_id;
    w.x = (unsigned int)x0;
    w.y = (unsigned int)y0;
    w.larghezza = (unsigned int)(x1 - x0);
    w.altezza   = (unsigned int)(y1 - y0);
    (void)ipc_send((unsigned int)g_server, WIN_MSG_AGGIORNA, &w, sizeof(w));
    return 1;
}

/* -----------------------------------------------------------------------------
 * I controlli, disegnati dalla libreria
 *
 * ! SONO DISEGNATI QUI, NON DAL SERVER, ed e' la conseguenza di avere una
 * zona di pixel per FINESTRA e non per controllo. Un pulsante e' un rettangolo
 * con un bordo e una scritta dentro la zona del suo padre: dargli una zona
 * condivisa sua vorrebbe dire una zona per etichetta, cioe' decine di zone per
 * una finestra qualunque.
 * --------------------------------------------------------------------------- */
static Terminale *term_di(const Oggetto *o)
{
    int i;
    ExWindow h = (ExWindow)(o->maniglia);

    for (i = 0; i < (int)g_term_posti; i++)
        if (g_term[i]->usato && g_term[i]->ogg == h) return g_term[i];
    return 0;
}

/* =============================================================================
 * THE TERMINAL SPEAKS XTERM (exwin.so 0.046, voce 173)
 *
 * Until 0.045 every ESC sequence was swallowed: the grid had letters and no
 * place, colour or screen of its own, so FreeBASIC's LOCATE, COLOR and CLS,
 * ncurses, the shell's coloured prompt did nothing in here - while they
 * worked on the console. Now the child gets TERM=xterm-256color and this
 * does what that entry promises (ncurses' terminfo, every capability):
 *   cursor     CUP HVP CUU CUD CUF CUB CNL CPL CHA HPA VPA, ESC 7/8, CSI s/u,
 *              IND RI NEL, tabs (HT, CBT, CHT, HTS, TBC)
 *   erase      ED EL ECH, ICH DCH IL DL, SU SD, DECSTBM (the region)
 *   colour     SGR 0-9 21-29, 30-37 39 40-47 49 90-97 100-107, 38/48;5;N,
 *              38/48;2;R;G;B (to the nearest of the 256)
 *   modes      DECCKM (?1), DECAWM (?7), DECTCEM (?25), the alternate
 *              screen (?47, ?1047, ?1048, ?1049), IRM (4), the mouse:
 *              ?1000 ?1002 ?1003 with ?1006 (SGR) or the old X10 bytes
 *   answers    DSR 5n 6n, DA c and >c (FreeBASIC asks 6n at start and
 *              waits for ever without an answer)
 *   charsets   ESC ( 0 the DEC line drawing, as ASCII + - | (the font is
 *              Latin-1)
 *   OSC        ESC ] ... BEL/ST swallowed (titles)
 * The wrap is xterm's: the last column waits for the next letter.
 * ============================================================================= */

/* a cell's look: bits 0-8 fg, 9-17 bg (0-255, 256 = default), then flags */
#define TA_DEF        256u
#define TA_FG(a)      ((a) & 0x1FFu)
#define TA_BG(a)      (((a) >> 9) & 0x1FFu)
#define TA_BOLD       (1u << 18)
#define TA_UNDER      (1u << 19)
#define TA_REV        (1u << 20)
#define TA_INVIS      (1u << 21)
#define TA_DIM        (1u << 22)
#define TA_NORMALE    (TA_DEF | (TA_DEF << 9))
#define TA_FAI(fg, bg, f) (((fg) & 0x1FFu) | (((bg) & 0x1FFu) << 9) | (f))

#define TERM_PAR_MAX  16

/* xterm's 256 colours: 16 of the system, the 6x6x6 cube, 24 greys */
static uint32_t term_colore(unsigned int n)
{
    static const uint32_t base[16] = {
        0x000000, 0xCD0000, 0x00CD00, 0xCDCD00, 0x0000EE, 0xCD00CD, 0x00CDCD, 0xE5E5E5,
        0x7F7F7F, 0xFF0000, 0x00FF00, 0xFFFF00, 0x5C5CFF, 0xFF00FF, 0x00FFFF, 0xFFFFFF
    };
    static const unsigned char liv[6] = { 0, 95, 135, 175, 215, 255 };

    if (n < 16) return base[n];
    if (n < 232) {
        n -= 16;
        return ((uint32_t)liv[n / 36] << 16) | ((uint32_t)liv[(n / 6) % 6] << 8) | liv[n % 6];
    }
    if (n < 256) { uint32_t g = 8u + (n - 232u) * 10u; return (g << 16) | (g << 8) | g; }
    return 0;
}

/* 38;2;R;G;B: the nearest of the cube or the greys */
static unsigned int term_rgb256(unsigned int r, unsigned int g, unsigned int b)
{
    unsigned int ri = r < 48 ? 0 : r < 115 ? 1 : (r - 35) / 40;
    unsigned int gi = g < 48 ? 0 : g < 115 ? 1 : (g - 35) / 40;
    unsigned int bi = b < 48 ? 0 : b < 115 ? 1 : (b - 35) / 40;
    unsigned int m = (r + g + b) / 3;

    if (ri == gi && gi == bi && m > 8 && m < 238) return 232u + (m - 8u) / 10u;
    return 16u + ri * 36u + gi * 6u + bi;
}

/* the cell at the cursor's row, column x */
#define TC_I(t, y, x)  ((y) * (t)->cols + (x))

static void term_pulisci(Terminale *t, unsigned int da, unsigned int a)
{
    unsigned int i, n = t->cols * t->righe;

    if (a > n) a = n;
    for (i = da; i < a; i++) {
        t->griglia[i] = ' ';
        t->attr[i] = TA_FAI(TA_DEF, TA_BG(t->cur_attr), 0);   /* erase with the ground (xterm's bce) */
    }
}

/* the region [top, bot] moves up by n rows (new rows blank at the bottom) */
static void term_su(Terminale *t, unsigned int top, unsigned int bot, unsigned int n)
{
    unsigned int c = t->cols, h;

    if (bot >= t->righe || top > bot) return;
    h = bot - top + 1;
    if (n > h) n = h;
    memmove(t->griglia + top * c, t->griglia + (top + n) * c, (h - n) * c);
    memmove(t->attr + top * c, t->attr + (top + n) * c, (size_t)(h - n) * c * sizeof(uint32_t));
    term_pulisci(t, (bot + 1 - n) * c, (bot + 1) * c);
    /* the selected text moves up with the rest of the whole screen; else gone */
    if (t->sel) {
        if (top != 0 || bot != t->righe - 1 || t->sa < n * c || t->sb < n * c) t->sel = 0;
        else { t->sa -= n * c; t->sb -= n * c; }
    }
}

static void term_giu(Terminale *t, unsigned int top, unsigned int bot, unsigned int n)
{
    unsigned int c = t->cols, h;

    if (bot >= t->righe || top > bot) return;
    h = bot - top + 1;
    if (n > h) n = h;
    memmove(t->griglia + (top + n) * c, t->griglia + top * c, (h - n) * c);
    memmove(t->attr + (top + n) * c, t->attr + top * c, (size_t)(h - n) * c * sizeof(uint32_t));
    term_pulisci(t, top * c, (top + n) * c);
    t->sel = 0;
}

/* Fa scorrere la griglia di una riga: dentro la regione, se il cursore ci sta */
static void term_scorri(Terminale *t)
{
    term_su(t, t->rtop, t->rbot, 1);
}

static void term_a_capo(Terminale *t)          /* LF, IND */
{
    if (t->cy == t->rbot) term_scorri(t);
    else if (t->cy + 1 < t->righe) t->cy++;
}

static void term_risali(Terminale *t)          /* RI */
{
    if (t->cy == t->rtop) term_giu(t, t->rtop, t->rbot, 1);
    else if (t->cy > 0) t->cy--;
}

static void term_rispondi(Terminale *t, const char *s)
{
    if (t->fd_in >= 0) write(t->fd_in, s, strlen(s));
}

static void term_salva(Terminale *t)
{
    t->s_cx = t->cx; t->s_cy = t->cy; t->s_attr = t->cur_attr;
    t->s_g0 = t->g0_linee; t->s_awm = t->awm;
}

static void term_riprendi(Terminale *t)
{
    t->cx = t->s_cx < t->cols ? t->s_cx : t->cols - 1;
    t->cy = t->s_cy < t->righe ? t->s_cy : t->righe - 1;
    t->cur_attr = t->s_attr; t->g0_linee = t->s_g0; t->awm = t->s_awm;
    t->wrap = 0;
}

/* the alternate screen: the other buffer pair, swapped in place */
static void term_alterno(Terminale *t, int si, int pulisci)
{
    char     *g;
    uint32_t *a;

    if (!!si == t->alt_su) return;
    if (!t->alt_g) {
        t->alt_g = (char *)malloc(t->cols * t->righe);
        t->alt_a = (uint32_t *)malloc((size_t)t->cols * t->righe * sizeof(uint32_t));
        if (!t->alt_g || !t->alt_a) {
            free(t->alt_g); free(t->alt_a); t->alt_g = 0; t->alt_a = 0;
            return;                     /* no memory: one screen, as a vt100 */
        }
        memset(t->alt_g, ' ', t->cols * t->righe);
        { unsigned int i; for (i = 0; i < t->cols * t->righe; i++) t->alt_a[i] = TA_NORMALE; }
    }
    g = t->griglia; t->griglia = t->alt_g; t->alt_g = g;
    a = t->attr;    t->attr    = t->alt_a; t->alt_a = a;
    t->alt_su = !!si;
    t->sel = 0;
    if (pulisci) term_pulisci(t, 0, t->cols * t->righe);
}

static unsigned int term_par(const Terminale *t, unsigned int i, unsigned int predef)
{
    return (i < t->npar && t->par[i] > 0) ? (unsigned int)t->par[i] : predef;
}

static void term_sgr(Terminale *t)
{
    unsigned int i, p, fg = TA_FG(t->cur_attr), bg = TA_BG(t->cur_attr);
    uint32_t     f = t->cur_attr & ~0x3FFFFu;

    if (t->npar == 0) { t->cur_attr = TA_NORMALE; return; }
    for (i = 0; i < t->npar; i++) {
        p = (unsigned int)t->par[i];
        if (p == 0) { fg = bg = TA_DEF; f = 0; }
        else if (p == 1) f |= TA_BOLD;
        else if (p == 2) f |= TA_DIM;
        else if (p == 4 || p == 21) f |= TA_UNDER;
        else if (p == 7) f |= TA_REV;
        else if (p == 8) f |= TA_INVIS;
        else if (p == 22) f &= ~(TA_BOLD | TA_DIM);
        else if (p == 24) f &= ~TA_UNDER;
        else if (p == 27) f &= ~TA_REV;
        else if (p == 28) f &= ~TA_INVIS;
        else if (p >= 30 && p <= 37) fg = p - 30;
        else if (p == 39) fg = TA_DEF;
        else if (p >= 40 && p <= 47) bg = p - 40;
        else if (p == 49) bg = TA_DEF;
        else if (p >= 90 && p <= 97) fg = p - 90 + 8;
        else if (p >= 100 && p <= 107) bg = p - 100 + 8;
        else if ((p == 38 || p == 48) && i + 1 < t->npar) {
            unsigned int c = TA_DEF;

            if (t->par[i + 1] == 5 && i + 2 < t->npar) {
                c = (unsigned int)t->par[i + 2] & 0xFFu; i += 2;
            } else if (t->par[i + 1] == 2 && i + 4 < t->npar) {
                c = term_rgb256((unsigned)t->par[i + 2] & 0xFF, (unsigned)t->par[i + 3] & 0xFF,
                                (unsigned)t->par[i + 4] & 0xFF);
                i += 4;
            } else break;
            if (p == 38) fg = c; else bg = c;
        }
        /* 3 italic, 5 6 blink, 9 strike: the bitmap font has none; ignored */
    }
    t->cur_attr = TA_FAI(fg, bg, f);
}

static void term_modo(Terminale *t, int su)
{
    unsigned int i;

    for (i = 0; i < t->npar; i++) {
        int p = t->par[i];

        if (!t->privata) {
            if (p == 4) t->irm = su;
            continue;
        }
        switch (p) {
        case 1:    t->decckm = su; break;
        case 7:    t->awm = su; break;
        case 25:   t->cur_vis = su; break;
        case 1000: case 1002: case 1003:
            t->mouse = su ? p : 0; break;
        case 1006: t->mouse_sgr = su; break;
        case 47: case 1047:
            if (!su && p == 1047) term_pulisci(t, 0, t->cols * t->righe);
            term_alterno(t, su, 0);
            break;
        case 1048: if (su) term_salva(t); else term_riprendi(t); break;
        case 1049:
            if (su) { term_salva(t); term_alterno(t, 1, 1); }
            else    { term_alterno(t, 0, 0); term_riprendi(t); }
            break;
        default: break;
        }
    }
}

static void term_csi(Terminale *t, char f)
{
    unsigned int n = term_par(t, 0, 1), c = t->cols, i;
    unsigned int riga = t->cy * c;

    t->wrap = 0;
    if (t->maggiore) {                  /* CSI > c: the secondary DA */
        if (f == 'c') term_rispondi(t, "\033[>0;276;0c");
        return;
    }
    switch (f) {
    case 'A': {                         /* CUU: not above the region's top if inside it */
        unsigned int lim = t->cy >= t->rtop ? t->rtop : 0;

        t->cy = t->cy >= lim + n ? t->cy - n : lim;
        break;
    }
    case 'B': {                         /* CUD: not below the region's bottom if inside it */
        unsigned int lim = t->cy <= t->rbot ? t->rbot : t->righe - 1;

        t->cy = t->cy + n <= lim ? t->cy + n : lim;
        break;
    }
    case 'C': t->cx = t->cx + n < c ? t->cx + n : c - 1; break;
    case 'D': t->cx = t->cx >= n ? t->cx - n : 0; break;
    case 'E': t->cy = t->cy + n < t->righe ? t->cy + n : t->righe - 1; t->cx = 0; break;
    case 'F': t->cy = t->cy >= n ? t->cy - n : 0; t->cx = 0; break;
    case 'G': case '`': t->cx = n - 1 < c ? n - 1 : c - 1; break;
    case 'd': t->cy = n - 1 < t->righe ? n - 1 : t->righe - 1; break;
    case 'H': case 'f': {
        unsigned int r = term_par(t, 0, 1) - 1, k = term_par(t, 1, 1) - 1;

        t->cy = r < t->righe ? r : t->righe - 1;
        t->cx = k < c ? k : c - 1;
        break;
    }
    case 'J': {
        unsigned int m = t->npar ? (unsigned int)t->par[0] : 0;

        if (m == 0)      term_pulisci(t, riga + t->cx, c * t->righe);
        else if (m == 1) term_pulisci(t, 0, riga + t->cx + 1);
        else             term_pulisci(t, 0, c * t->righe);
        if (m >= 2) t->sel = 0;
        break;
    }
    case 'K': {
        unsigned int m = t->npar ? (unsigned int)t->par[0] : 0;

        if (m == 0)      term_pulisci(t, riga + t->cx, riga + c);
        else if (m == 1) term_pulisci(t, riga, riga + t->cx + 1);
        else             term_pulisci(t, riga, riga + c);
        break;
    }
    case 'X': term_pulisci(t, riga + t->cx, riga + (t->cx + n < c ? t->cx + n : c)); break;
    case '@': case 'P': {
        unsigned int resto = c - t->cx;

        if (n > resto) n = resto;
        if (f == '@') {
            memmove(t->griglia + riga + t->cx + n, t->griglia + riga + t->cx, resto - n);
            memmove(t->attr + riga + t->cx + n, t->attr + riga + t->cx, (resto - n) * sizeof(uint32_t));
            term_pulisci(t, riga + t->cx, riga + t->cx + n);
        } else {
            memmove(t->griglia + riga + t->cx, t->griglia + riga + t->cx + n, resto - n);
            memmove(t->attr + riga + t->cx, t->attr + riga + t->cx + n, (resto - n) * sizeof(uint32_t));
            term_pulisci(t, riga + c - n, riga + c);
        }
        break;
    }
    case 'L': if (t->cy >= t->rtop && t->cy <= t->rbot) term_giu(t, t->cy, t->rbot, n); t->cx = 0; break;
    case 'M': if (t->cy >= t->rtop && t->cy <= t->rbot) term_su(t, t->cy, t->rbot, n);  t->cx = 0; break;
    case 'S': term_su(t, t->rtop, t->rbot, n); break;
    case 'T': if (t->npar <= 1) term_giu(t, t->rtop, t->rbot, n); break;
    case 'r': {
        unsigned int a = term_par(t, 0, 1) - 1, b = term_par(t, 1, t->righe) - 1;

        if (b >= t->righe) b = t->righe - 1;
        if (a < b) { t->rtop = a; t->rbot = b; t->cx = 0; t->cy = 0; }
        break;
    }
    case 's': term_salva(t); break;
    case 'u': term_riprendi(t); break;
    case 'm': term_sgr(t); break;
    case 'h': term_modo(t, 1); break;
    case 'l': term_modo(t, 0); break;
    case 'n':
        if (t->privata) break;
        if (n == 5) term_rispondi(t, "\033[0n");
        else if (n == 6) {
            char r[32];

            snprintf(r, sizeof(r), "\033[%u;%uR", t->cy + 1, t->cx + 1);
            term_rispondi(t, r);
        }
        break;
    case 'c': if (!t->privata && term_par(t, 0, 0) == 0) term_rispondi(t, "\033[?62;22c"); break;
    case 'g':
        if (term_par(t, 0, 0) == 0 && t->cx < t->tab_n) t->tab[t->cx] = 0;
        else if (term_par(t, 0, 0) == 3) for (i = 0; i < t->tab_n; i++) t->tab[i] = 0;
        break;
    case 'I':
        while (n--) { do t->cx++; while (t->cx < c - 1 && !(t->cx < t->tab_n && t->tab[t->cx])); }
        if (t->cx >= c) t->cx = c - 1;
        break;
    case 'Z': while (n--) { while (t->cx > 0) { t->cx--; if (t->cx < t->tab_n && t->tab[t->cx]) break; } } break;
    default: break;                     /* not ours: gone, as xterm */
    }
}

/* the DEC line drawing set, as the Latin-1 font can draw it */
static char term_linee(char c)
{
    switch (c) {
    case 'j': case 'k': case 'l': case 'm': case 'n':
    case 't': case 'u': case 'v': case 'w': return '+';
    case 'q': return '-';
    case 'x': return '|';
    case 'a': return '#';
    case '`': return '*';
    case 'f': return (char)0xB0;        /* degree */
    case 'g': return (char)0xB1;        /* plus-minus */
    case '~': return (char)0xB7;        /* bullet */
    case 'y': return '<';
    case 'z': return '>';
    case '{': return 'p';
    case '|': return '!';
    case '}': return (char)0xA3;        /* pound */
    default:  return c;
    }
}

static void term_stampa(Terminale *t, char c)
{
    unsigned int i;

    if (t->g0_linee && (unsigned char)c >= 0x5F && (unsigned char)c <= 0x7E) c = term_linee(c);
    if (t->wrap) {                      /* xterm: the last column waits */
        t->wrap = 0;
        t->cx = 0;
        term_a_capo(t);
    }
    i = TC_I(t, t->cy, t->cx);
    if (t->irm && t->cx + 1 < t->cols) {
        memmove(t->griglia + i + 1, t->griglia + i, t->cols - t->cx - 1);
        memmove(t->attr + i + 1, t->attr + i, (t->cols - t->cx - 1) * sizeof(uint32_t));
    }
    t->griglia[i] = c;
    t->attr[i] = t->cur_attr;
    if (t->cx + 1 < t->cols) t->cx++;
    else if (t->awm) t->wrap = 1;
}

static void term_carattere(Terminale *t, char c)
{
    unsigned char u = (unsigned char)c;

    /* OSC (titles) and DCS: to BEL or ST, swallowed */
    if (t->ansi == 4) {
        if (u == 0x07) t->ansi = 0;
        else if (u == 0x1B) t->ansi = 5;
        return;
    }
    if (t->ansi == 5) { t->ansi = (u == '\\') ? 0 : 4; return; }

    /* the C0 controls act inside a sequence too, as on a vt100 */
    switch (u) {
    case 0x07: return;                  /* BEL */
    case 0x08: if (t->cx > 0) t->cx--; t->wrap = 0; return;
    case 0x09:
        do t->cx++; while (t->cx < t->cols - 1 && !(t->cx < t->tab_n && t->tab[t->cx]));
        if (t->cx >= t->cols) t->cx = t->cols - 1;
        return;
    case 0x0A: case 0x0B: case 0x0C: term_a_capo(t); t->wrap = 0; return;
    case 0x0D: t->cx = 0; t->wrap = 0; return;
    case 0x0E: case 0x0F: return;       /* SO/SI: G1 is never set */
    case 0x18: case 0x1A: t->ansi = 0; return;
    case 0x1B: t->ansi = 1; return;
    default: break;
    }

    if (t->ansi == 1) {                 /* right after ESC */
        t->ansi = 0;
        switch (c) {
        case '[': t->ansi = 2; t->npar = 0; t->par[0] = 0; t->privata = 0;
                  t->maggiore = 0; t->par_c = 0; return;
        case ']': case 'P': case '_': case '^': t->ansi = 4; return;
        case '(': t->ansi = 6; return;
        case ')': case '*': case '+': t->ansi = 7; return;
        case '7': term_salva(t); return;
        case '8': term_riprendi(t); return;
        case 'D': term_a_capo(t); return;
        case 'E': t->cx = 0; term_a_capo(t); return;
        case 'M': term_risali(t); return;
        case 'H': if (t->cx < t->tab_n) t->tab[t->cx] = 1; return;
        case 'c':                       /* RIS: everything back */
            term_alterno(t, 0, 0);
            t->cur_attr = TA_NORMALE; t->rtop = 0; t->rbot = t->righe - 1;
            t->awm = 1; t->cur_vis = 1; t->decckm = 0; t->mouse = 0; t->mouse_sgr = 0;
            t->irm = 0; t->g0_linee = 0; t->cx = t->cy = 0; t->wrap = 0;
            term_pulisci(t, 0, t->cols * t->righe);
            return;
        default: return;                /* ESC = ESC > and the rest: nothing to do */
        }
    }
    if (t->ansi == 6) { t->ansi = 0; t->g0_linee = (c == '0'); return; }
    if (t->ansi == 7) { t->ansi = 0; return; }

    if (t->ansi == 2) {                 /* inside a CSI */
        if (c >= '0' && c <= '9') {
            if (t->npar == 0) t->npar = 1;
            if (t->npar <= TERM_PAR_MAX && t->par[t->npar - 1] < 100000)
                t->par[t->npar - 1] = t->par[t->npar - 1] * 10 + (c - '0');
            return;
        }
        if (c == ';' || c == ':') {
            if (t->npar == 0) t->npar = 1;
            if (t->npar < TERM_PAR_MAX) t->par[t->npar++] = 0;
            return;
        }
        if (c == '?') { t->privata = 1; return; }
        if (c == '>') { t->maggiore = 1; return; }
        if (c == '<' || c == '=') { t->maggiore = 2; return; }
        if (u >= 0x20 && u <= 0x2F) { t->par_c = c; return; }   /* intermediates: ' ' '$' '!'... */
        if (u >= 0x40 && u <= 0x7E) {
            t->ansi = 0;
            if (t->npar > TERM_PAR_MAX) t->npar = TERM_PAR_MAX;
            if (t->par_c == 0 && t->maggiore != 2) term_csi(t, c);
            else if (t->par_c == '!' && c == 'p') {          /* DECSTR, the soft reset */
                t->cur_attr = TA_NORMALE; t->rtop = 0; t->rbot = t->righe - 1;
                t->awm = 1; t->cur_vis = 1; t->decckm = 0; t->irm = 0; t->g0_linee = 0;
            }
            return;
        }
        return;
    }

    if (u < 0x20) return;               /* the other C0 bytes: nothing */
    term_stampa(t, c);
}

static void term_riga_disegna(ExWindow f, const Terminale *t, int x, int ry, unsigned int r,
                              unsigned int a, unsigned int b)
{
    unsigned int i0 = r * t->cols, c = 0;
    char         linea[129];

    while (c < t->cols) {
        unsigned int i = i0 + c, k = 0, fg, bg;
        uint32_t     at = t->attr[i];
        int          sel = (a <= b && i >= a && i <= b);
        uint32_t     cf, cb;

        /* a run: the same look, the same side of the selection */
        while (c + k < t->cols && k < 128 && t->attr[i + k] == at &&
               (a <= b && i + k >= a && i + k <= b) == sel) {
            linea[k] = t->griglia[i + k];
            k++;
        }
        linea[k] = '\0';
        fg = TA_FG(at); bg = TA_BG(at);
        if ((at & TA_BOLD) && fg < 8) fg += 8;      /* xterm's bright bold */
        cf = fg == TA_DEF ? EX_WHITE : term_colore(fg);
        cb = bg == TA_DEF ? EX_BLACK : term_colore(bg);
        if (at & TA_DIM) cf = (cf >> 1) & 0x7F7F7Fu;
        if (!!(at & TA_REV) != sel) { uint32_t s = cf; cf = cb; cb = s; }
        if (cb != EX_BLACK) ex_fill_rect(f, x + (int)c * 8, ry, (int)k * 8, 16, cb);
        if (!(at & TA_INVIS)) ex_draw_text(f, x + (int)c * 8, ry, linea, cf);
        if (at & TA_UNDER) ex_fill_rect(f, x + (int)c * 8, ry + 15, (int)k * 8, 1, cf);
        c += k;
    }
}

/* the mouse as xterm reports it: SGR (?1006) or the X10 bytes */
/* b: 0 left, 1 middle, 2 right, 3 release (X10), 64/65 wheel; +32 motion */
static void term_mouse_manda(Terminale *t, unsigned int k, unsigned int b, int rilascio)
{
    char         s[40];
    unsigned int col = k % t->cols + 1, riga = k / t->cols + 1;

    if (t->mouse_sgr)
        snprintf(s, sizeof(s), "\033[<%u;%u;%u%c", b, col, riga, rilascio ? 'm' : 'M');
    else {
        if (col > 223) col = 223;
        if (riga > 223) riga = 223;
        snprintf(s, sizeof(s), "\033[M%c%c%c", (char)(32 + (rilascio ? 3 : b)),
                 (char)(32 + col), (char)(32 + riga));
    }
    term_rispondi(t, s);
}

/* =============================================================================
 * THE TERMINAL'S MOUSE SELECTION (exwin.so 0.031, voce 135)
 *
 * Press, drag, release: the cells in between (reading order, like xterm)
 * are shown inverted and go to the clipboard on release; a double click
 * takes the word. Ctrl+Shift+C and Ctrl+Ins copy again. Trailing blanks of
 * each row are dropped: the grid pads with spaces, the text didn't have them.
 * ============================================================================= */
static unsigned int term_cella(Oggetto *co, Terminale *t, int x, int y)
{
    int ox, oy, r, c;

    origine(co, &ox, &oy);
    r = (y - oy - co->y) / 16;
    c = (x - ox - co->x) / 8;
    if (y - oy - co->y < 0) r = 0;
    if (x - ox - co->x < 0) c = 0;
    if (r >= (int)t->righe) r = (int)t->righe - 1;
    if (c >= (int)t->cols)  c = (int)t->cols - 1;
    return (unsigned int)r * t->cols + (unsigned int)c;
}

static void term_sel_ordina(const Terminale *t, unsigned int *a, unsigned int *b)
{
    *a = t->sa < t->sb ? t->sa : t->sb;
    *b = t->sa < t->sb ? t->sb : t->sa;
}

static unsigned int term_sel_copia(Terminale *t)
{
    unsigned int a, b, r, n = 0;
    char        *s;

    if (t->sel != 2) return 0;
    term_sel_ordina(t, &a, &b);
    s = (char *)malloc(b - a + 2 + t->righe);
    if (!s) return 0;
    for (r = a / t->cols; r <= b / t->cols; r++) {
        unsigned int da = (r == a / t->cols) ? a % t->cols : 0;
        unsigned int fino = (r == b / t->cols) ? b % t->cols + 1 : t->cols;
        unsigned int l = fino;

        while (l > da && t->griglia[r * t->cols + l - 1] == ' ') l--;
        memcpy(s + n, t->griglia + r * t->cols + da, l - da);
        n += l - da;
        /* a row that wraps to the end goes on; one cut short ends a line */
        if (r < b / t->cols && l < t->cols) s[n++] = '\n';
    }
    n = n ? ex_clipboard_set(s, n) : 0;
    free(s);
    return n;
}

/* double click: the word under the pointer, up to blanks */
static void term_sel_parola(Terminale *t, unsigned int k)
{
    unsigned int r0 = k - k % t->cols, r1 = r0 + t->cols - 1;
    unsigned int a = k, b = k;

    if (t->griglia[k] == ' ') return;
    while (a > r0 && t->griglia[a - 1] != ' ') a--;
    while (b < r1 && t->griglia[b + 1] != ' ') b++;
    t->sa = a; t->sb = b; t->sel = 2;
}

/* one piece of a row, in chunks: no ceiling on the width */
/* =============================================================================
 * CAMBIARE MISURA A UN TERMINALE
 *
 * ! IL TESTO SI PORTA DIETRO DAL FONDO, NON DALLA CIMA, ed e' l'unica scelta
 * che non fa sparire quello che si stava guardando. La riga che interessa e'
 * sempre l'ultima scritta — il prompt, la risposta all'ultimo comando —, e
 * allineando le griglie in alto quella finirebbe fuori dal bordo inferiore
 * appena la finestra si stringe. E' quello che fa xterm, e per lo stesso
 * motivo.
 *
 * ! E LA MISURA NUOVA SI DICE AL pty, o l'avra' cambiata solo la finestra. Un
 * programma a schermo pieno la chiede al pty con PTY_CTL_LEGGI_MISURA: senza
 * questa riga continuerebbe a disegnare 80x25 dentro un'area piu' grande, che
 * e' esattamente il difetto che si sta togliendo.
 * ============================================================================= */
/* one screen (letters and looks) into a new size, the bottom rows kept */
static int term_coppia(char **g, uint32_t **a, unsigned int vc, unsigned int vr,
                       unsigned int cols, unsigned int righe)
{
    char        *ng = (char *)malloc(cols * righe);
    uint32_t    *na = (uint32_t *)malloc((size_t)cols * righe * sizeof(uint32_t));
    unsigned int nr = righe < vr ? righe : vr, nc = cols < vc ? cols : vc;
    unsigned int sy = vr - nr, dy = righe - nr, r, c, i;

    if (!ng || !na) { free(ng); free(na); return 0; }
    memset(ng, ' ', cols * righe);
    for (i = 0; i < cols * righe; i++) na[i] = TA_NORMALE;
    for (r = 0; r < nr; r++)
        for (c = 0; c < nc; c++) {
            ng[(dy + r) * cols + c] = (*g)[(sy + r) * vc + c];
            na[(dy + r) * cols + c] = (*a)[(sy + r) * vc + c];
        }
    free(*g); free(*a);
    *g = ng; *a = na;
    return 1;
}

static void term_misura(Terminale *t, unsigned int cols, unsigned int righe)
{
    unsigned int   sy, k;
    unsigned char *nt;

    if (!t->usato || cols == 0 || righe == 0) return;
    if (cols == t->cols && righe == t->righe) return;

    nt = (unsigned char *)malloc(cols);
    if (!nt) return;                    /* niente memoria: si resta com'era */
    if (!term_coppia(&t->griglia, &t->attr, t->cols, t->righe, cols, righe)) { free(nt); return; }
    if (t->alt_g && !term_coppia(&t->alt_g, &t->alt_a, t->cols, t->righe, cols, righe)) {
        free(t->alt_g); free(t->alt_a); t->alt_g = 0; t->alt_a = 0;
    }
    for (k = 0; k < cols; k++) nt[k] = (k < t->tab_n) ? t->tab[k] : (k % 8 == 0);
    free(t->tab);
    t->tab = nt; t->tab_n = cols;

    sy = t->righe > righe ? t->righe - righe : 0;       /* rows gone from the top */
    t->cy = t->cy >= sy ? t->cy - sy + (righe > t->righe ? righe - t->righe : 0) : 0;
    if (t->cy >= righe) t->cy = righe - 1;
    if (t->cx >= cols)  t->cx = cols - 1;
    t->wrap  = 0;
    t->rtop  = 0;                       /* xterm forgets the region at a resize */
    t->rbot  = righe - 1;

    t->cols  = cols;
    t->righe = righe;
    t->sel   = 0;                       /* cells changed place */

    pty_ctl(t->fd_in, PTY_CTL_MISURA, (righe << 16) | cols);
}

/* Legge cio' che la shell ha scritto, se c'e'. Rende 1 se qualcosa e'
 * cambiato e la finestra va ridisegnata. */
static int term_leggi(Terminale *t)
{
    struct pollfd v[1];
    char buf[256];
    int  n, i, cambiato = 0;

    if (!t->usato || t->fd_out < 0) return 0;

    /* ! SI GUARDA CON poll PRIMA DI LEGGERE. Una read su una pipe vuota
     * BLOCCA, e un toolkit che si blocca dentro il proprio ciclo di eventi
     * smette di rispondere a tutto il resto — mouse compreso. */
    for (;;) {
        v[0].fd = t->fd_out;
        v[0].events = POLLIN;
        v[0].revents = 0;
        if (poll(v, 1, 0) <= 0) break;
        if (!(v[0].revents & POLLIN)) break;

        n = (int)read(t->fd_out, buf, sizeof(buf));

        /* ! read che rende 0 E' LA FINE DEI DATI, cioe' il programma dentro il
         * terminale se n'e' andato. Fino al 17 agosto 2026 qui si usciva dal
         * ciclo e basta: la finestra restava aperta con dentro una shell
         * morta, e chi ci batteva dentro non capiva perche' non rispondesse
         * piu' niente. Adesso lo si segna, e il ciclo dei messaggi lo dice
         * all'applicazione UNA volta sola. */
        if (n == 0) { t->finito = 1; break; }
        if (n < 0) break;

        for (i = 0; i < n; i++) term_carattere(t, buf[i]);
        cambiato = 1;
    }
    return cambiato;
}

/* =============================================================================
 * term_uscite — has a terminal's program ended? (16 October 2026)
 *
 * ! THE PROGRAM'S OWN END COUNTS, not only the end of the data. The user:
 * `exit` in an ExWin terminal did not close its window. The end of data comes
 * when nobody holds the pty's slave any more, and a job the shell started
 * with '&' (its autoexec starts some) inherits it and outlives the shell. So
 * when the program we started has ended, it is over: waitpid without
 * waiting, on our own child. Called also when the message loop's poll times
 * out - with the pty silent, nothing else would wake it. 1 if one ended.
 * ============================================================================= */
static int term_uscite(void)
{
    int j, st, uscito = 0;

    for (j = 0; j < (int)g_term_posti; j++) {
        Terminale *t = g_term[j];

        if (!t->usato || t->finito || t->pid <= 0) continue;
        if (waitpid(t->pid, &st, WNOHANG) == t->pid) {
            term_leggi(t);                  /* what it wrote last */
            t->finito = 1;
            t->pid    = 0;
            uscito    = 1;
        }
    }
    return uscito;
}

/* (0.046) a motion over a terminal that asked for it (?1002 with a button,
 * ?1003 always: FreeBASIC's GETMOUSE): once per cell, not per pixel */
static void term_mouse_moto(Terminale *t, Oggetto *co, int x, int y, unsigned int b)
{
    unsigned int k = term_cella(co, t, x, y);

    if (k == t->m_ult) return;
    t->m_ult = k;
    term_mouse_manda(t, k, b, 0);
}

/* Un tasto dentro il terminale: eco nella griglia, e alla shell si manda solo
 * la riga finita. Rende 1 se il tasto e' stato consumato. */
/* ! IL TASTO SI MANDA E BASTA, E QUESTA FUNZIONE E' DIVENTATA TRE RIGHE.
 * Prima teneva una riga sua (t->riga), la correggeva col Backspace, ne faceva
 * l'eco a mano e la spediva tutta insieme all'Invio: era una disciplina di
 * linea scritta dentro un'applicazione grafica, e per questo la shell lanciata
 * a mano su una pipe non ne aveva nessuna. Adesso quel lavoro sta nel pty, che
 * lo fa per chiunque — il terminale in finestra come un futuro telnet.
 *
 * ! E L'ECO NON SI DISEGNA PIU' QUI: torna dal master insieme all'uscita del
 * programma, e la disegna il ciclo che legge. Farlo in tutt'e due i posti
 * darebbe ogni lettera due volte. */
static int term_tasto(Terminale *t, unsigned int c)
{
    unsigned char b;

    /* (0.029) the arrows and their friends as an xterm sends them: the
     * shell's line editor (sh, history and editing on a pty) reads them,
     * as does any program that reads a terminal in raw mode */
    if (c > 0xFF) {
        const char *seq = 0;

        /* (0.046) DECCKM (?1): the arrows, Home and End as SS3, as xterm */
        int app = t->decckm;

        switch (c) {
        case KBD_K_UP:    seq = app ? "\033OA" : "\033[A";  break;
        case KBD_K_DOWN:  seq = app ? "\033OB" : "\033[B";  break;
        case KBD_K_RIGHT: seq = app ? "\033OC" : "\033[C";  break;
        case KBD_K_LEFT:  seq = app ? "\033OD" : "\033[D";  break;
        case KBD_K_HOME:  seq = app ? "\033OH" : "\033[H";  break;
        case KBD_K_END:   seq = app ? "\033OF" : "\033[F";  break;
        case KBD_K_INS:   seq = "\033[2~"; break;
        case KBD_K_DEL:   seq = "\033[3~"; break;
        case KBD_K_PGUP:  seq = "\033[5~"; break;
        case KBD_K_PGDN:  seq = "\033[6~"; break;
        case KBD_K_F(1):  seq = "\033OP";   break;
        case KBD_K_F(2):  seq = "\033OQ";   break;
        case KBD_K_F(3):  seq = "\033OR";   break;
        case KBD_K_F(4):  seq = "\033OS";   break;
        case KBD_K_F(5):  seq = "\033[15~"; break;
        case KBD_K_F(6):  seq = "\033[17~"; break;
        case KBD_K_F(7):  seq = "\033[18~"; break;
        case KBD_K_F(8):  seq = "\033[19~"; break;
        case KBD_K_F(9):  seq = "\033[20~"; break;
        case KBD_K_F(10): seq = "\033[21~"; break;
        case KBD_K_F(11): seq = "\033[23~"; break;
        case KBD_K_F(12): seq = "\033[24~"; break;
        default: return 0;
        }
        write(t->fd_in, seq, strlen(seq));
        return 1;
    }

    b = (unsigned char)(c == '\r' ? '\n' : c);
    write(t->fd_in, &b, 1);
    return 1;
}

/* =============================================================================
 * IL MENU — geometria, disegno, mouse e tasti
 *
 * ! LE MISURE SI RICALCOLANO, NON SI RICORDANO. Larghezza di un titolo e
 * larghezza di una tendina discendono dal testo: tenerle in un campo vorrebbe
 * dire ricordarsi di aggiornarle ogni volta che si aggiunge una voce, e
 * dimenticarsene una volta da' un menu che si disegna sopra il successivo.
 * Sono moltiplicazioni per otto: costano meno del difetto.
 * ============================================================================= */
static Menu *menu_della_finestra(ExWindow f)
{
    Oggetto *r = radice(f);
    int i;

    if (!r) return 0;
    for (i = 0; i < (int)g_ogg_posti; i++)
        if ((*OGG(i)).usato && (*OGG(i)).classe == CL_MENU &&
            radice_h((ExWindow)(i + 1)) == radice_h(f))
            return menu_di(&(*OGG(i)));
    return 0;
}

static void menu_geometria(Menu *M)
{
    unsigned int i;
    int x = 4;

    for (i = 0; i < M->n; i++) {
        M->titolo[i].x = x;
        M->titolo[i].w = larg(M->titolo[i].nome) + 16;
        x += M->titolo[i].w;
    }
}

/* La larghezza di una tendina: la voce piu' lunga, con la scorciatoia contata
 * a destra e tre spazi in mezzo perche' non si tocchino. */
/* Room for the check mark, in a drop-down that has entries with one. */
static int menu_spazio_spunta(const MenuTitolo *T)
{
    unsigned int i;

    for (i = 0; i < T->n; i++) if (T->voce[i].spunta) return 12;
    return 0;
}

static int menu_tendina_w(const MenuTitolo *T)
{
    unsigned int i;
    int max = 8;

    /* ! SI MISURA IN PIXEL, NON IN CARATTERI, e prima si contavano i
     * caratteri. Con un font a larghezza fissa le due cose coincidono; con uno
     * proporzionale no, e una tendina larga «il numero di lettere per otto»
     * taglierebbe proprio le voci con le lettere larghe. Il conto dei tre
     * spazi fra la voce e la scorciatoia resta un conto di caratteri, perche'
     * tre spazi sono tre spazi in qualunque font. */
    for (i = 0; i < T->n; i++) {
        const char *t   = T->voce[i].testo;
        const char *tab = strchr(t, '\t');
        int l;

        if (tab) {
            char sinistra[64];
            unsigned int q = (unsigned int)(tab - t);

            if (q >= sizeof(sinistra)) q = sizeof(sinistra) - 1;
            memcpy(sinistra, t, q);
            sinistra[q] = '\0';
            l = larg(sinistra) + 3 * larg(" ") + larg(tab + 1);
        } else {
            l = larg(t);
        }

        if (l > max) max = l;
    }
    return max + 20 + menu_spazio_spunta(T);
}

static int menu_tendina_h(const MenuTitolo *T)
{
    return (int)T->n * MENU_RIGA_H + 6;
}

/* La tendina aperta, in coordinate dell'area del client. Rende 0 se non ce
 * n'e' nessuna. */
static int menu_tendina_dove(Menu *M, int *tx, int *ty, int *tw, int *th)
{
    Oggetto *o = ogg(M->ogg);
    Oggetto *r;
    int ox, oy;

    if (!o || M->aperto < 0 || M->aperto >= (int)M->n) return 0;

    origine(o, &ox, &oy);
    *tw = menu_tendina_w(&M->titolo[M->aperto]);
    *th = menu_tendina_h(&M->titolo[M->aperto]);
    *tx = ox + o->x + M->titolo[M->aperto].x;
    *ty = oy + o->y + o->h;

    /* ! SI SPOSTA A SINISTRA INVECE DI USCIRE. Una tendina tagliata a meta'
     * nasconde proprio le voci piu' lunghe, che sono quelle con la
     * scorciatoia scritta a destra. */
    r = radice(M->ogg);
    if (r && *tx + *tw > r->w) *tx = r->w - *tw;
    if (*tx < 0) *tx = 0;
    return 1;
}

/* La tendina laterale aperta: di fianco alla voce che l'ha aperta, a destra
 * della tendina — o a sinistra, se a destra non c'e' posto nella finestra. */
static int menu_sub_dove(Menu *M, int *sx, int *sy, int *sw, int *sh)
{
    int tx, ty, tw, th;
    MenuTitolo *T;
    Oggetto *r;
    unsigned int i;

    if (M->sub_aperta < 0 || !menu_tendina_dove(M, &tx, &ty, &tw, &th)) return 0;
    T = &M->titolo[M->aperto];
    for (i = 0; i < T->n; i++)
        if (T->voce[i].sub == M->sub_aperta) break;
    if (i == T->n) return 0;

    *sw = menu_tendina_w(&M->sub[M->sub_aperta]);
    *sh = menu_tendina_h(&M->sub[M->sub_aperta]);
    *sx = tx + tw - 2;
    *sy = ty + (int)i * MENU_RIGA_H;
    r = radice(M->ogg);
    if (r && *sx + *sw > r->w) *sx = tx - *sw + 2;
    if (*sx < 0) *sx = 0;
    if (r && *sy + *sh > r->h) *sy = r->h - *sh;
    return 1;
}

/* Le voci di una tendina, principale o laterale: lo stesso disegno. */
static void menu_voci_disegna(ExWindow f, const MenuTitolo *T, int tx, int ty,
                              int tw, int evidenziata)
{
    unsigned int i;
    int sp = menu_spazio_spunta(T);

    for (i = 0; i < T->n; i++) {
        int ry = ty + 3 + (int)i * MENU_RIGA_H;
        const char *t   = T->voce[i].testo;
        const char *tab = strchr(t, '\t');
        char sinistra[MENU_TESTO_MAX];
        unsigned int colore = TC.menu_testo;

        if (T->voce[i].id == 0) {
            ex_fill_rect(f, tx + 4, ry + MENU_RIGA_H / 2 - 1, tw - 8, 1, TC.ombra2);
            ex_fill_rect(f, tx + 4, ry + MENU_RIGA_H / 2,     tw - 8, 1, TC.luce);
            continue;
        }
        if ((int)i == evidenziata) {
            ex_fill_rect(f, tx + 2, ry - 1, tw - 4, MENU_RIGA_H, TC.menu_sopra);
            colore = TC.menu_sopra_testo;
        }
        if (T->voce[i].spento)
            colore = (int)i == evidenziata ? ext_mescola(TC.menu_sopra_testo, TC.menu_sopra, 110)
                                           : TC.testo_spento;
        if (tab) {
            unsigned int l = (unsigned int)(tab - t);

            if (l >= sizeof(sinistra)) l = sizeof(sinistra) - 1;
            memcpy(sinistra, t, l);
            sinistra[l] = '\0';
            ex_draw_text(f, tx + 8 + sp, ry, sinistra, colore);
            ex_draw_text(f, tx + tw - 8 - larg(tab + 1), ry, tab + 1, colore);
        } else {
            ex_draw_text(f, tx + 8 + sp, ry, t, colore);
        }
        if (T->voce[i].spunta == 2) {           /* the check mark, drawn */
            static const signed char dy[8] = { 7, 8, 9, 8, 7, 6, 5, 4 };
            int k;

            for (k = 0; k < 8; k++)
                ex_fill_rect(f, tx + 6 + k, ry + dy[k], 1, 2, colore);
        }
        if (T->voce[i].sub >= 0) ex_draw_text(f, tx + tw - 8 - larg(">"), ry, ">", colore);
    }
}

/* ! SI DISEGNA DOPO TUTTI GLI ALTRI, e non insieme alla barra: una tendina
 * aperta COPRE i controlli sotto di se', e i figli si disegnano in ordine di
 * creazione — il menu si crea per primo, quindi finirebbe sotto. */
static void menu_sopra(ExWindow f)
{
    Menu *M = menu_della_finestra(f);
    MenuTitolo *T;
    int tx, ty, tw, th;
    unsigned int i;

    if (!M || !menu_tendina_dove(M, &tx, &ty, &tw, &th)) return;

    T = &M->titolo[M->aperto];

    /* Un separatore e' un solco, non una voce: non si sceglie e non si
     * evidenzia (menu_voci_disegna). */
    ex_fill_rect(f, tx, ty, tw, th, TC.menu_fondo);
    rilievo_tema(f, tx, ty, tw, th, 0);
    menu_voci_disegna(f, T, tx, ty, tw, M->sotto);

    if (menu_sub_dove(M, &tx, &ty, &tw, &th)) {
        ex_fill_rect(f, tx, ty, tw, th, TC.menu_fondo);
        rilievo_tema(f, tx, ty, tw, th, 0);
        menu_voci_disegna(f, &M->sub[M->sub_aperta], tx, ty, tw, M->sub_sotto);
    }
    (void)i;
}

static int menu_voce_vicina(const MenuTitolo *T, int da, int passo);

/* Rende 1 se il clic era roba del menu — e allora NON deve arrivare ai
 * controlli sotto. `cmd` esce diverso da zero solo se si e' scelta una voce. */
static int menu_clic(ExWindow f, int x, int y, unsigned int *cmd)
{
    Menu *M = menu_della_finestra(f);
    Oggetto *o;
    int ox, oy, bx, by;
    unsigned int i;

    *cmd = 0;
    if (!M) return 0;

    o = ogg(M->ogg);
    if (!o) return 0;
    origine(o, &ox, &oy);
    bx = ox + o->x;
    by = oy + o->y;

    /* 1. dentro la barra: si apre, o si richiude quella gia' aperta */
    if (y >= by && y < by + o->h && x >= bx && x < bx + o->w) {
        for (i = 0; i < M->n; i++)
            if (x >= bx + M->titolo[i].x &&
                x <  bx + M->titolo[i].x + M->titolo[i].w) {
                M->aperto = (M->aperto == (int)i) ? -1 : (int)i;
                M->sotto  = -1;
                M->sub_aperta = -1;
                return 1;
            }
        M->aperto = -1;             /* uno spazio vuoto della barra chiude */
        return 1;
    }

    /* 2. dentro la tendina laterale aperta: si sceglie da li' */
    {
        int tx, ty, tw, th;

        if (menu_sub_dove(M, &tx, &ty, &tw, &th) &&
            x >= tx && x < tx + tw && y >= ty && y < ty + th) {
            int r = (y - ty - 3) / MENU_RIGA_H;
            MenuTitolo *S = &M->sub[M->sub_aperta];

            if (r >= 0 && r < (int)S->n && S->voce[r].id != 0 && !S->voce[r].spento)
                *cmd = S->voce[r].id;
            M->aperto = -1; M->sotto = -1; M->sub_aperta = -1;
            return 1;
        }
    }

    /* 3. dentro la tendina aperta: si sceglie, o si apre la laterale */
    {
        int tx, ty, tw, th;

        if (menu_tendina_dove(M, &tx, &ty, &tw, &th) &&
            x >= tx && x < tx + tw && y >= ty && y < ty + th) {
            int r = (y - ty - 3) / MENU_RIGA_H;
            MenuTitolo *T = &M->titolo[M->aperto];

            if (r >= 0 && r < (int)T->n && T->voce[r].sub >= 0) {
                M->sotto      = r;
                M->sub_aperta = T->voce[r].sub;
                M->sub_sotto  = menu_voce_vicina(&M->sub[M->sub_aperta], 0, 1);
                return 1;
            }
            if (r >= 0 && r < (int)T->n && T->voce[r].id != 0 && !T->voce[r].spento)
                *cmd = T->voce[r].id;
            M->aperto = -1;
            M->sotto  = -1;
            M->sub_aperta = -1;
            return 1;
        }
    }

    /* 3. altrove, con una tendina aperta: si chiude e IL CLIC SI MANGIA.
     * ! CHIUDERE E LASCIAR PASSARE SAREBBE PEGGIO DI TUTT'E DUE: chi clicca
     * fuori da un menu vuole chiuderlo, non premere quello che c'e' sotto —
     * e sotto ci puo' essere un pulsante che cancella qualcosa. */
    if (M->aperto >= 0) {
        M->aperto = -1;
        M->sotto  = -1;
        M->sub_aperta = -1;
        return 1;
    }
    return 0;
}

/* La prima voce scegliibile a partire da `da`, andando in direzione `passo`.
 * Serve a saltare i separatori, che non si possono evidenziare. */
static int menu_voce_vicina(const MenuTitolo *T, int da, int passo)
{
    int i, n = (int)T->n;

    for (i = 0; i < n; i++) {
        if (da < 0) da = n - 1;
        if (da >= n) da = 0;
        if (T->voce[da].id != 0) return da;
        da += passo;
    }
    return -1;
}

static int menu_tasto(ExWindow f, unsigned int k, unsigned int *cmd)
{
    Menu *M = menu_della_finestra(f);
    unsigned int c = k & KBD_KEY_MASK;

    *cmd = 0;
    if (!M || M->n == 0) return 0;

    /* ! F10 APRE, ED E' L'UNICO TASTO CHE FUNZIONA A MENU CHIUSO. Tutto il
     * resto — frecce, Invio, Esc — appartiene ai controlli finche' un menu non
     * e' aperto: un menu che si prendesse le frecce sempre renderebbe muta una
     * lista, che e' esattamente il difetto del pulsante che si prendeva il
     * fuoco. */
    if (M->aperto < 0) {
        if (c != KBD_K_F(10)) return 0;
        M->aperto = 0;
        M->sotto  = menu_voce_vicina(&M->titolo[0], 0, 1);
        M->sub_aperta = -1;
        return 1;
    }

    /* Nella tendina laterale: su e giu' dentro, Invio sceglie, sinistra o Esc
     * tornano alla tendina da cui si era venuti. */
    if (M->sub_aperta >= 0) {
        MenuTitolo *S = &M->sub[M->sub_aperta];

        switch (c) {
        case 27:
        case KBD_K_LEFT:
            M->sub_aperta = -1;
            return 1;
        case KBD_K_RIGHT:           /* come su Windows: al titolo dopo */
            M->sub_aperta = -1;
            M->aperto = (M->aperto + 1 >= (int)M->n) ? 0 : M->aperto + 1;
            M->sotto  = menu_voce_vicina(&M->titolo[M->aperto], 0, 1);
            return 1;
        case KBD_K_UP:
            M->sub_sotto = menu_voce_vicina(S, M->sub_sotto - 1, -1);
            return 1;
        case KBD_K_DOWN:
            M->sub_sotto = menu_voce_vicina(S, M->sub_sotto + 1, 1);
            return 1;
        case '\n':
        case '\r':
            if (M->sub_sotto >= 0 && M->sub_sotto < (int)S->n && !S->voce[M->sub_sotto].spento)
                *cmd = S->voce[M->sub_sotto].id;
            M->aperto = -1; M->sotto = -1; M->sub_aperta = -1;
            return 1;
        default:
            M->aperto = -1; M->sotto = -1; M->sub_aperta = -1;
            return 1;
        }
    }

    /* Destra o Invio su una voce che apre una tendina laterale: la apre. */
    if ((c == KBD_K_RIGHT || c == '\n' || c == '\r') && M->sotto >= 0 &&
        M->sotto < (int)M->titolo[M->aperto].n &&
        M->titolo[M->aperto].voce[M->sotto].sub >= 0) {
        M->sub_aperta = M->titolo[M->aperto].voce[M->sotto].sub;
        M->sub_sotto  = menu_voce_vicina(&M->sub[M->sub_aperta], 0, 1);
        return 1;
    }

    switch (c) {
    case 27:                            /* Esc: lo stesso di ExDlg */
        M->aperto = -1; M->sotto = -1;
        return 1;

    case KBD_K_LEFT:
        M->aperto = (M->aperto == 0) ? (int)M->n - 1 : M->aperto - 1;
        M->sotto  = menu_voce_vicina(&M->titolo[M->aperto], 0, 1);
        return 1;

    case KBD_K_RIGHT:
        M->aperto = (M->aperto + 1 >= (int)M->n) ? 0 : M->aperto + 1;
        M->sotto  = menu_voce_vicina(&M->titolo[M->aperto], 0, 1);
        return 1;

    case KBD_K_UP:
        M->sotto = menu_voce_vicina(&M->titolo[M->aperto], M->sotto - 1, -1);
        return 1;

    case KBD_K_DOWN:
        M->sotto = menu_voce_vicina(&M->titolo[M->aperto], M->sotto + 1, 1);
        return 1;

    case '\n':
    case '\r':
        if (M->sotto >= 0 && M->sotto < (int)M->titolo[M->aperto].n &&
            !M->titolo[M->aperto].voce[M->sotto].spento)
            *cmd = M->titolo[M->aperto].voce[M->sotto].id;
        M->aperto = -1; M->sotto = -1;
        return 1;

    default:
        break;
    }

    /* ! QUALUNQUE ALTRO TASTO CHIUDE, invece di essere ignorato. Un menu
     * aperto che mangia le lettere in silenzio da' un editor in cui si batte e
     * non compare niente, e non c'e' modo di capire perche'. */
    M->aperto = -1;
    M->sotto  = -1;
    return 1;
}

/* =============================================================================
 * MDI — le funzioni di servizio
 *
 * ! LA MISURA DI UNA FINESTRA FIGLIA E' QUELLA DI FUORI, telaio compreso, e
 * QUI E' DIVERSA da una finestra di primo livello — dove w e h sono l'area del
 * client e il telaio lo aggiunge il server INTORNO. La ragione e' che una
 * finestra figlia si trascina dentro un contenitore e si deve fermare al
 * bordo: con la misura di dentro, «sta dentro?» vorrebbe dire sommare il
 * telaio a ogni confronto, in ogni punto in cui lo si chiede. Con la misura di
 * fuori la domanda e' un rettangolo dentro un rettangolo.
 * ============================================================================= */
static void mdi_client(Oggetto *o, int *cx, int *cy, int *cw, int *ch)
{
    int ox, oy;

    origine(o, &ox, &oy);
    *cx = ox + o->x + MDI_BORDO;
    *cy = oy + o->y + MDI_BARRA_H + MDI_BORDO;
    *cw = o->w - 2 * MDI_BORDO;
    *ch = o->h - MDI_BARRA_H - 2 * MDI_BORDO;
    if (*cw < 0) *cw = 0;
    if (*ch < 0) *ch = 0;
}

/* Il figlio davanti a tutti, cioe' quello con z piu' alto. Rende 0 se il
 * contenitore e' vuoto. */
static ExWindow mdi_attivo(ExWindow cont)
{
    ExWindow   scelto = 0;
    unsigned int zmax = 0;
    int          i;

    for (i = 0; i < (int)g_ogg_posti; i++)
        if ((*OGG(i)).usato && (*OGG(i)).classe == CL_MDIFIGLIO &&
            (*OGG(i)).padre == cont && ((*OGG(i)).stile & EX_VISIBLE) &&
            (scelto == 0 || (*OGG(i)).z >= zmax)) {
            scelto = (ExWindow)(i + 1);
            zmax   = (*OGG(i)).z;
        }
    return scelto;
}

/* Il figlio piu' in alto che contiene il punto. */
static ExWindow mdi_figlio_in(ExWindow cont, int x, int y)
{
    ExWindow   scelto = 0;
    unsigned int zmax = 0;
    int          i, ox, oy;

    for (i = 0; i < (int)g_ogg_posti; i++) {
        Oggetto *o = &(*OGG(i));

        if (!o->usato || o->classe != CL_MDIFIGLIO || o->padre != cont) continue;
        if (!(o->stile & EX_VISIBLE)) continue;

        origine(o, &ox, &oy);
        if (x < ox + o->x || x >= ox + o->x + o->w) continue;
        if (y < oy + o->y || y >= oy + o->y + o->h) continue;

        if (scelto == 0 || o->z >= zmax) {
            scelto = (ExWindow)(i + 1);
            zmax   = o->z;
        }
    }
    return scelto;
}

/* ! IL CONTENITORE SI CERCA RISALENDO, e non si tiene in una variabile: un
 * programma puo' averne piu' d'uno — due pannelli affiancati, ognuno con le
 * sue finestre — e una variabile sola sarebbe il limite piu' stupido da
 * scoprire il giorno che serve il secondo. */
static ExWindow mdi_contenitore_in(ExWindow f, int x, int y)
{
    int i, ox, oy;

    for (i = 0; i < (int)g_ogg_posti; i++) {
        Oggetto *o = &(*OGG(i));

        if (!o->usato || o->classe != CL_MDI) continue;
        if (radice((ExWindow)(i + 1)) != ogg(f)) continue;
        if (!(o->stile & EX_VISIBLE)) continue;

        origine(o, &ox, &oy);
        if (x >= ox + o->x && x < ox + o->x + o->w &&
            y >= oy + o->y && y < oy + o->y + o->h)
            return (ExWindow)(i + 1);
    }
    return 0;
}

/* La finestra MDI che contiene questo oggetto, se ce n'e' una. */
static ExWindow mdi_di(ExWindow c)
{
    Oggetto *o = ogg(c);

    while (o) {
        if (o->classe == CL_MDIFIGLIO) return (ExWindow)(o->maniglia);
        if (!o->padre) break;
        o = ogg(o->padre);
    }
    return 0;
}

/* =============================================================================
 * LA CATENA DEGLI STATI, E LA TAVOLOZZA
 *
 * ! COLORARE UNA RIGA VUOL DIRE SAPERE COME E' FINITA QUELLA PRIMA. Un
 * commento a blocco aperto alla riga 10 tinge anche la 11 e la 12, e chi
 * disegna la 900 non ha modo di indovinarlo guardandola. Percio' si tiene lo
 * stato di fine riga — un byte, quello che il coloritore rende — e si ricalcola
 * solo la parte che serve.
 *
 * ! DA DOVE, LO DICE area_tocca(): quando si scrive nella riga 40, la catena
 * vale fino alla 40 e non oltre. Scendendo a video si allunga, e il conto
 * scorre in avanti una riga per volta. Ricalcolare tutto a ogni ridisegno
 * vorrebbe dire tremila chiamate al coloritore per ogni tasto premuto.
 * ============================================================================= */
static void area_stati(Area *A, unsigned int fino)
{
    unsigned char *ruoli = ruoli_buf(A->col_max);
    unsigned int  i;

    if (!A->colora || !A->stato || !ruoli) return;
    if (fino >= A->n) fino = A->n ? A->n - 1 : 0;

    for (i = A->stati_validi; i <= fino && i < A->n; i++) {
        unsigned int st = (i == 0) ? 0u : A->stato[i - 1];

        A->stato[i] = (unsigned char)A->colora(A->colora_dato,
                                               area_riga(A, i), ruoli, st);
    }
    if (i > A->stati_validi) A->stati_validi = i;
}

/* Lo stato con cui COMINCIA la riga r. */
static unsigned int area_stato_di(Area *A, unsigned int r)
{
    if (!A->colora || !A->stato || r == 0) return 0;
    if (r > A->stati_validi) return 0;      /* catena corta: si riparte da zero */
    return A->stato[r - 1];
}

/* =============================================================================
 * ! I RUOLI SONO RUOLI, I COLORI STANNO QUI, e in un punto solo. Chi colora
 * dice «questa e' una chiave», non «questa e' blu»: cosi' due editor diversi
 * non colorano le chiavi di due blu diversi, e il giorno che si vorranno i temi
 * questa tabella e' l'unica cosa da cambiare.
 * ============================================================================= */
static unsigned int ruolo_colore(unsigned int ruolo)
{
    switch (ruolo) {
    case EX_CODE_VARIABLE:  return 0x00000060u;   /* blu notte */
    case EX_CODE_OPERATOR:  return 0x00A00050u;   /* porpora */
    case EX_CODE_TAG:       return 0x00800000u;   /* marrone */
    case EX_CODE_ATTRIBUTE: return 0x00B03000u;   /* ruggine */
    case EX_CODE_CONSTANT:  return 0x00006000u;   /* verde bosco */
    case EX_CODE_KEYWORD:   return 0x000000C0u;   /* blu */
    case EX_CODE_TYPE:     return 0x00007070u;   /* verde-azzurro */
    case EX_CODE_STRING:  return 0x00A00000u;   /* rosso scuro */
    case EX_CODE_NUMBER:   return 0x00C05000u;   /* arancio scuro */
    case EX_CODE_COMMENT: return 0x00008000u;   /* verde */
    case EX_CODE_PREPROC:  return 0x00808000u;   /* oliva */
    case EX_CODE_FUNCTION: return 0x00600060u;   /* viola */
    case EX_CODE_SYMBOL:  return 0x00404040u;   /* grigio scuro */
    default:              return EX_BLACK;
    }
}

/* =============================================================================
 * I PEZZI DI DISEGNO CHE NON SONO RETTANGOLI
 *
 * ! IL TOOLKIT SA RIEMPIRE RETTANGOLI, E BASTA. Un radio e' un cerchio e una
 * freccia e' un triangolo: si fanno una riga per volta, che e' come si sono
 * sempre fatti quando l'unica primitiva era il rettangolo. Costano una decina
 * di ex_fill_rect l'uno e si disegnano quando qualcosa cambia, non a ogni giro.
 * ============================================================================= */
static void disco(ExWindow f, int cx, int cy, int r, unsigned int col)
{
    int dy;

    for (dy = -r; dy <= r; dy++) {
        int w = -1, dx;

        for (dx = 0; dx <= r; dx++)
            if (dx * dx + dy * dy <= r * r) w = dx;
        if (w >= 0) ex_fill_rect(f, cx - w, cy + dy, 2 * w + 1, 1, col);
    }
}

/* Un triangolo pieno dentro un quadrato di lato `lato`. verso: 0 su, 1 giu',
 * 2 sinistra, 3 destra. */
static void triangolino(ExWindow f, int x, int y, int lato, int verso,
                        unsigned int col)
{
    int n = lato / 2, i;

    if (n < 2) n = 2;
    for (i = 0; i < n; i++) {
        int lun = 2 * i + 1;                    /* la riga i-esima dalla punta */
        int off = (lato - lun) / 2;
        int p   = (lato - n) / 2 + i;

        switch (verso) {
        case 0: ex_fill_rect(f, x + off, y + p, lun, 1, col); break;
        case 1: ex_fill_rect(f, x + off, y + lato - 1 - p, lun, 1, col); break;
        case 2: ex_fill_rect(f, x + p, y + off, 1, lun, col); break;
        default: ex_fill_rect(f, x + lato - 1 - p, y + off, 1, lun, col); break;
        }
    }
}

/* =============================================================================
 * LA BARRA DI SCORRIMENTO — CL_SCORRI
 *
 * ! L'ORIENTAMENTO LO DICE LA FORMA, non un bit di stile. Una barra piu' larga
 * che alta e' orizzontale; una piu' alta che larga e' verticale. Un bit in piu'
 * vorrebbe dire poterlo mettere in disaccordo con la misura — una barra
 * dichiarata verticale e disegnata larga 200 e alta 16 — e allora bisogna
 * decidere chi dei due ha ragione. Cosi' la domanda non esiste.
 *
 * ! IL MODELLO E' massimo + pagina, come ovunque: `valore` va da 0 a `massimo`,
 * e `pagina` e' quanto se ne vede in una volta. Serve a due cose diverse e
 * tutt'e due visibili: la lunghezza del cursore — che dice a colpo d'occhio
 * quanto e' lungo il documento — e di quanto si salta cliccando nella gola.
 * Con la sola coppia minimo/massimo il cursore sarebbe sempre della stessa
 * misura, e una barra cosi' non dice piu' niente.
 *
 * ! LA GEOMETRIA LA CALCOLA UNA FUNZIONE SOLA, e la usano il disegno E il clic.
 * Due copie della stessa aritmetica vogliono dire un cursore che si disegna in
 * un posto e si prende in un altro: si trascina e salta, e il difetto sembra
 * del mouse.
 * ============================================================================= */
static int scorri_geo(const Oggetto *o, int *spess, int *gola,
                      int *cur_p, int *cur_l)
{
    int oriz = (o->w > o->h);
    int sp   = oriz ? o->h : o->w;
    int tot  = (oriz ? o->w : o->h) - 2 * sp;
    unsigned int ampiezza = o->massimo + o->pagina;
    int cl, cp;

    if (sp < 4)  sp = 4;
    if (tot < 8) tot = 8;

    cl = (ampiezza > 0) ? (int)((unsigned int)tot * o->pagina / ampiezza) : tot;
    if (cl < 8)   cl = 8;
    if (cl > tot) cl = tot;

    cp = (o->massimo > 0)
       ? (int)((unsigned int)(tot - cl) * o->valore / o->massimo) : 0;

    *spess = sp; *gola = tot; *cur_p = cp; *cur_l = cl;
    return oriz;
}

/* Il valore nuovo quando il cursore viene trascinato fino a `pos` — che e' la
 * posizione del PUNTO PRESO dentro la gola, non l'inizio del cursore. */
static void scorri_trascina(Oggetto *o, int pos, int presa)
{
    int spess, gola, cp, cl;
    int libero, nuovo;

    scorri_geo(o, &spess, &gola, &cp, &cl);
    libero = gola - cl;
    if (libero <= 0 || o->massimo == 0) { o->valore = 0; return; }

    nuovo = pos - presa;
    if (nuovo < 0) nuovo = 0;
    if (nuovo > libero) nuovo = libero;

    o->valore = (unsigned int)((long)nuovo * (long)o->massimo / libero);
}

static void scorri_muovi(Oggetto *o, int quanto)
{
    long v = (long)o->valore + quanto;

    if (v < 0) v = 0;
    if (v > (long)o->massimo) v = (long)o->massimo;
    o->valore = (unsigned int)v;
}

/* =============================================================================
 * ! IL RADIO SPEGNE I FRATELLI, E I FRATELLI SONO QUELLI CON LO STESSO PADRE.
 *
 * Non serve un «gruppo» dichiarato: chi mette due gruppi di radio nella stessa
 * finestra li mette dentro due riquadri — che e' come si disegnano da sempre,
 * perche' un gruppo di scelte senza una cornice intorno non si legge come un
 * gruppo. E il riquadro E' gia' il padre, perche' i controlli dentro un
 * riquadro hanno il riquadro per padre. La regola visiva e la regola logica
 * sono la stessa cosa, e non possono andare in disaccordo.
 *
 * ! E UN RADIO NON SI SPEGNE CLICCANDOLO. Una spunta si', perche' e' una
 * domanda a cui si puo' rispondere di no; un radio e' «quale dei tre», e non
 * poter rispondere nessuno dei tre e' uno stato che nessuno ha chiesto. Si
 * spegne accendendone un altro, o da programma con ex_set_checked.
 * ============================================================================= */
static void spunta_scatta(Oggetto *o)
{
    if (o->classe == CL_SPUNTA) {
        o->valore = o->valore ? 0u : 1u;
        return;
    }

    {
        int i;

        for (i = 0; i < (int)g_ogg_posti; i++)
            if ((*OGG(i)).usato && (*OGG(i)).classe == CL_RADIO &&
                (*OGG(i)).padre == o->padre)
                (*OGG(i)).valore = 0;
    }
    o->valore = 1;
}

/* Il clic su una barra. Rende 1 se il dito si e' posato SUL CURSORE — e allora
 * comincia un trascinamento, e `presa` dice a che punto del cursore — 0 se ha
 * gia' fatto tutto quel che c'era da fare (una freccia, un salto di pagina). */
static int scorri_clic(Oggetto *o, int x, int y, int *presa)
{
    int spess, gola, cp, cl, ox, oy;
    int oriz = scorri_geo(o, &spess, &gola, &cp, &cl);
    int p;                                  /* dove ha premuto, lungo la barra */

    origine(o, &ox, &oy);
    p = oriz ? (x - ox - o->x) : (y - oy - o->y);

    if (p < spess)                          { scorri_muovi(o, -1); return 0; }
    if (p >= (oriz ? o->w : o->h) - spess)  { scorri_muovi(o, +1); return 0; }

    p -= spess;                             /* adesso e' dentro la gola */
    if (p < cp)       { scorri_muovi(o, -(int)o->pagina); return 0; }
    if (p >= cp + cl) { scorri_muovi(o, +(int)o->pagina); return 0; }

    *presa = p - cp;
    return 1;
}

/* Quale linguetta sta sotto x. Rende -1 se nessuna. */
static int tab_larg(const Voci *V, unsigned int i)
{
    int w = larg(V->testo[i]) + 16;

    if (V->schede) {
        w += TAB_CHIUDI_W;
        if (w > TAB_LARG_MAX) w = TAB_LARG_MAX;
    }
    return w;
}

/* Servono le frecce? Solo alle schede, e solo se non ci stanno tutte. */
static int tab_frecce(const Oggetto *o, const Voci *V)
{
    unsigned int i;
    int          tot = 0;

    if (!V->schede) return 0;
    for (i = 0; i < V->n; i++) tot += tab_larg(V, i);
    return tot > o->w;
}

/* ! LA SCHEDA SCELTA SI VEDE SEMPRE: si sposta `primo` finche' ci sta. Una
 * scheda aperta con Ctrl+T o scelta con Ctrl+Tab fuori dalla vista sarebbe
 * una scelta che non si vede. */
static void tab_mostra_scelta(const Oggetto *o, Voci *V)
{
    int spazio = o->w - (tab_frecce(o, V) ? 2 * TAB_FRECCIA_W : 0);

    if (!V->schede || V->n == 0) { V->primo = 0; return; }
    if (V->primo >= V->n) V->primo = V->n - 1;
    if (V->primo > V->sel) V->primo = V->sel;
    while (V->primo < V->sel) {
        unsigned int i;
        int          w = 0;
        for (i = V->primo; i <= V->sel; i++) w += tab_larg(V, i);
        if (w <= spazio) break;
        V->primo++;
    }
}

/* Dove cade x: 0 niente, 1 una linguetta, 2 la sua X, 3 la freccia a
 * sinistra, 4 quella a destra. *k riceve l'indice della linguetta. */
static int tab_zona(const Oggetto *o, int x, int *k)
{
    Voci        *V = voci_di(o);
    int          ox, oy, px, fine;
    unsigned int i;

    *k = -1;
    if (!V) return 0;
    origine((Oggetto *)o, &ox, &oy);
    px   = ox + o->x;
    fine = px + o->w;
    if (tab_frecce(o, V)) {
        if (x >= fine - 2 * TAB_FRECCIA_W && x < fine - TAB_FRECCIA_W) return 3;
        if (x >= fine - TAB_FRECCIA_W && x < fine) return 4;
        fine -= 2 * TAB_FRECCIA_W;
    }
    for (i = V->schede ? V->primo : 0; i < V->n; i++) {
        int lw = tab_larg(V, i);

        if (px + lw > fine) break;
        if (x >= px && x < px + lw) {
            *k = (int)i;
            if (V->schede && x >= px + lw - TAB_CHIUDI_W - 2) return 2;
            return 1;
        }
        px += lw;
    }
    return 0;
}


/* =============================================================================
 * tab_x_rossa — the close button of a tab (30 September 2026)
 *
 * ! A BUTTON, NOT A LETTER. It was an "x" written in the tab's text colour,
 * and the user asked for something that reads as a button: a small red
 * square with a raised edge and a white cross, as the close buttons of the
 * systems people know. It sits in the same place the click already counts as
 * "close" (tab_zona). A tab that is not the chosen one gets a duller red, so
 * the chosen one still stands out.
 * ============================================================================= */
#define TAB_X_LATO      12

static void tab_x_rossa(ExWindow f, int bx, int by, int scelta)
{
    int k, n = TAB_X_LATO;

    ex_fill_rect(f, bx, by, n, n, scelta ? 0x00D03030 : 0x00B06060);
    ex_draw_raised(f, bx, by, n, n);
    for (k = 0; k < n - 6; k++) {               /* the cross, two pixels thick */
        ex_fill_rect(f, bx + 3 + k, by + 3 + k, 2, 1, EX_WHITE);
        ex_fill_rect(f, bx + n - 5 - k, by + 3 + k, 2, 1, EX_WHITE);
    }
}

/* =============================================================================
 * IL VELO DI UN CONTROLLO SPENTO (7 ottobre 2026, chiesto dall'utente)
 *
 * ex_enable(c, 0) fermava i clic e il fuoco su ogni controllo, ma A VEDERLO lo
 * dicevano in tre: pulsante, spunta e radio, che ingrigiscono la scritta. Una
 * casella di testo o una lista spente erano identiche a quelle accese, e chi
 * usa il programma ci cliccava sopra senza capire perche' non rispondessero.
 *
 * ! UN VELO UGUALE PER TUTTI, STESO DOPO IL DISEGNO, e non un colore diverso
 * dentro il disegno di ciascuna classe: un pixel si' e uno no del grigio della
 * finestra. Quel che il controllo mostra resta leggibile — un controllo spento
 * continua a far vedere i dati che il programma ci mette, ed e' il punto — e
 * sbiadisce quanto basta a dire «adesso no». Una riga qui invece di sedici
 * rami, e la classe che verra' dopo e' gia' coperta.
 *
 * I tre che ingrigiscono da se' non lo prendono: sopra una scritta gia' grigia
 * la cancellerebbe.
 * ============================================================================= */
static void disegna_oggetto_nudo(Oggetto *o);

static void disegna_oggetto(Oggetto *o)
{
    Oggetto      *r;
    unsigned int *riga;
    int ox, oy, x, y, w, h, i, j;

    disegna_oggetto_nudo(o);

    if (!o->usato || !o->padre || !(o->stile & EX_VISIBLE) ||
        !(o->stile & EX_DISABLED)) return;
    if (o->classe == CL_PULSANTE || o->classe == CL_SPUNTA || o->classe == CL_RADIO ||
        o->classe == CL_MENU || o->classe == CL_MDI || o->classe == CL_MDIFIGLIO ||
        o->classe == CL_FINESTRA) return;

    r = radice(o->padre);
    if (!r || !r->pix) return;
    origine(o, &ox, &oy);
    x = ox + o->x; y = oy + o->y; w = o->w; h = o->h;
    if (!ritaglia(r, &x, &y, &w, &h)) return;

    riga = r->pix + (unsigned int)y * r->passo_px + (unsigned int)x;
    for (j = 0; j < h; j++) {
        for (i = (x + y + j) & 1; i < w; i += 2) riga[i] = TC.fondo;
        riga += r->passo_px;
    }
}

static void disegna_oggetto_nudo(Oggetto *o)
{
    int ox, oy, x, y;

    if (!o->usato || !(o->stile & EX_VISIBLE)) return;

    origine(o, &ox, &oy);
    x = ox + o->x;
    y = oy + o->y;

    switch (o->classe) {
    /* =====================================================================
     * ! IL PULSANTE PREMUTO SI SCAMBIA L'OMBRA, non si tinge di grigio scuro.
     *
     * Prima l'unica differenza fra su e giu' era il colore del riempimento, e
     * la si notava solo confrontando due fotografie. Un pulsante sporge
     * perche' ha la LUCE sopra e a sinistra e l'OMBRA sotto e a destra:
     * scambiando i due bordi lo stesso disegno sprofonda, ed e' cio' che
     * l'occhio legge come «l'ho premuto» senza doverci pensare. Le due
     * funzioni c'erano gia' — ex_draw_raised e ex_draw_sunken, che chiamano lo stesso
     * bordo3d con i colori invertiti — e non le usava nessuno qui.
     *
     * ! E LA SCRITTA SI SPOSTA DI UN PIXEL IN GIU' E A DESTRA. Sembra un
     * dettaglio ed e' meta' dell'effetto: senza, il rilievo cambia ma cio' che
     * c'e' scritto sopra resta inchiodato, e il pulsante sembra un riquadro
     * che cambia colore invece di una cosa che si muove.
     *
     * ! IL BORDO NERO RESTA FUORI, e il rilievo sta dentro di lui. E' l'ordine
     * che tiene i pulsanti riconoscibili accanto agli altri controlli, che il
     * riquadro nero ce l'hanno anche loro.
     * ===================================================================== */
    case CL_PULSANTE: {
        int dx = o->premuto ? 1 : 0;
        int lato = (int)o->icona_lato;
        int tx;
        unsigned int ct = EX_BLACK, sotto = TC.fondo;

        /* (0.026) the face is the theme's: the engine swaps the relief when
         * pressed, as the old code here did, and shows the focus (dotted, in
         * the classic theme) where the blue frame was */
        {
            ExTela       t;
            Oggetto     *rd = radice(o->padre);
            unsigned int st = 0;

            if (o->premuto)                                     st |= EXT_PREMUTO;
            if (o->sopra)                                       st |= EXT_SOPRA;
            if (o->stile & EX_DISABLED)                         st |= EXT_SPENTO;
            if (rd && rd->fuoco == (ExWindow)(o->maniglia) && o->w > 10 && o->h > 10)
                st |= EXT_FUOCO;
            if (tela_di(o->padre, &t))
                ct = ext_pulsante_fondo(&t, g_tema, x, y, o->w, o->h, st);
            sotto = o->premuto ? ext_mescola(TC.puls_giu_a, TC.puls_giu_b, 128)
                               : ext_mescola(TC.puls_a, TC.puls_b, 128);
        }

        /* ! CON L'ICONA LA SCRITTA NON E' PIU' IN MEZZO AL PULSANTE, E' IN
         * MEZZO A QUEL CHE RESTA. Centrare il testo sul pulsante intero e
         * lasciare l'icona a sinistra le fa sovrapporre sui pulsanti stretti,
         * e su quelli larghi lascia l'icona sola in un angolo: il gruppo
         * icona + testo si centra insieme, come fa una voce di menu di
         * qualunque sistema. */
        if (o->icona) {
            int tot = lato + 6 + larg(o->titolo);
            int ix  = x + dx + (o->w - tot) / 2;

            if (ix < x + dx + 3) ix = x + dx + 3;
            ex_icon_draw(o->padre, (ExIcon)o->icona, ix,
                             y + dx + ((int)o->h - lato) / 2,
                             (unsigned int)lato, sotto);
            tx = ix + lato + 6;
        } else {
            tx = x + dx + ((int)o->w - larg(o->titolo)) / 2;
        }

        ex_draw_text(o->padre, tx, y + dx + ((int)o->h - 16) / 2, o->titolo, ct);

        /* ! THE FOCUS IS SHOWN (27 September 2026). A button with the focus
         * looked like any other, so nobody could see which one Enter would
         * press — in a dialog whose default is «Annulla» by contract, that
         * is the one thing to see. Since 0.026 the theme draws it (EXT_FUOCO
         * above). */
        break;
    }

    /* =====================================================================
     * ! L'IMMAGINE E' UN CONTROLLO CHE NON FA NIENTE, ED E' IL SUO MESTIERE.
     * Non prende il fuoco, non risponde ai tasti, non manda comandi: sta li' e
     * si fa guardare. Serve all'ornamento - un logo in un angolo, una figura
     * accanto a un testo - e prima si faceva con un'etichetta dal testo vuoto
     * e un'icona addosso: funzionava, ed era un trucco che si spiegava ogni
     * volta.
     *
     * ! SI DISEGNA QUADRATA E CENTRATA. Le icone sono quadrate, il riquadro che
     * l'utente tira no: allargare l'immagine al rettangolo vorrebbe dire
     * deformarla, e un'icona deformata si nota subito. Si prende il lato piu'
     * corto e la si mette in mezzo.
     * ================================================================= */
    /* =====================================================================
     * THE MENU ITEM (0.029, voce 122, the user: "il pulsante con l'icona
     * cliccabile lato sinistro mentre il testo con la descrizione a destra
     * fuori dal pulsante, i gruppi ... un triangolino a destra").
     * A square button with the icon on the left, the name beside it on the
     * row's own background, a triangle at the end with EX_SUBMENU. The whole
     * row is the target and lights up as a menu does (under the pointer,
     * pressed, or chosen with the keys = focus): one look in every theme.
     * Without an icon there is no square, only the name.
     * ===================================================================== */
    case CL_VOCEMENU: {
        Oggetto     *rd  = radice(o->padre);
        int          spazio = 0;    /* an icon somewhere in this menu: names line up */
        int          fuoco = rd && rd->fuoco == (ExWindow)(o->maniglia);
        /* ! ONE LIT ROW (0.041): the pointer's row, unless the keys have
         * chosen another row of this menu - then that one. Both lit was what
         * pm's Start menu showed after an arrow with the pointer still on a
         * row. */
        Oggetto     *alt  = rd && rd->fuoco && !fuoco ? ogg(rd->fuoco) : 0;
        int          sopra = o->sopra && !(alt && alt->classe == CL_VOCEMENU);
        int          luce = !(o->stile & EX_DISABLED) && (o->premuto || sopra || fuoco);
        unsigned int ct   = luce ? TC.menu_sopra_testo : TC.testo;
        int          tx   = x + 6;

        ex_fill_rect(o->padre, x, y, o->w, o->h, luce ? TC.menu_sopra : TC.fondo);
        if (!o->icona) {
            unsigned int k;

            for (k = 0; k < g_ogg_posti && !spazio; k++)
                if ((*OGG(k)).usato && (*OGG(k)).classe == CL_VOCEMENU &&
                    (*OGG(k)).padre == o->padre && (*OGG(k)).icona) spazio = 1;
            if (spazio) tx = x + (int)o->h + 8;
        }
        if (o->icona) {
            int          q    = (int)o->h;
            int          lato = (int)o->icona_lato;
            int          dx   = o->premuto ? 1 : 0;
            unsigned int st   = 0, sotto;
            ExTela       t;

            if (o->premuto)              st |= EXT_PREMUTO;
            if (o->sopra)                st |= EXT_SOPRA;
            if (o->stile & EX_DISABLED)  st |= EXT_SPENTO;
            if (tela_di(o->padre, &t)) (void)ext_pulsante_fondo(&t, g_tema, x, y, q, q, st);
            sotto = o->premuto ? ext_mescola(TC.puls_giu_a, TC.puls_giu_b, 128)
                               : ext_mescola(TC.puls_a, TC.puls_b, 128);
            if (lato > q - 6) lato = q - 6;
            if (lato > 0)
                ex_icon_draw(o->padre, (ExIcon)o->icona, x + dx + (q - lato) / 2,
                             y + dx + (q - lato) / 2, (unsigned int)lato, sotto);
            tx = x + q + 8;
        }
        ex_draw_text(o->padre, tx, y + ((int)o->h - 16) / 2, o->titolo, ct);
        if (o->stile & EX_SUBMENU)
            triangolino(o->padre, x + (int)o->w - 14, y + ((int)o->h - 8) / 2, 8, 3, ct);
        break;
    }

    case CL_IMMAGINE: {
        /* ! QUI IL LATO E' QUELLO DEL RIQUADRO, NON QUELLO DI ex_set_icon.
         * Su un pulsante l'icona sta ACCANTO alla scritta e la sua misura e'
         * una scelta; qui l'icona E' il controllo, e la misura e' quella che
         * l'utente ha tirato. Percio' `icona_lato` resta scritto e non si usa:
         * chi passa un numero a ex_set_icon su un'immagine non sbaglia, gli
         * si risponde semplicemente col riquadro. */
        int lato = o->w < o->h ? (int)o->w : (int)o->h;

        ex_fill_rect(o->padre, x, y, o->w, o->h, TC.fondo);
        if (o->icona && lato > 0)
            ex_icon_draw(o->padre, (ExIcon)o->icona,
                             x + ((int)o->w - lato) / 2,
                             y + ((int)o->h - lato) / 2,
                             (unsigned int)lato, TC.fondo);
        break;
    }

    case CL_ETICHETTA:
        /* Su un'etichetta l'icona sta a sinistra e il testo la segue: non c'e'
         * niente da centrare, un'etichetta comincia dove comincia. */
        if (o->icona) {
            int lato = (int)o->icona_lato;

            ex_icon_draw(o->padre, (ExIcon)o->icona, x,
                             y + ((int)o->h - lato) / 2,
                             (unsigned int)lato, TC.fondo);
            etichetta_testo(o, x + lato + 6, y, o->w - lato - 6);
        } else {
            etichetta_testo(o, x, y, o->w);
        }
        break;

    case CL_TESTO: {
        Oggetto     *r = radice(o->padre);
        /* ! THE WINDOW OF TEXT FOLLOWS THE CARET, as the old comment here
         * asked for «the day the caret can move»: that day is 24 September
         * 2026. What does not fit is not drawn (ex_draw_text cuts nothing, and
         * the letters would land on the control beside). */
        const char  *t = o->titolo;
        unsigned int n = (unsigned int)strlen(t), cur, vis, a = 0, b = 0;
        int          dentro = o->w - 6;      /* i 3 pixel di bordo, due volte */
        static char        *maschera = 0, *buf = 0;
        static unsigned int maschera_posti = 0, buf_posti = 0;

        /* EX_PASSWORD: everything below draws and measures asterisks, one per
         * letter, so the caret and the selection fall in the same places */
        if (!buf_cresci(&buf, &buf_posti, n + 1)) break;
        if (o->stile & EX_PASSWORD) {
            if (!buf_cresci(&maschera, &maschera_posti, n + 1)) break;
            memset(maschera, '*', n);
            maschera[n] = '\0';
            t = maschera;
        }
        int          fuoco = (r && r->fuoco == (ExWindow)(o->maniglia));
        int          sel;
        int          ty = y + (o->h - 16) / 2;

        cur = o->cursore > n ? n : o->cursore;
        if (o->vista > cur) o->vista = cur;
        /* whole characters: a byte at a time would cut a UTF-8 letter */
        while (o->vista < cur && larg_n(t + o->vista, cur - o->vista) > dentro)
            o->vista = u8_dopo(t, o->vista);
        /* how many letters from vista fit */
        vis = 0;
        while (o->vista + vis < n) {
            unsigned int dopo = u8_dopo(t, o->vista + vis) - o->vista;

            if (larg_n(t + o->vista, dopo) > dentro) break;
            vis = dopo;
        }

        /* (0.026) the theme's field: sunken in two rings in the classic */
        {
            ExTela tt;

            if (tela_di(o->padre, &tt))
                ext_campo(&tt, g_tema, x, y, o->w, o->h,
                          (o->stile & EX_DISABLED) ? EXT_SPENTO : 0);
        }
        /* ! IL BORDO DICE CHI HA I TASTI. Senza, chi guarda non sa dove
         * andra' a finire quello che batte — e Tab sembra non fare niente.
         * (0.026) inside the theme's relief, in the accent colour */
        if (fuoco) ex_draw_rect(o->padre, x + 2, y + 2, o->w - 4, o->h - 4, TC.accento);

        memcpy(buf, t + o->vista, vis);
        buf[vis] = '\0';
        ex_draw_text(o->padre, x + 3, ty, buf, TC.campo_testo);

        sel = fuoco && casella_sel(o, &a, &b);
        if (sel) {
            unsigned int da = a < o->vista ? o->vista : a;
            unsigned int al = b > o->vista + vis ? o->vista + vis : b;

            if (al > da) {
                int sx = larg_n(t + o->vista, da - o->vista);
                int sw = larg_n(t + da, al - da);

                ex_fill_rect(o->padre, x + 3 + sx, y + 3, sw, o->h - 6, TC.accento);
                memcpy(buf, t + da, al - da);
                buf[al - da] = '\0';
                ex_draw_text(o->padre, x + 3 + sx, ty, buf, TC.accento_testo);
            }
        }
        /* ! (0.043) THE CARET: 2 pixels and off the focus border, blinking.
         * It was 1 pixel at x + 3, glued to the accent ring at x + 2: in an
         * empty box - the login window as it appears - the two were one
         * thick line and nobody saw a cursor until the first letter (the
         * user, 5 December 2026). Only while the window has the keyboard. */
        if (fuoco && !(r && r->senza_fuoco)) {
            int cx = x + 3 + larg_n(t + o->vista, cur - o->vista);

            if ((ExWindow)(o->maniglia) != g_lamp_h || cur != g_lamp_cur || n != g_lamp_n) {
                g_lamp_h = (ExWindow)(o->maniglia);   /* moved or typed: lit again */
                g_lamp_cur = cur;
                g_lamp_n = n;
                g_lamp_spento = 0;
                g_lamp_t = uptime_ms();
            }
            if (cx < x + 4) cx = x + 4;
            if (cx > x + o->w - 5) cx = x + o->w - 5;
            if (!g_lamp_spento)
                ex_fill_rect(o->padre, cx, y + 4, 2, o->h - 8, TC.campo_testo);
        }
        break;
    }

    /* Un riquadro e' un solco, non un rettangolo: una riga che rientra e una
     * che sporge subito dopo, come una cucitura nel pannello. */
    case CL_RIQUADRO:
        bordo3d(o->padre, x, y + 8, o->w, o->h - 8, TC.ombra2, TC.luce);
        bordo3d(o->padre, x + 1, y + 9, o->w - 2, o->h - 10, TC.luce, TC.ombra2);
        if (o->titolo[0]) {
            ex_fill_rect(o->padre, x + 6, y + 8,
                      larg(o->titolo) + 6, 2, TC.fondo);
            ex_draw_text(o->padre, x + 9, y, o->titolo, TC.testo);
        }
        break;

    case CL_SEPARATORE:
        ex_fill_rect(o->padre, x, y, o->w, 1, TC.ombra2);
        ex_fill_rect(o->padre, x, y + 1, o->w, 1, TC.luce);
        break;

    case CL_AREA: {
        Area *A = area_di(o);
        Oggetto *r = radice(o->padre);
        unsigned int k;
        int col_fuoco;
        int gx = 0;             /* (voce 176) the line numbers' strip */

        ex_fill_rect(o->padre, x, y, o->w, o->h, EX_WHITE);
        col_fuoco = (r && r->fuoco == (ExWindow)(o->maniglia));
        ex_draw_sunken(o->padre, x, y, o->w, o->h);
        if (col_fuoco) ex_draw_rect(o->padre, x + 1, y + 1,
                                           o->w - 2, o->h - 2, EX_BLUE);
        if (!A) break;

        {
            unsigned int sy1 = 0, sx1 = 0, sy2 = 0, sx2 = 0;
            int c_e_sel = area_sel_ordina(A, &sy1, &sx1, &sy2, &sx2);
            /* (voce 176) the numbers' strip: the text starts after it, and
             * the columns follow its width (999 -> 1000 lines: one digit more) */
            gx = area_margine(A);
            area_colonne(A, o->w);
            if (gx) {
                ex_fill_rect(o->padre, x + 2, y + 2, gx - 4, o->h - 4 - AREA_BARRA, TC.fondo_alt);
                ex_fill_rect(o->padre, x + 2 + gx - 4, y + 2, 1, o->h - 4 - AREA_BARRA, TC.ombra);
                for (k = 0; k < A->righe && A->top + k < A->n; k++) {
                    char nr[16];
                    int  l = snprintf(nr, sizeof(nr), "%u", A->top + k + 1);

                    ex_draw_text(o->padre, x + 2 + gx - 8 - l * AREA_CAR_W,
                                 y + 2 + (int)k * AREA_RIGA_H, nr,
                                 A->top + k == A->cy ? TC.testo : TC.ombra);
                }
            }

            /* Prima di disegnare, la catena dei colori deve arrivare fin dove
             * si guarda: vedi area_stati(). */
            area_stati(A, A->top + A->righe);

            /* ! THE SCREEN SHOWS COLUMNS, THE TEXT HOLDS BYTES (exwin.so
             * 0.021): with UTF-8 one column can be up to four bytes. For
             * each column on screen, `vb` is where its letter starts in the
             * line and `vo` where it starts in `vis`; the colours (ruoli) are
             * by byte, the selection and the caret by byte, the drawing by
             * column. The buffers grow with the widest area shown. */
            static char         *vis = 0, *pezzo = 0;
            static unsigned int  vis_posti = 0, pezzo_posti = 0;
            static unsigned int *vb = 0, *vo = 0;
            static unsigned int  v_posti = 0;

            if (A->cols + 1 > v_posti) {
                unsigned int  n2 = A->cols + 1;
                unsigned int *b2 = (unsigned int *)realloc(vb, n2 * sizeof(unsigned int));
                unsigned int *o2 = b2 ? (unsigned int *)realloc(vo, n2 * sizeof(unsigned int)) : 0;

                if (b2) vb = b2;
                if (o2) { vo = o2; v_posti = n2; }
            }
            if (A->cols + 1 > v_posti ||
                !buf_cresci(&vis, &vis_posti, 4 * A->cols + 1) ||
                !buf_cresci(&pezzo, &pezzo_posti, 4 * A->cols + 1)) {
                area_barre_disegna(o, A, x, y);
                break;
            }

            for (k = 0; k < A->righe && A->top + k < A->n; k++) {
                unsigned int riga = A->top + k;
                const char  *src = area_riga(A, riga);
                unsigned int l   = (unsigned int)strlen(src);
                unsigned char *ruoli = ruoli_buf(A->col_max);
                unsigned int  c, b, nv = 0;
                int          ry = y + 2 + (int)k * AREA_RIGA_H;
                int          da = -1, a = -1;   /* la parte scelta, in colonne */

                b = area_vbyte(A, src, A->left);
                /* ! IL TAB RESTA UN TAB NEL TESTO e sullo schermo e' fatto di
                 * spazi fino alla prossima tabulazione (uno solo con tab 0 o
                 * 1, come prima). Ogni colonna di quegli spazi punta allo
                 * stesso byte: cursore, clic e lunghezza contano allo stesso
                 * modo perche' passano tutti da area_vcol / area_vbyte. */
                {
                    unsigned int vc = area_vcol(A, src, b);

                    c = 0;
                    while (c < A->cols && b < l) {
                        unsigned int dopo = u8_dopo(src, b);

                        if (src[b] == '\t') {
                            unsigned int fine = A->tab > 1 ? (vc / A->tab + 1) * A->tab : vc + 1;

                            for (; vc < fine && c < A->cols; vc++) {
                                if (vc < A->left) continue;
                                vb[c] = b; vo[c] = nv; vis[nv++] = ' '; c++;
                            }
                        } else {
                            vb[c] = b; vo[c] = nv;
                            while (b < dopo) vis[nv++] = src[b++];
                            c++; vc++;
                        }
                        b = dopo;
                    }
                }
                vb[c] = b;
                vo[c] = nv;
                vis[nv] = '\0';

                /* ! IL COLORITORE VEDE LA RIGA INTERA, non il pezzo visibile:
                 * una stringa aperta prima del bordo sinistro colora anche cio'
                 * che si vede, e dandogli mezza riga direbbe il falso proprio
                 * quando si scorre in orizzontale. */
                if (!ruoli) continue;
                memset(ruoli, EX_CODE_NORMAL, A->col_max);
                if (A->colora)
                    A->colora(A->colora_dato, src, ruoli, area_stato_di(A, riga));

                /* ! LA SELEZIONE E' UN FONDO, e le righe di mezzo si tingono
                 * FINO AL BORDO — anche dove non c'e' testo. E' cosi' che si
                 * vede che il fine-riga fa parte di cio' che si e' preso: una
                 * selezione che si fermasse all'ultima lettera farebbe credere
                 * che il ritorno a capo resti fuori, e incollando salterebbe
                 * fuori lo stesso. */
                if (c_e_sel && riga >= sy1 && riga <= sy2) {
                    unsigned int d  = (riga == sy1) ? area_vcol(A, src, sx1) : 0;
                    unsigned int e_ = (riga == sy2) ? area_vcol(A, src, sx2) : A->left + A->cols;

                    if (d < A->left) d = A->left;
                    if (e_ > A->left + A->cols) e_ = A->left + A->cols;
                    if (e_ > d) {
                        da = (int)(d - A->left);
                        a  = (int)(e_ - A->left);
                        ex_fill_rect(o->padre, x + 2 + gx + da * AREA_CAR_W, ry - 1,
                                  (a - da) * AREA_CAR_W, AREA_RIGA_H, EX_BLUE);
                    }
                }

                if (!vis[0]) continue;

                /* =========================================================
                 * ! SI DISEGNA A TRATTI DELLO STESSO COLORE, e i tre pezzi di
                 * prima — prima, dentro e dopo la selezione — sono un caso
                 * particolare di questo: senza coloritore i tratti sono
                 * esattamente quei tre. Una riga per carattere costerebbe
                 * duecento chiamate; un tratto per colore ne costa quante sono
                 * le parole. Each stretch starts at its own column, so a
                 * letter of another width cannot push the next ones.
                 *
                 * ! E DENTRO LA SELEZIONE IL COLORE NON VALE: li' si scrive in
                 * bianco sul fondo blu, sempre. Un commento verde su fondo blu
                 * non si legge, e la selezione deve restare leggibile — e' il
                 * momento in cui si sta guardando proprio quel testo.
                 * ===================================================== */
                {
                    int lung = (int)c;      /* columns shown on this line */
                    int p = 0;

                    while (p < lung) {
                        int sel_p = (da >= 0 && p >= da && p < a);
                        unsigned int col = sel_p ? EX_WHITE
                                                 : ruolo_colore(ruoli[vb[p]]);
                        int q = p;

                        while (q < lung) {
                            int sel_q = (da >= 0 && q >= da && q < a);
                            unsigned int cq = sel_q ? EX_WHITE
                                                    : ruolo_colore(ruoli[vb[q]]);
                            if (cq != col || sel_q != sel_p) break;
                            q++;
                        }

                        memcpy(pezzo, vis + vo[p], vo[q] - vo[p]);
                        pezzo[vo[q] - vo[p]] = '\0';
                        ex_draw_text(o->padre, x + 2 + gx + p * AREA_CAR_W, ry, pezzo, col);
                        p = q;
                    }
                }
            }
        }

        /* Il cursore: un blocco pieno col carattere ridisegnato sopra in
         * bianco. Una barretta di un pixel su un font 8x16 si perde. */
        if (col_fuoco && A->cy >= A->top && A->cy < A->top + A->righe) {
            const char  *rc  = area_riga(A, A->cy);
            unsigned int col = area_vcol(A, rc, A->cx);

            if (col >= A->left && col < A->left + A->cols) {
                int cx = x + 2 + gx + (int)(col - A->left) * AREA_CAR_W;
                int cy = y + 2 + (int)(A->cy - A->top) * AREA_RIGA_H;
                char sotto[5];
                unsigned int nb = u8_dopo(rc, A->cx) - A->cx;

                ex_fill_rect(o->padre, cx, cy, AREA_CAR_W, AREA_RIGA_H, EX_BLUE);
                memcpy(sotto, rc + A->cx, nb);
                sotto[nb] = '\0';
                if (sotto[0] == '\t') sotto[0] = ' ';
                if (sotto[0]) ex_draw_text(o->padre, cx, cy, sotto, EX_WHITE);
            }
        }
        if (col_fuoco) area_aiuto_disegna(o, A, x, y, gx);   /* (0.048) */
        area_barre_disegna(o, A, x, y);
        break;
    }

    case CL_ALBERO:
        albero_disegna(o, x, y);
        break;
    case CL_GRIGLIA:
        griglia_disegna(o, x, y);
        break;

    case CL_LISTA: {
        Lista *L = lista_di(o);
        Oggetto *r = radice(o->padre);
        unsigned int k;
        int col_fuoco;
        int gutter = 0;         /* lo spazio a sinistra per le icone */

        ex_fill_rect(o->padre, x, y, o->w, o->h, TC.campo);

        /* ! IL BORDO DICE CHI HA I TASTI, come per la casella di testo: senza,
         * chi guarda non sa se le frecce muoveranno questa lista o un'altra.
         * (0.026) one ring of the theme: the rows start at x + 2 */
        col_fuoco = (r && r->fuoco == (ExWindow)(o->maniglia));
        ex_draw_sunken(o->padre, x, y, o->w, o->h);
        if (col_fuoco) ex_draw_rect(o->padre, x + 1, y + 1,
                                           o->w - 2, o->h - 2, TC.accento);
        if (!L) break;
        if (L->vista) {
            lista_celle_disegna(o, L, x, y, col_fuoco);
            if (g_el_attivo && g_el_mosso && g_trascinato == (ExWindow)(o->maniglia))
                elastico_disegna(o, L, x, y);
            lista_barra_disegna(o, L, x, y);
            break;
        }

        /* ! SE UNA RIGA HA UN'ICONA, LO SPAZIO LO LASCIANO TUTTE. Indentare
         * solo quelle che ce l'hanno da' un margine sinistro frastagliato —
         * le scritte ballano di venti pixel da una riga all'altra — e si vede
         * subito che e' un difetto. E si guarda TUTTA la lista, non le sole
         * righe visibili: altrimenti l'indentazione cambierebbe mentre si
         * scorre, che e' peggio ancora. */
        {
            unsigned int i;

            gutter = 0;
            for (i = 0; i < L->n; i++)
                if (L->ic[i]) { gutter = LISTA_ICONA_CAR * LISTA_CAR_W; break; }
        }

        for (k = 0; k < L->righe && L->primo + k < L->n; k++) {
            unsigned int v = L->primo + k;
            int ry = y + 2 + (int)k * LISTA_RIGA_H;

            /* ! LA SCELTA E' UN FONDO, NON UN COLORE DEL TESTO. Su voci di
             * lunghezza diversa un testo colorato non dice dove finisce la
             * riga scelta; un fondo si'. */
            unsigned int fondo = TC.campo;

            if (v == L->sel || (L->multi && v < L->n && L->segni[v])) {
                fondo = col_fuoco ? TC.accento : TC.accento_chiaro;
                ex_fill_rect(o->padre, x + 2, ry - 1,
                             o->w - 4 - (L->n > L->righe ? AREA_BARRA : 0),
                             LISTA_RIGA_H, fondo);
            }
            /* (0.038) where dragged rows would land: lighter than a choice */
            if (g_meta_lista == (ExWindow)(o->maniglia) && v == g_meta_riga) {
                fondo = ext_mescola(TC.accento, TC.campo, 160);
                ex_fill_rect(o->padre, x + 2, ry - 1,
                             o->w - 4 - (L->n > L->righe ? AREA_BARRA : 0),
                             LISTA_RIGA_H, fondo);
            }

            /* ! L'ICONA SI FONDE SUL FONDO DELLA RIGA, non sul bianco della
             * lista: sulla riga scelta il fondo e' blu, e un'icona composta
             * sul bianco ci lascerebbe intorno un alone chiaro — l'alfa dei
             * bordi e' proprio dove si vedrebbe. */
            if (v < L->n && L->ic[v])
                ex_icon_draw(o->padre, L->ic[v], x + 3, ry,
                                 (unsigned int)LISTA_ICONA_LATO, fondo);

            /* ! ONLY WHAT FITS IN THE CONTROL (exwin.so 0.020). With rows cut
             * at 63 bytes the text never reached the right edge; with rows as
             * long as they are it ran out of the list onto the window. It may
             * pass under the scroll bar, which is drawn afterwards. */
            {
                static char        *vis = 0;
                static unsigned int vis_posti = 0;
                const char  *testo = &L->voci[v * L->larg];
                int          spazio = o->w - 4 - gutter;
                unsigned int quanti = spazio > 0 ? (unsigned int)spazio / LISTA_CAR_W : 0;
                unsigned int l = (unsigned int)strlen(testo);

                if (l > quanti) {
                    if (!buf_cresci(&vis, &vis_posti, quanti + 1)) continue;
                    memcpy(vis, testo, quanti);
                    vis[quanti] = '\0';
                    testo = vis;
                }
                ex_draw_text(o->padre, x + 4 + gutter, ry, testo,
                          (v == L->sel || (L->multi && v < L->n && L->segni[v]))
                              ? (col_fuoco ? TC.accento_testo : TC.campo_testo) : TC.campo_testo);
            }
        }
        /* (0.038) the rubber band, over the rows */
        if (g_el_attivo && g_el_mosso && g_trascinato == (ExWindow)(o->maniglia))
            elastico_disegna(o, L, x, y);
        /* Dopo le righe: un testo lungo passa sotto la barra, non sopra. */
        lista_barra_disegna(o, L, x, y);
        break;
    }

    case CL_TERMINALE: {
        Terminale *t = term_di(o);
        unsigned int r, a = 1, b = 0;

        ex_fill_rect(o->padre, x, y, o->w, o->h, EX_BLACK);
        ex_draw_sunken(o->padre, x, y, o->w, o->h);
        if (!t) break;
        if (t->sel == 2) term_sel_ordina(t, &a, &b);

        for (r = 0; r < t->righe; r++)
            term_riga_disegna(o->padre, t, x, y + (int)r * 16, r, a, b);

        /* Il cursore: un blocchetto, non un trattino. Su un fondo nero un
         * trattino sottile a volte non si vede, e un terminale in cui non si
         * sa dove si sta scrivendo non e' un terminale. (0.046) ?25l hides it. */
        if (t->cur_vis)
            ex_fill_rect(o->padre, x + (int)t->cx * 8, y + (int)t->cy * 16 + 14,
                         8, 2, EX_WHITE);
        break;
    }

    case CL_INTESTAZIONE: {
        ExTela t;

        if (tela_di(o->padre, &t)) ext_intestazione(&t, g_tema, x, y, o->w, o->h, "");
        ex_draw_text(o->padre, x + 6, y + (o->h - 16) / 2, o->titolo, TC.titolo);
        break;
    }

    /* =====================================================================
     * ! LA SPUNTA E IL RADIO SONO LO STESSO CONTROLLO CON DUE DISEGNI, e la
     * differenza vera non e' quadrato contro tondo: e' che una spunta e'
     * indipendente e un radio ESCLUDE i suoi fratelli. La forma serve a dirlo
     * prima di premere — quadrato «puoi accenderne quante vuoi», tondo «una
     * sola» — ed e' una convenzione che nessuno ha bisogno di imparare.
     *
     * ! IL RIQUADRO SI RIEMPIE, LA SCRITTA NO. Riempire tutto il controllo
     * vorrebbe dire un fondo grigio piantato sopra qualunque cosa ci sia
     * sotto; il riquadro invece deve cancellare il segno di prima quando si
     * spegne, e quello si riempie sempre. E' la stessa regola dell'etichetta,
     * che il suo sfondo non lo tocca.
     * ================================================================= */
    case CL_SPUNTA: {
        Oggetto *r = radice(o->padre);
        int lato = 13;
        int by   = y + (o->h - lato) / 2;
        int i;

        /* Premuto: il riquadro si fa grigio. E' il «sta succedendo» di una
         * spunta, che non ha un rilievo da scambiare come un pulsante. */
        ex_fill_rect(o->padre, x, by, lato, lato,
                  o->premuto ? TC.fondo : (o->stile & EX_DISABLED) ? TC.campo_spento : TC.campo);
        rilievo_tema(o->padre, x, by, lato, lato, 1);

        if (o->valore) {
            /* Il segno: due tratti, come una V storta (0.026: antialiased) */
            ExTela t;
            unsigned int c = (o->stile & EX_DISABLED) ? TC.testo_spento : TC.campo_testo;

            if (tela_di(o->padre, &t)) {
                ext_linea(&t, x + 3, by + 6, x + 5, by + 9, 2, c);
                ext_linea(&t, x + 5, by + 9, x + 10, by + 3, 2, c);
            }
            (void)i;
        }

        ex_draw_text(o->padre, x + lato + 5, y + (o->h - 16) / 2, o->titolo,
                  (o->stile & EX_DISABLED) ? TC.testo_spento : TC.testo);
        if (r && r->fuoco == (ExWindow)(o->maniglia))
            ex_draw_rect(o->padre, x + lato + 3, y + (o->h - 16) / 2 - 1,
                                larg(o->titolo) + 4, 18, TC.accento);
        break;
    }

    case CL_RADIO: {
        Oggetto *r = radice(o->padre);
        int lato = 13;
        int cx = x + lato / 2;
        int cy = y + o->h / 2;

        /* (0.026) the classic theme's sunken disc, antialiased: dark ring,
         * light lower-right, the field inside */
        {
            ExTela t;
            int    rr = lato / 2;

            if (tela_di(o->padre, &t)) {
                ext_cerchio(&t, cx, cy, rr, TC.ombra2);
                ext_cerchio(&t, cx, cy, rr - 1, TC.ombra);
                ext_cerchio(&t, cx + 1, cy + 1, rr - 2, TC.luce);
                ext_cerchio(&t, cx, cy, rr - 2,
                            o->premuto ? TC.fondo : (o->stile & EX_DISABLED) ? TC.campo_spento : TC.campo);
                if (o->valore) ext_cerchio(&t, cx, cy, 2,
                                           (o->stile & EX_DISABLED) ? TC.testo_spento : TC.campo_testo);
            } else {
                disco(o->padre, cx, cy, rr, TC.ombra2);
            }
        }

        ex_draw_text(o->padre, x + lato + 5, y + (o->h - 16) / 2, o->titolo,
                  (o->stile & EX_DISABLED) ? TC.testo_spento : TC.testo);
        if (r && r->fuoco == (ExWindow)(o->maniglia))
            ex_draw_rect(o->padre, x + lato + 3, y + (o->h - 16) / 2 - 1,
                                larg(o->titolo) + 4, 18, TC.accento);
        break;
    }

    case CL_SCORRI: {
        int spess, gola, cp, cl;
        int oriz = scorri_geo(o, &spess, &gola, &cp, &cl);

        /* La gola rientra, le frecce e il cursore sporgono: e' la regola di
         * sempre — sporge cio' che si preme, rientra cio' in cui sta. */
        ex_fill_rect(o->padre, x, y, o->w, o->h, TC.scorri_fondo);

        if (oriz) {
            tasto_tema(o->padre, x, y, spess, spess, 0);
            triangolino(o->padre, x + 4, y + 4, spess - 8, 2, TC.testo);

            tasto_tema(o->padre, x + o->w - spess, y, spess, spess, 0);
            triangolino(o->padre, x + o->w - spess + 4, y + 4, spess - 8, 3, TC.testo);

            tasto_tema(o->padre, x + spess + cp, y, cl, spess, 0);
        } else {
            tasto_tema(o->padre, x, y, spess, spess, 0);
            triangolino(o->padre, x + 4, y + 4, spess - 8, 0, TC.testo);

            tasto_tema(o->padre, x, y + o->h - spess, spess, spess, 0);
            triangolino(o->padre, x + 4, y + o->h - spess + 4, spess - 8, 1, TC.testo);

            tasto_tema(o->padre, x, y + spess + cp, spess, cl, 0);
        }
        break;
    }

    /* L'elenco a discesa CHIUSO. La tendina la disegna combo_sopra(), dopo
     * tutti gli altri controlli — stessa ragione del menu. */
    case CL_COMBO: {
        Oggetto *r = radice(o->padre);
        Voci    *V = voci_di(o);
        int      bw = 17;

        {
            ExTela tt;

            if (tela_di(o->padre, &tt))
                ext_campo(&tt, g_tema, x, y, o->w, o->h,
                          (o->stile & EX_DISABLED) ? EXT_SPENTO : 0);
        }
        if (r && r->fuoco == (ExWindow)(o->maniglia))
            ex_draw_rect(o->padre, x + 2, y + 2, o->w - 4, o->h - 4, TC.accento);

        if (V && V->sel < V->n)
            testo_puntini(o->padre, x + 4, y + (o->h - 16) / 2, V->testo[V->sel],
                          o->w - bw - 8, TC.campo_testo);

        tasto_tema(o->padre, x + o->w - bw - 2, y + 2, bw, o->h - 4, 0);
        triangolino(o->padre, x + o->w - bw + 2, y + (o->h - 8) / 2, 8, 1, TC.testo);
        break;
    }

    /* =====================================================================
     * ! LA LINGUETTA SCELTA E' PIU' ALTA E NON HA IL FONDO, e sono la stessa
     * cosa detta due volte: piu' alta perche' viene avanti, senza fondo
     * perche' si apre su cio' che sta sotto. Una linguetta scelta disegnata
     * uguale alle altre e colorata diversamente sembra una linguetta
     * disabilitata — l'occhio legge la profondita' prima del colore.
     * ================================================================= */
    case CL_TAB: {
        Voci        *V = voci_di(o);
        unsigned int i;
        int          px = x;

        ex_fill_rect(o->padre, x, y, o->w, o->h, TC.fondo);
        /* La riga di fondo, che la linguetta scelta interrompe. */
        ex_fill_rect(o->padre, x, y + o->h - 1, o->w, 1, TC.ombra);
        if (!V) break;

        {
            int fine = x + o->w, frecce = tab_frecce(o, V);

            if (frecce) fine -= 2 * TAB_FRECCIA_W;
            tab_mostra_scelta(o, V);
            for (i = V->schede ? V->primo : 0; i < V->n; i++) {
                int  lw = tab_larg(V, i);
                int  su = (i == V->sel) ? 0 : 2;
                static char        *t = 0;      /* (voce 175) as long as the title */
                static unsigned int t_posti = 0;

                if (px + lw > fine) break;      /* quel che non ci sta non c'e' */

                ex_fill_rect(o->padre, px, y + su, lw, o->h - su,
                             i == V->sel ? TC.fondo : TC.fondo_alt);
                ex_fill_rect(o->padre, px, y + su, lw, 1, TC.luce);
                ex_fill_rect(o->padre, px, y + su, 1, o->h - su, TC.luce);
                ex_fill_rect(o->padre, px + lw - 1, y + su, 1, o->h - su, TC.ombra);
                if (lw > 3) ex_fill_rect(o->padre, px + lw - 2, y + su + 1, 1, o->h - su - 1, TC.ombra2);
                if (i != V->sel)
                    ex_fill_rect(o->padre, px, y + o->h - 1, lw, 1, TC.ombra);

                /* un titolo troppo lungo si taglia con «~» */
                if (!buf_cresci(&t, &t_posti, (unsigned int)strlen(V->testo[i]) + 1)) break;
                strcpy(t, V->testo[i]);
                if (V->schede) {
                    int spazio = lw - 16 - TAB_CHIUDI_W;
                    size_t l = strlen(t);
                    while (l > 1 && larg(t) > spazio) { t[--l] = '\0'; t[l - 1] = '~'; }
                }
                ex_draw_text(o->padre, px + 8, y + su + (o->h - su - 16) / 2, t, TC.testo);
                if (V->schede)
                    tab_x_rossa(o->padre, px + lw - TAB_CHIUDI_W - 1,
                                y + su + (o->h - su - TAB_X_LATO) / 2, i == V->sel);
                px += lw;
            }
            if (frecce) {
                int fx = x + o->w - 2 * TAB_FRECCIA_W, k;
                for (k = 0; k < 2; k++) {
                    tasto_tema(o->padre, fx + k * TAB_FRECCIA_W, y, TAB_FRECCIA_W, o->h - 1, 0);
                    ex_draw_text(o->padre, fx + k * TAB_FRECCIA_W + 4, y + (o->h - 16) / 2,
                              k ? ">" : "<", TC.testo);
                }
            }
        }
        break;
    }

    /* =====================================================================
     * ! IL FONDO DEL CONTENITORE E' SCURO E RIENTRA, e non e' un vezzo: dice
     * che li' dentro non si disegna e non si clicca — e' il ripiano su cui
     * stanno le finestre. Un contenitore grigio come il pannello non si
     * distinguerebbe dal resto della finestra, e chi guarda non capirebbe
     * perche' una finestra figlia si ferma a quel bordo.
     * ================================================================= */
    case CL_MDI:
        ex_fill_rect(o->padre, x, y, o->w, o->h, MDI_C_FONDO);
        ex_draw_sunken(o->padre, x, y, o->w, o->h);
        break;

    /* =====================================================================
     * ! IL TELAIO E' QUELLO DEL SERVER, con gli stessi numeri e gli stessi
     * colori: barra alta venti, bordo due, il blu dell'attiva e il grigio
     * delle altre, il pulsante di chiusura che sporge col quadratino rosso
     * dentro. Due telai diversi nella stessa scrivania si notano subito, e chi
     * guarda non saprebbe dire perche'.
     *
     * ! E LA BARRA DICE CHI E' ATTIVA, che in un MDI e' l'unica cosa che lo
     * dice: le finestre figlie non si sovrappongono per forza — in un IDE
     * stanno spesso affiancate — quindi «sta davanti» non si vede. Il colore
     * della barra si', anche da lontano.
     * ================================================================= */
    case CL_MDIFIGLIO: {
        ExWindow io = (ExWindow)(o->maniglia);
        int attiva = (mdi_attivo(o->padre) == io);
        int cx, cy, cw, ch;

        mdi_client(o, &cx, &cy, &cw, &ch);

        ex_fill_rect(o->padre, x, y, o->w, o->h, TC.telaio);
        ex_draw_raised(o->padre, x, y, o->w, o->h);
        ex_draw_sunken(o->padre, x + 1, y + 1, o->w - 2, o->h - 2);

        /* (0.026) the bar in the colour of the server's (wserver 0.019):
         * a quarter along the theme's shade, not barra_a, which in the
         * classic theme is the selection colour */
        ex_fill_rect(o->padre, x + MDI_BORDO, y + MDI_BORDO,
                     o->w - 2 * MDI_BORDO, MDI_BARRA_H,
                     attiva ? ext_mescola(TC.barra_a, TC.barra_b, 64) : TC.barra_ina_a);
        ex_draw_raised(o->padre, x + MDI_BORDO, y + MDI_BORDO,
                   o->w - 2 * MDI_BORDO, MDI_BARRA_H);
        ex_draw_text(o->padre, x + MDI_BORDO + 5,
                  y + MDI_BORDO + (MDI_BARRA_H - 16) / 2, o->titolo,
                  attiva ? TC.titolo : TC.titolo_ina);

        if (o->stile & EX_CLOSEBOX) {
            int bl = MDI_BARRA_H - 4;
            int bx = x + o->w - MDI_BORDO - bl - 1;
            int by = y + MDI_BORDO + 2;

            tasto_tema(o->padre, bx, by, bl, bl, 0);
            ex_fill_rect(o->padre, bx + 4, by + 4, bl - 8, bl - 8, TC.chiudi);
            ex_draw_sunken(o->padre, bx + 4, by + 4, bl - 8, bl - 8);
        }

        /* Il fondo del client: i controlli di dentro ci si disegnano sopra. */
        ex_fill_rect(o->padre, cx, cy, cw, ch, TC.fondo);
        break;
    }

    /* La barra dei menu. La TENDINA no: quella la disegna menu_sopra(), dopo
     * tutti gli altri controlli — vedi il commento li'. */
    case CL_MENU: {
        Menu *M = menu_di(o);
        unsigned int i;

        ex_fill_rect(o->padre, x, y, o->w, o->h, TC.fondo);
        ex_draw_raised(o->padre, x, y, o->w, o->h);
        if (!M) break;

        menu_geometria(M);
        for (i = 0; i < M->n; i++) {
            int tx = x + M->titolo[i].x;
            unsigned int col = TC.testo;

            if (M->aperto == (int)i) {
                ex_fill_rect(o->padre, tx, y + 2, M->titolo[i].w, o->h - 4, TC.menu_sopra);
                col = TC.menu_sopra_testo;
            }
            ex_draw_text(o->padre, tx + 8, y + (o->h - 16) / 2,
                      M->titolo[i].nome, col);
        }
        break;
    }

    default:
        break;
    }
}

/* =============================================================================
 * LA TENDINA DELL'ELENCO A DISCESA
 *
 * ! STESSA SCELTA DEL MENU, E PER LE STESSE RAGIONI: la tendina si disegna
 * dentro la zona di pixel della finestra, non in una finestra a se'. Una
 * finestra in piu' per ogni combo aperto vorrebbe dire una zona di memoria
 * condivisa, un giro di richieste al server a ogni apertura, e la domanda «chi
 * la chiude se il programma muore mentre e' aperta?». Il prezzo dichiarato e'
 * lo stesso: una tendina piu' alta di quel che resta sotto viene TAGLIATA.
 *
 * ! E SI APRE VERSO L'ALTO SE SOTTO NON C'E' POSTO. Il menu non ne ha bisogno
 * — sta sempre in cima alla finestra — un combo si', perche' in un pannello di
 * proprieta' l'ultimo della colonna e' a un pixel dal bordo di sotto.
 * ============================================================================= */
static void barra_geo(int lun, int sp, unsigned int massimo, unsigned int pagina,
                      unsigned int valore, int *gola, int *cp, int *cl);
static void barra_disegna(ExWindow f, int x, int y, int lun, int sp, int oriz,
                          unsigned int massimo, unsigned int pagina, unsigned int valore);

/* (voce 175) WHERE AND HOW MANY ROWS: below if VOCI_TENDINA_RIGHE (or all,
 * when fewer) fit, else above if they fit there, else the side with more
 * room and as many rows as it holds - never off the window. With fewer
 * rows than entries a scroll bar takes the right edge. */
static int combo_tendina_dove(Oggetto *o, int *tx, int *ty, int *tw, int *th,
                              unsigned int *righe)
{
    Voci    *V = voci_di(o);
    Oggetto *r = radice(o->padre);
    int ox, oy, x, y, sotto, sopra, voglio, alt;

    if (!V || V->n == 0 || !r) return 0;

    origine(o, &ox, &oy);
    x = ox + o->x;
    y = oy + o->y;

    voglio = (V->n < VOCI_TENDINA_RIGHE) ? (int)V->n : VOCI_TENDINA_RIGHE;
    sotto  = ((int)r->h - (y + o->h) - 4) / VOCI_RIGA_H;
    sopra  = (y - 4) / VOCI_RIGA_H;

    *tx = x;
    *tw = o->w;
    if (sotto >= voglio || sotto >= sopra) {
        if (voglio > sotto) voglio = sotto;
        if (voglio < 1) voglio = 1;             /* a window shorter than a row: cut */
        alt = voglio * VOCI_RIGA_H + 4;
        *ty = y + o->h;
    } else {
        if (voglio > sopra) voglio = sopra;
        alt = voglio * VOCI_RIGA_H + 4;
        *ty = y - alt;
    }
    *th = alt;
    *righe = (unsigned int)voglio;
    return 1;
}

/* The view kept inside the entries, and the choice inside the view when a
 * key or the opening asked for it (segui): the wheel moves the view alone. */
static void combo_vista(Voci *V, unsigned int righe)
{
    unsigned int max = (V->n > righe) ? V->n - righe : 0;

    if (V->segui && V->sel < V->n) {
        if (V->sel < V->cima)               V->cima = V->sel;
        else if (V->sel >= V->cima + righe) V->cima = V->sel - righe + 1;
    }
    V->segui = 0;
    if (V->cima > max) V->cima = max;
}

static void combo_sopra(ExWindow f)
{
    Oggetto     *o = ogg(g_combo_aperto);
    Voci        *V;
    int          tx, ty, tw, th, larga;
    unsigned int i, righe;

    if (!o || o->classe != CL_COMBO) return;
    if (radice(o->padre) != ogg(f)) return;      /* aperto in un'altra finestra */
    if (!combo_tendina_dove(o, &tx, &ty, &tw, &th, &righe)) return;

    V = voci_di(o);
    combo_vista(V, righe);
    larga = tw - 4 - (V->n > righe ? VOCI_BARRA : 0);
    ex_fill_rect(f, tx, ty, tw, th, EX_WHITE);
    ex_draw_raised(f, tx, ty, tw, th);

    for (i = V->cima; i < V->n && i < V->cima + righe; i++) {
        int ry = ty + 2 + (int)(i - V->cima) * VOCI_RIGA_H;
        unsigned int colore = EX_BLACK;

        if (i == V->sel) {
            ex_fill_rect(f, tx + 2, ry, larga, VOCI_RIGA_H, EX_BLUE);
            colore = EX_WHITE;
        }
        testo_puntini(f, tx + 4, ry, V->testo[i], larga - 4, colore);
    }
    if (V->n > righe)
        barra_disegna(f, tx + tw - 2 - VOCI_BARRA, ty + 2, th - 4, VOCI_BARRA, 0,
                      V->n - righe, righe, V->cima);
}

/* (14/12/2026, the user: "non trascina la barra") The drop-down's thumb
 * follows the pointer while the button is down. 1 if it moved. */
static int combo_trascina(ExWindow f, int y)
{
    Oggetto     *o = ogg(g_combo_aperto);
    Voci        *V;
    int          tx, ty, tw, th, gola, cp, cl, libero, nuovo;
    unsigned int righe, max, prima;

    if (g_combo_presa < 0 || !o || o->classe != CL_COMBO || radice(o->padre) != ogg(f)) return 0;
    if (!combo_tendina_dove(o, &tx, &ty, &tw, &th, &righe)) return 0;
    V = voci_di(o);
    if (!V || V->n <= righe) return 0;
    max = V->n - righe;
    barra_geo(th - 4, VOCI_BARRA, max, righe, V->cima, &gola, &cp, &cl);
    libero = gola - cl;
    if (libero <= 0) return 0;
    nuovo = (y - (ty + 2)) - VOCI_BARRA - g_combo_presa;
    if (nuovo < 0) nuovo = 0;
    if (nuovo > libero) nuovo = libero;
    prima = V->cima;
    V->cima = (unsigned int)(((long)nuovo * (long)max + libero / 2) / libero);
    return V->cima != prima;
}

/* (voce 175) The wheel over an open drop-down scrolls it. 1 if it took it. */
static int combo_rotella(ExWindow f, int scatti)
{
    Oggetto     *o = ogg(g_combo_aperto);
    Voci        *V;
    int          tx, ty, tw, th;
    unsigned int righe;
    long         v;

    if (!o || o->classe != CL_COMBO || radice(o->padre) != ogg(f)) return 0;
    if (!combo_tendina_dove(o, &tx, &ty, &tw, &th, &righe)) return 0;
    V = voci_di(o);
    v = (long)V->cima + (long)scatti * EX_WHEEL_LINES;
    if (v < 0) v = 0;
    V->cima = (unsigned int)v;
    combo_vista(V, righe);                  /* the top end */
    return 1;
}

/* =============================================================================
 * ! IL CLIC CON UNA TENDINA APERTA E' SEMPRE ROBA DELLA TENDINA, dovunque
 * cada. Dentro sceglie una voce, fuori la chiude e basta — e non cade sul
 * controllo che c'e' sotto. E' l'unico comportamento che non stupisce: chi
 * clicca fuori da una tendina aperta sta chiudendo la tendina, non premendo
 * quel che si trova sotto; e se quel che c'e' sotto fosse «Esci» se ne
 * accorgerebbe tardi.
 *
 * (voce 175) Sulla barra di scorrimento la tendina resta aperta: le frecce
 * muovono di una riga, la gola di una pagina, il cursore della barra si
 * trascina (combo_trascina: con ottomila voci e' cosi' che si arriva).
 *
 * Rende 1 se il clic era della tendina — cioe' se ce n'era una aperta. `scelto`
 * rende l'indice della voce scelta AUMENTATO DI UNO, cosi' che zero voglia dire
 * «nessuna»: la voce zero e' una voce come le altre e non puo' fare da «no».
 * ============================================================================= */
static int combo_clic(ExWindow f, int x, int y, unsigned int *id, int *scelto,
                      ExWindow *quale)
{
    Oggetto     *o = ogg(g_combo_aperto);
    Voci        *V;
    int          tx, ty, tw, th, larga;
    unsigned int righe;

    *scelto = 0;
    *quale  = g_combo_aperto;
    if (!o || o->classe != CL_COMBO) return 0;
    if (radice(o->padre) != ogg(f)) return 0;

    if (!combo_tendina_dove(o, &tx, &ty, &tw, &th, &righe)) { g_combo_aperto = 0; return 1; }
    V = voci_di(o);
    if (!V) { g_combo_aperto = 0; return 1; }
    combo_vista(V, righe);
    larga = tw - 4 - (V->n > righe ? VOCI_BARRA : 0);

    if (V->n > righe && x >= tx + 2 + larga && x < tx + tw - 2 && y >= ty + 2 && y < ty + th - 2) {
        int lun = th - 4, pos = y - (ty + 2), gola, cp, cl;
        unsigned int max = V->n - righe;

        barra_geo(lun, VOCI_BARRA, max, righe, V->cima, &gola, &cp, &cl);
        if (pos < VOCI_BARRA)                     { if (V->cima > 0) V->cima--; }
        else if (pos >= lun - VOCI_BARRA)         { if (V->cima < max) V->cima++; }
        else if (pos < VOCI_BARRA + cp)           V->cima = (V->cima > righe) ? V->cima - righe : 0;
        else if (pos >= VOCI_BARRA + cp + cl)     V->cima = (V->cima + righe < max) ? V->cima + righe : max;
        else g_combo_presa = pos - VOCI_BARRA - cp;   /* the thumb: dragged from here */
        return 1;                           /* still open */
    }

    g_combo_aperto = 0;                     /* comunque vada, si chiude */

    if (x >= tx && x < tx + 2 + larga && y >= ty + 2 && y < ty + th - 2) {
        unsigned int i = V->cima + (unsigned int)((y - ty - 2) / VOCI_RIGA_H);

        if (i < V->n) {
            V->sel  = i;
            *id     = o->id;
            *scelto = (int)i + 1;
        }
    }
    return 1;
}

/* =============================================================================
 * ! I FIGLI DI UN CONTENITORE MDI NON SI DISEGNANO IN ORDINE DI CREAZIONE, ma
 * dal z piu' basso al piu' alto: e' l'unico ordine in cui «portala davanti»
 * vuol dire qualcosa. Per tutti gli altri controlli l'ordine resta quello di
 * creazione, che e' l'unico che chi scrive l'applicazione puo' prevedere
 * leggendo il proprio codice.
 *
 * ! E OGNI FIGLIO SI RITAGLIA DUE VOLTE: il telaio dentro il contenitore, il
 * contenuto dentro l'area del client del figlio — che a sua volta e' gia'
 * dentro il contenitore. Senza il primo, una finestra trascinata mezza fuori
 * si disegna sui controlli accanto; senza il secondo, un'area di testo dentro
 * una finestra piccola scrive sopra il telaio della finestra stessa.
 * ============================================================================= */
/* =============================================================================
 * IL CLIC DENTRO UN CONTENITORE MDI
 *
 * ! ATTIVARE E POI FARE E' UN GESTO SOLO, e non due. Cliccando un pulsante di
 * una finestra dietro, quel pulsante si preme: la finestra viene davanti E il
 * clic arriva dove e' caduto. Chiedere due clic — uno per attivare, uno per
 * fare — e' quello che fanno alcuni sistemi e che nessuno ha mai chiesto.
 *
 * Rende: 0 = non e' roba dell'MDI; 1 = consumato qui; 2 = attivata, e adesso il
 * clic va ai controlli di quella finestra.
 * ============================================================================= */
static void mdi_fuoco_dentro(ExWindow f, ExWindow figlio)
{
    Oggetto *r = radice(f);
    int i;

    if (!r) return;
    if (mdi_di(r->fuoco) == figlio) return;     /* c'e' gia' */

    for (i = 0; i < (int)g_ogg_posti; i++)
        if ((*OGG(i)).usato && accetta_fuoco(&(*OGG(i))) &&
            mdi_di((ExWindow)(i + 1)) == figlio) {
            fuoco_metti(f, (ExWindow)(i + 1));
            return;
        }
    /* Una finestra senza controlli non si prende il fuoco: lasciarlo dov'era
     * e' meglio che toglierlo a chi lo stava usando. */
}

/* =============================================================================
 * ! CHI RICEVE UN COMANDO NATO DENTRO UNA FINESTRA MDI E' QUELLA FINESTRA, non
 * l'applicazione. E' cio' che rende l'MDI utile invece che decorativo: ogni
 * finestra figlia ha la sua procedura e si occupa dei suoi controlli, senza che
 * una procedura sola debba smistare gli id di tutte.
 *
 * ! E SE LA FINESTRA FIGLIA NON HA UNA PROCEDURA, IL COMANDO VA COMUNQUE
 * ALL'APPLICAZIONE. Chi apre una finestra figlia senza procedura sta usando
 * l'MDI come un raggruppamento visivo — legittimo — e non deve scoprire che i
 * suoi pulsanti hanno smesso di rispondere.
 * ============================================================================= */
static ExWindow destinatario(ExWindow controllo)
{
    ExWindow fig = mdi_di(controllo);
    Oggetto   *o   = ogg(fig);

    if (fig && o && o->proc) return fig;
    return radice_h(controllo);
}

/* Il comando che nasce da un TASTO: e' l'unico posto del toolkit in cui la
 * procedura si chiama direttamente invece di passare per il ciclo dei
 * messaggi, e adesso che il destinatario puo' essere una finestra figlia val
 * la pena che sia scritto una volta sola. */
static void manda_comando(ExWindow controllo, unsigned int id, long lp)
{
    ExWindow d = destinatario(controllo);
    Oggetto   *o = ogg(d);

    if (o && o->proc) o->proc(d, EXM_COMMAND, id, lp);
}

/* Which sides of which MDI child the point takes (0 = none): the frame and
 * MDI_FASCIA beyond it of a child with EX_RESIZABLE. The child highest in z
 * among those the point touches decides, as on the screen. */
static unsigned int mdi_lati_in(ExWindow cont, int x, int y, ExWindow *fig)
{
    unsigned int zmax = 0, lati = 0;
    int          i, trovato = 0;

    *fig = 0;
    for (i = 0; i < (int)g_ogg_posti; i++) {
        Oggetto     *o = &(*OGG(i));
        int          ox, oy, x0, y0, x1, y1, ridim;
        unsigned int l = 0;

        if (!o->usato || o->classe != CL_MDIFIGLIO || o->padre != cont) continue;
        if (!(o->stile & EX_VISIBLE)) continue;
        origine(o, &ox, &oy);
        x0 = ox + o->x; y0 = oy + o->y; x1 = x0 + o->w; y1 = y0 + o->h;
        ridim = (o->stile & EX_RESIZABLE) != 0;
        if (ridim) {
            if (x < x0 - MDI_FASCIA || x >= x1 + MDI_FASCIA ||
                y < y0 - MDI_FASCIA || y >= y1 + MDI_FASCIA) continue;
        } else if (x < x0 || x >= x1 || y < y0 || y >= y1) continue;
        if (ridim && !(x >= x0 + MDI_BORDO && x < x1 - MDI_BORDO &&
                       y >= y0 + MDI_BORDO && y < y1 - MDI_BORDO)) {
            if (x < x0 + MDI_ANGOLO) l |= LATO_S;
            else if (x >= x1 - MDI_ANGOLO) l |= LATO_D;
            if (y < y0 + MDI_ANGOLO) l |= LATO_A;
            else if (y >= y1 - MDI_ANGOLO) l |= LATO_B;
        }
        if (trovato && o->z < zmax) continue;
        trovato = 1;
        zmax = o->z;
        lati = l;
        *fig = l ? (ExWindow)(i + 1) : 0;
    }
    return lati;
}

/* The resize while the button is down: live, it is all in our memory. Left
 * and top move the origin; the child stays inside its container. */
static void mdi_ridimensiona(int x, int y)
{
    Oggetto *o = ogg(g_mdi_ridim), *c;
    int dx, dy, nx, ny, nw, nh;
    int minw = 80, minh = MDI_BARRA_H + 2 * MDI_BORDO + 16;

    if (!o || !(c = ogg(o->padre))) return;
    dx = x - g_mdi_px; dy = y - g_mdi_py;
    nx = g_mdi_x0; ny = g_mdi_y0; nw = g_mdi_w0; nh = g_mdi_h0;
    if (g_mdi_lati & LATO_D) nw = g_mdi_w0 + dx;
    if (g_mdi_lati & LATO_B) nh = g_mdi_h0 + dy;
    if (g_mdi_lati & LATO_S) nw = g_mdi_w0 - dx;
    if (g_mdi_lati & LATO_A) nh = g_mdi_h0 - dy;
    if (nw < minw) nw = minw;
    if (nh < minh) nh = minh;
    if (g_mdi_lati & LATO_S) {
        nx = g_mdi_x0 + g_mdi_w0 - nw;
        if (nx < 0) { nx = 0; nw = g_mdi_x0 + g_mdi_w0; }
    }
    if (g_mdi_lati & LATO_A) {
        ny = g_mdi_y0 + g_mdi_h0 - nh;
        if (ny < 0) { ny = 0; nh = g_mdi_y0 + g_mdi_h0; }
    }
    if ((g_mdi_lati & LATO_D) && nx + nw > c->w) nw = c->w - nx;
    if ((g_mdi_lati & LATO_B) && ny + nh > c->h) nh = c->h - ny;
    if (nw < minw) nw = minw;
    if (nh < minh) nh = minh;
    o->x = nx; o->y = ny; o->w = nw; o->h = nh;
}

static int mdi_clic(ExWindow f, int x, int y, ExWindow *chiudi)
{
    ExWindow cont = mdi_contenitore_in(f, x, y);
    ExWindow fig;
    Oggetto   *o;
    int        ox, oy, fx, fy;

    *chiudi = 0;
    if (cont == 0) return 0;

    /* (0.036) a side or a corner of a resizable child, before its inside */
    {
        ExWindow     rf;
        unsigned int l = mdi_lati_in(cont, x, y, &rf);

        if (l) {
            Oggetto *ro = ogg(rf);

            if (mdi_attivo(cont) != rf) ro->z = ++g_mdi_z;
            mdi_fuoco_dentro(f, rf);
            g_mdi_ridim = rf;
            g_mdi_lati  = l;
            g_mdi_px = x;      g_mdi_py = y;
            g_mdi_x0 = ro->x;  g_mdi_y0 = ro->y;
            g_mdi_w0 = ro->w;  g_mdi_h0 = ro->h;
            return 1;
        }
    }

    fig = mdi_figlio_in(cont, x, y);
    if (fig == 0) return 1;             /* il ripiano vuoto: si consuma */

    o = ogg(fig);
    origine(o, &ox, &oy);
    fx = ox + o->x;
    fy = oy + o->y;

    if (mdi_attivo(cont) != fig) o->z = ++g_mdi_z;
    mdi_fuoco_dentro(f, fig);

    /* La barra del titolo: chiudere, oppure prendere e trascinare. */
    if (y < fy + MDI_BORDO + MDI_BARRA_H) {
        if (o->stile & EX_CLOSEBOX) {
            int bl = MDI_BARRA_H - 4;
            int bx = fx + o->w - MDI_BORDO - bl - 1;
            int by = fy + MDI_BORDO + 2;

            if (x >= bx && x < bx + bl && y >= by && y < by + bl) {
                *chiudi = fig;
                return 1;
            }
        }
        g_mdi_trascina = fig;
        g_mdi_dx = x - fx;
        g_mdi_dy = y - fy;
        return 1;
    }

    return 2;                           /* dentro: il clic e' dei controlli */
}

/* Il trascinamento, con la finestra che si ferma ai bordi del contenitore. */
static void mdi_sposta(ExWindow fig, int x, int y)
{
    Oggetto *o = ogg(fig);
    Oggetto *c;
    int      ox, oy, nx, ny;

    if (!o) return;
    c = ogg(o->padre);
    if (!c) return;

    origine(o, &ox, &oy);
    nx = x - g_mdi_dx - ox;
    ny = y - g_mdi_dy - oy;

    /* ! CI SI FERMA AL BORDO, e non e' una limitazione: e' la definizione di
     * «dentro un contenitore». Una finestra che sporgesse verrebbe tagliata dal
     * ritaglio del disegno, e si vedrebbe mezza — che sembra un difetto. */
    if (nx < 0) nx = 0;
    if (ny < 0) ny = 0;
    if (nx + o->w > c->w) nx = c->w - o->w;
    if (ny + o->h > c->h) ny = c->h - o->h;
    if (nx < 0) nx = 0;
    if (ny < 0) ny = 0;

    o->x = nx;
    o->y = ny;
}

static void disegna_figli(ExWindow padre);

static void disegna_mdi(ExWindow cont)
{
    Oggetto *c = ogg(cont);
    int      ox, oy, cx0, cy0;
    unsigned int fatti = 0;

    if (!c) return;
    origine(c, &ox, &oy);
    cx0 = ox + c->x;
    cy0 = oy + c->y;

    /* Selezione per z: si cerca ogni volta il piu' basso non ancora
     * disegnato. Con otto finestre sono sessantaquattro confronti, e non
     * serve un vettore ordinato da tenere aggiornato a ogni clic. */
    for (;;) {
        int          scelto = -1;
        unsigned int zmin = 0;
        int          i;

        for (i = 0; i < (int)g_ogg_posti; i++) {
            Oggetto *o = &(*OGG(i));

            if (!o->usato || o->classe != CL_MDIFIGLIO || o->padre != cont)
                continue;
            if (!(o->stile & EX_VISIBLE)) continue;
            if (fatti & (1u << (i & 31))) continue;
            if (scelto < 0 || o->z < zmin) { scelto = i; zmin = o->z; }
        }
        if (scelto < 0) break;
        fatti |= (1u << (scelto & 31));

        {
            Oggetto *o = &(*OGG(scelto));
            int      fx, fy, fcx, fcy, fcw, fch;

            origine(o, &fx, &fy);
            fx += o->x;
            fy += o->y;

            clip_metti(cx0, cy0, c->w, c->h);
            disegna_oggetto(o);

            mdi_client(o, &fcx, &fcy, &fcw, &fch);
            clip_metti(cx0, cy0, c->w, c->h);
            clip_stringi(fcx, fcy, fcw, fch);
            disegna_figli((ExWindow)(scelto + 1));
            clip_togli();
        }
    }
    clip_togli();
}

static void disegna_figli(ExWindow padre)
{
    int i;

    {
        Oggetto *p = ogg(padre);

        if (p && p->classe == CL_MDI) { disegna_mdi(padre); return; }
    }

    /* ! IN ORDINE DI CREAZIONE, e non e' indifferente: chi si sovrappone a
     * qualcosa creato prima ci finisce sopra, che e' l'unico ordine che chi
     * scrive l'applicazione puo' prevedere leggendo il proprio codice. */
    for (i = 0; i < (int)g_ogg_posti; i++)
        if ((*OGG(i)).usato && (*OGG(i)).padre == padre) {
            disegna_oggetto(&(*OGG(i)));
            disegna_figli((ExWindow)(i + 1));
        }

    /* ! LA TENDINA PER ULTIMA, E SOLO AL PRIMO LIVELLO. Deve coprire i
     * controlli, e i controlli si disegnano in ordine di creazione: il menu si
     * crea per primo — e' in cima alla finestra — quindi disegnandola insieme
     * alla barra finirebbe SOTTO tutto il resto. Il controllo sulla classe
     * serve perche' questa funzione e' ricorsiva: senza, ogni riquadro
     * ridisegnerebbe la tendina un'altra volta. */
    {
        Oggetto *p = ogg(padre);

        /* ! LE TENDINE NON SI DISEGNANO PIU' QUI, ma dentro ex_update(): sta
         * scritto li' il perche', ed e' un difetto che si vedeva solo muovendo
         * il mouse con un menu aperto. */
        (void)p;
    }
}

/* -----------------------------------------------------------------------------
 * Creare
 * --------------------------------------------------------------------------- */
static int server_trova(void)
{
    unsigned int attesa;

    if (g_server >= 0) return 1;

    /* Si aspetta il server invece di pretenderlo pronto, come fanno i driver
     * USB col servizio PCI: un'applicazione avviata insieme al server non
     * deve fallire per una corsa persa di qualche millisecondo. */
    for (attesa = 0; attesa < 30; attesa++) {
        char nome[32];

        /* ! LO STESSO NOME CHE USA IL SERVER PER REGISTRARSI, calcolato dalla
         * stessa funzione: se le due parti lo componessero ognuna per conto
         * suo, un giorno divergerebbero e il client cercherebbe un servizio
         * che nessuno ha registrato. */
        win_nome_servizio(nome, sizeof(nome));
        /* ! (0.040, voce 152) A PROGRAM STARTED AS ROOT FROM A USER'S
         * DESKTOP (<root=1>, ExPackage) looks for the server it was started
         * on, not for root's: each user has a server of its own, and root's
         * name is plain "wserver". The first client of a desktop writes the
         * name in EXWIN_SERVER and every program it starts inherits it. Not
         * a door: the kernel lets only root and the server's own user write
         * to it (IPC_FILTRO_MIO), so another user's name answers EPERM. */
        {
            const char *e = getenv("EXWIN_SERVER");

            if (e && e[0] && strlen(e) < sizeof(nome)) strcpy(nome, e);
        }
        g_server = ipc_lookup(nome);
        if (g_server >= 0) {
            setenv("EXWIN_SERVER", nome, 0);
            return 1;
        }
        usleep(100000);
    }
    return 0;
}

/* ex_terminal_create hands its argv to the terminal made inside ex_create;
 * 0 the rest of the time (the program is the title). */
static char *const *g_term_argv;

ExWindow ex_create(const char *classe, const char *titolo, unsigned int stile,
                   int x, int y, int w, int h,
                   ExWindow padre, unsigned int id, ExWindowProc proc)
{
    unsigned int cl = classe_da_nome(classe);
    int i;
    Oggetto *o;

    if (cl == 0) return 0;

    for (i = 0; i < (int)g_ogg_posti; i++) if (!OGG(i)->usato) break;
    if (i == (int)g_ogg_posti && ogg_cresci() != 0) return 0;

    o = OGG(i);
    {
        char        *tieni = o->titolo;     /* the text buffer stays with the slot */
        unsigned int tieni_posti = o->titolo_posti;

        memset(o, 0, sizeof(*o));
        o->titolo = tieni;
        o->titolo_posti = tieni_posti;
    }
    if (!testo_posto(o, 0)) return 0;
    o->titolo[0] = '\0';
    o->usato    = 1;
    o->maniglia = (unsigned int)i + 1u;
    o->classe = cl;
    o->id     = id;
    o->padre  = padre;
    o->x = x; o->y = y; o->w = w; o->h = h;
    o->stile  = stile | EX_VISIBLE;
    o->proc   = proc;
    if (titolo) testo_metti(o, titolo);

    /* ! IL PRIMO CONTROLLO CHE LO ACCETTA PRENDE IL FUOCO, e senza non lo
     * prende nessuno: una finestra appena aperta ignorerebbe la tastiera
     * finche' non ci si clicca dentro. Chi apre una finestra con una casella
     * si aspetta di poterci scrivere subito. */
    /* (0.029) not a menu item: a menu lights a row under the pointer or
     * after an arrow key, never the first one by itself */
    if (cl != CL_FINESTRA && cl != CL_VOCEMENU && padre) {
        Oggetto *r = radice(padre);
        if (r && r->fuoco == 0 && accetta_fuoco(o))
            r->fuoco = (ExWindow)(i + 1);
    }
    /* (0.029) a menu lights the row under the pointer: its window asks for
     * the pointer passing with no button, once */
    if (cl == CL_VOCEMENU && padre) {
        static unsigned int chiesto;
        Oggetto *r = radice(padre);

        if (r && r->win_id && r->win_id != chiesto) {
            chiesto = r->win_id;
            ex_track_mouse_hover(padre, 1);
        }
    }

    /* ! UNA FINESTRA FIGLIA NASCE DAVANTI, che e' quello che si aspetta
     * chiunque apra una finestra: se nascesse dietro a quelle gia' aperte,
     * aprirne una sembrerebbe non aver fatto niente. */
    if (cl == CL_MDIFIGLIO) {
        o->z = ++g_mdi_z;
        return (ExWindow)(i + 1);
    }

    if (cl == CL_AREA) {
        Area *A = 0;
        /* ! LA CAPIENZA LA DECIDE IL NOME DELLA CLASSE, e qui e' l'unico posto
         * in cui «areatesto» e «areacodice» sono due cose diverse: da qui in
         * poi sono lo stesso controllo. */
        int   codice = (strcmp(classe, "areacodice") == 0 || strcmp(classe, "codearea") == 0);
        int   j;

        unsigned int rmax = codice ? CODICE_RIGHE_INIZIO : AREA_RIGHE_INIZIO;
        unsigned int cmax = codice ? CODICE_COL_INIZIO   : AREA_COL_INIZIO;
        char         *avanzo = 0;
        unsigned char *st_avanzo = 0;

        /* ! PRIMA UN POSTO CHE HA GIA' IL BUFFER DELLA MISURA GIUSTA, e non e'
         * un'ottimizzazione: e' l'unico modo di poter aprire due volte la
         * stessa finestra. free() in questo sistema non restituisce niente,
         * quindi un buffer chiesto alla prima apertura e buttato alla chiusura
         * sarebbe memoria persa per sempre — e alla terza apertura l'area non
         * si aprirebbe piu'. Il posto si libera, il buffer resta attaccato. */
        for (j = 0; j < (int)g_area_posti; j++)
            if (!g_area[j]->usato && g_area[j]->testo &&
                g_area[j]->righe_max >= rmax && g_area[j]->col_max >= cmax) {
                /* a grid that grew is at least as good: keep its size */
                A = g_area[j];
                avanzo    = A->testo;
                st_avanzo = A->stato;
                rmax      = A->righe_max;
                cmax      = A->col_max;
                break;
            }
        if (!A)
            for (j = 0; j < (int)g_area_posti; j++)
                if (!g_area[j]->usato && !g_area[j]->testo) { A = g_area[j]; break; }
        if (!A) {
            unsigned int prima = g_area_posti;

            if (ptab_cresci((void ***)&g_area, &g_area_posti, AREA_INIZIO, sizeof(Area)) == 0)
                A = g_area[prima];
        }
        if (!A) { o->usato = 0; return 0; }

        memset(A, 0, sizeof(*A));
        A->ogg       = (ExWindow)(i + 1);
        A->righe_max = rmax;
        A->col_max   = cmax;
        A->righe = (unsigned int)((h - AREA_BARRA) / AREA_RIGA_H);
        A->cols  = (unsigned int)((w - 4 - AREA_BARRA) / AREA_CAR_W);   /* no numbers yet */
        if (A->righe == 0 || A->cols == 0) { o->usato = 0; return 0; }

        A->testo = avanzo ? avanzo : (char *)malloc(A->righe_max * A->col_max);
        A->stato = st_avanzo;
        if (!A->testo) { o->usato = 0; return 0; }
        memset(A->testo, 0, A->righe_max * A->col_max);

        /* ! LA CATENA DEGLI STATI SI CHIEDE SOLO PER IL CODICE, ed e' un byte
         * per riga: tremila byte accanto a settecento kilobyte non si vedono,
         * ma in un'area di testo normale sarebbero cinquecento byte per una
         * cosa che nessuno usera' mai. Se non si ottiene non si muore: senza
         * catena si colora comunque, solo che un commento a blocco lungo
         * ricomincia da capo a ogni riga visibile. */
        if (codice && !A->stato)
            A->stato = (unsigned char *)malloc(A->righe_max);
        A->stati_validi = 0;

        A->n = 1;                       /* un'area vuota ha una riga vuota */
        A->usato = 1;
        return (ExWindow)(i + 1);
    }

    /* ! LA BARRA NASCE CON IL CURSORE CHE RIEMPIE LA GOLA, e non e' un
     * dettaglio estetico: `massimo` a zero vuol dire «non c'e' niente da
     * scorrere», ed e' esattamente cio' che si vede — una barra che non si
     * puo' muovere. Chi la crea le dara' i limiti veri con ex_scroll_set_range
     * quando sapra' quanto e' lungo il documento, e fino ad allora la barra
     * dice la verita' invece di mostrare un cursore piccolo che non scorre. */
    if (cl == CL_SCORRI) {
        o->valore  = 0;
        o->massimo = 0;
        o->pagina  = 1;
        return (ExWindow)(i + 1);
    }

    if (cl == CL_COMBO || cl == CL_TAB) {
        Voci *V = 0;
        int j;

        for (j = 0; j < (int)g_voci_posti; j++) if (!g_voci[j]->usato) { V = g_voci[j]; break; }
        if (!V) {
            unsigned int prima = g_voci_posti;

            if (ptab_cresci((void ***)&g_voci, &g_voci_posti, VOCI_INIZIO, sizeof(Voci)) == 0)
                V = g_voci[prima];
        }
        if (!V) { o->usato = 0; return 0; }

        {
            char       **tieni = V->testo;
            unsigned int tieni_posti = V->testo_posti;
            unsigned int k;

            for (k = 0; k < V->n; k++) free(V->testo[k]);  /* the last owner's strings */
            memset(V, 0, sizeof(*V));
            V->testo = tieni;
            V->testo_posti = tieni_posti;
        }
        V->ogg   = (ExWindow)(i + 1);
        V->usato = 1;
        return (ExWindow)(i + 1);
    }

    if (cl == CL_MENU) {
        Menu *M = 0;
        int j;

        for (j = 0; j < (int)g_menu_posti; j++) if (!g_menu[j]->usato) { M = g_menu[j]; break; }
        if (!M) {
            unsigned int prima = g_menu_posti;

            if (ptab_cresci((void ***)&g_menu, &g_menu_posti, MENU_INIZIO, sizeof(Menu)) == 0)
                M = g_menu[prima];
        }
        if (!M) { o->usato = 0; return 0; }

        {
            MenuTitolo  *ti = M->titolo, *su = M->sub;
            unsigned int tp = M->titoli_posti, sp = M->sub_posti;

            memset(M, 0, sizeof(*M));
            M->titolo = ti; M->titoli_posti = tp;
            M->sub    = su; M->sub_posti    = sp;
        }
        M->ogg    = (ExWindow)(i + 1);
        M->aperto = -1;
        M->sotto  = -1;
        M->sub_aperta = -1;
        M->usato  = 1;
        return (ExWindow)(i + 1);
    }

    if (cl == CL_ALBERO) {
        if (!albero_nuovo(o)) { o->usato = 0; return 0; }
        return (ExWindow)(i + 1);
    }
    if (cl == CL_GRIGLIA) {
        if (!griglia_nuova(o)) { o->usato = 0; return 0; }
        return (ExWindow)(i + 1);
    }

    if (cl == CL_LISTA) {
        Lista *L = 0;
        int j;

        char         *avanzo = 0;
        ExIcon      *avanzo_ic = 0;
        unsigned char *avanzo_sg = 0;
        unsigned int  avanzo_cap = 0, avanzo_larg = 0;

        /* Stessa regola dell'area: prima un posto col buffer gia' pronto.
         *
         * ! E SI TIENE TUTTO QUELLO CHE IL POSTO AVEVA: le righe, le icone e
         * la capacita'. Fino al 26 settembre 2026 si teneva solo `voci`; il
         * memset qui sotto azzerava `ic` e `cap`, e il controllo piu' in basso
         * rifiutava la lista. Cioe': in ogni programma, la seconda lista creata
         * dopo averne distrutta una NON SI CREAVA — il secondo dialogo dei file
         * di Archivi non si apriva, senza un messaggio. */
        for (j = 0; j < (int)g_lista_posti; j++)
            if (!g_lista[j]->usato && g_lista[j]->voci) {
                L = g_lista[j];
                avanzo     = L->voci;
                avanzo_ic  = L->ic;
                avanzo_cap = L->cap;
                avanzo_sg  = L->segni;
                avanzo_larg = L->larg;
                break;
            }
        if (!L)
            for (j = 0; j < (int)g_lista_posti; j++)
                if (!g_lista[j]->usato && !g_lista[j]->voci) { L = g_lista[j]; break; }
        if (!L) {
            unsigned int prima = g_lista_posti;

            if (ptab_cresci((void ***)&g_lista, &g_lista_posti, LISTA_INIZIO, sizeof(Lista)) == 0)
                L = g_lista[prima];
        }
        if (!L) { o->usato = 0; return 0; }

        memset(L, 0, sizeof(*L));
        L->voci  = avanzo;
        L->ic    = avanzo_ic;
        L->cap   = avanzo_cap;
        L->segni = avanzo_sg;
        L->larg  = avanzo_larg;
        L->ogg   = (ExWindow)(i + 1);
        L->righe = (unsigned int)(h / LISTA_RIGA_H);

        /* Una lista alta meno di una riga non e' una lista: meglio dire di no
         * qui che disegnare zero righe e lasciare chi guarda a chiedersi
         * perche' l'elenco e' vuoto. */
        if (L->righe == 0) { o->usato = 0; return 0; }

        /* A slot reused keeps what it had grown to: free() gives nothing
         * back here, so a smaller block would only be a second one. */
        if (!L->voci) {
            L->voci = (char *)malloc(LISTA_VOCI_PRIMA * LISTA_TESTO_INIZIO);
            L->larg = LISTA_TESTO_INIZIO;
            L->ic   = (ExIcon *)malloc(LISTA_VOCI_PRIMA * sizeof(ExIcon));
            L->cap  = LISTA_VOCI_PRIMA;
        }
        if (!L->segni) L->segni = (unsigned char *)malloc(L->cap);
        if (!L->voci || !L->ic || !L->segni) { o->usato = 0; return 0; }
        memset(L->voci, 0, (size_t)L->cap * L->larg);
        memset(L->ic, 0, (size_t)L->cap * sizeof(ExIcon));
        memset(L->segni, 0, L->cap);

        L->usato = 1;
        return (ExWindow)(i + 1);
    }

    if (cl == CL_TERMINALE) {
        Terminale *t = 0;
        int j, pin[2], pout[2];
        SpawnRedir red[3];
        char *sh_argv[2];
        char *term_prima;

        for (j = 0; j < (int)g_term_posti; j++) if (!g_term[j]->usato) { t = g_term[j]; break; }
        if (!t) {
            unsigned int prima = g_term_posti;

            if (ptab_cresci((void ***)&g_term, &g_term_posti, TERM_INIZIO, sizeof(Terminale)) == 0)
                t = g_term[prima];
        }
        if (!t) { o->usato = 0; return 0; }

        memset(t, 0, sizeof(*t));
        t->ogg   = (ExWindow)(i + 1);
        t->cols  = (unsigned int)(w / 8);
        t->righe = (unsigned int)(h / 16);
        if (t->cols == 0 || t->righe == 0) { o->usato = 0; return 0; }

        t->griglia = (char *)malloc(t->cols * t->righe);
        t->attr    = (uint32_t *)malloc((size_t)t->cols * t->righe * sizeof(uint32_t));
        t->tab     = (unsigned char *)malloc(t->cols);
        if (!t->griglia || !t->attr || !t->tab) {
            free(t->griglia); free(t->attr); free(t->tab); o->usato = 0; return 0;
        }
        memset(t->griglia, ' ', t->cols * t->righe);
        /* (0.046) xterm's state at power on */
        for (j = 0; j < (int)(t->cols * t->righe); j++) t->attr[j] = TA_NORMALE;
        for (j = 0; j < (int)t->cols; j++) t->tab[j] = (j % 8 == 0);
        t->tab_n    = t->cols;
        t->cur_attr = TA_NORMALE;
        t->rtop     = 0;
        t->rbot     = t->righe - 1;
        t->awm      = 1;
        t->cur_vis  = 1;
        t->s_attr   = TA_NORMALE;
        t->s_awm    = 1;

        /* ! DUE PIPE SONO DIVENTATE UN PTY, ED E' TUTTA LA DIFFERENZA FRA UN
         * TUBO E UNA SESSIONE. Fino al 18 agosto 2026 qui c'erano `pipe(pin)`
         * e `pipe(pout)`, e con loro tutto quello che una pipe non sa fare:
         * l'eco lo doveva rifare il terminale a mano, il Backspace era un byte
         * come un altro che la shell si ritrovava dentro la riga, e Ctrl+C non
         * poteva esistere — un segnale attraverso una pipe non si manda.
         * Adesso in mezzo c'e' la disciplina di linea, e quelle tre cose le fa
         * il kernel. */
        if (pty_apri(pin) != 0) {
            free(t->griglia); free(t->attr); free(t->tab); o->usato = 0; return 0;
        }
        pout[0] = pin[0];               /* si legge e si scrive lo stesso capo */

        /* Il figlio: le tre standard sono lo SLAVE, che per lui e' un
         * terminale come un altro. */
        red[0].fd = 0; red[0].flags = 0; red[0].percorso = 0; red[0].fd_padre = pin[1];
        red[1].fd = 1; red[1].flags = 0; red[1].percorso = 0; red[1].fd_padre = pin[1];
        red[2].fd = 2; red[2].flags = 0; red[2].percorso = 0; red[2].fd_padre = pin[1];

        sh_argv[0] = (char *)(titolo && titolo[0] ? titolo : "/bin/sh");
        sh_argv[1] = 0;

        /* La misura la sa il terminale, e va detta PRIMA che il programma
         * parta: chi disegna a schermo pieno la chiede all'avvio. */
        pty_ctl(pin[0], PTY_CTL_MISURA,
                ((unsigned int)t->righe << 16) | (unsigned int)t->cols);

        /* ! THE MARK FOR THE SHELL: with it, and only in here, sh runs
         * /exwin/shell/autoexec.sh (the shell's customisations) - see
         * esegui_autoexec_exwin in bin/sh/shell.c. Set around the call only.
         * ! AND environ GOES TO THE CHILD: with envp = 0 the kernel gives it
         * an EMPTY environment, not ours (kernel/syscall/syscall_impl.c), so
         * the mark would never arrive - nor did HOME or USER until now. */
        setenv("EXWIN_TERMINALE", "1", 1);
        /* (0.046) what this terminal speaks now; the old value back after */
        {
            const char *v = getenv("TERM");

            term_prima = v ? strdup(v) : 0;
            setenv("TERM", "xterm-256color", 1);
        }
        /* ex_terminal_create: the whole argv, not only the title (0.037) */
        if (g_term_argv && g_term_argv[0])
            t->pid = spawn_ex(g_term_argv[0], g_term_argv, environ, red, 3);
        else
            t->pid = spawn_ex(sh_argv[0], sh_argv, environ, red, 3);
        unsetenv("EXWIN_TERMINALE");
        if (term_prima) { setenv("TERM", term_prima, 1); free(term_prima); }
        else unsetenv("TERM");

        /* ! SI CHIUDE LO SLAVE, per la stessa ragione delle pipe: finche' lo
         * teniamo aperto noi, il pty conta un capo vivo dalla parte della
         * shell e la fine dei dati non arriva mai. */
        close(pin[1]);

        if (t->pid < 0) { close(pin[0]); free(t->griglia); free(t->attr); free(t->tab);
                          o->usato = 0; return 0; }

        /* ! NESSUNO E' IN PRIMO PIANO ALL'INIZIO, ED E' VOLUTO. Dichiarare qui
         * la shell sembra naturale e si e' rivelato sbagliato alla prima
         * prova: un Ctrl+C battuto al prompt la ammazzava, e la finestra
         * restava con l'eco che funzionava e nessuno dall'altra parte. Il
         * primo piano lo dichiara la shell quando lancia qualcosa — vedi
         * sh_setfg() in bin/sh/shell.c. */

        t->fd_in  = pin[0];
        t->fd_out = pout[0];
        t->usato  = 1;

        /* Il titolo era il percorso della shell: nella griglia non ci va. */
        o->titolo[0] = '\0';
        return (ExWindow)(i + 1);
    }

    if (cl != CL_FINESTRA) return (ExWindow)(i + 1);

    /* Primo livello: si chiede al server. */
    {
        WinCrea       c;
        WinCreata     r;
        IpcMessage    meta;
        unsigned char buf[IPC_MSG_MAX_DATA];
        ShmZona       z;
        int giri;

        if (!server_trova()) { o->usato = 0; return 0; }

        memset(&c, 0, sizeof(c));
        c.x = (unsigned int)x; c.y = (unsigned int)y;
        c.larghezza = (unsigned int)w; c.altezza = (unsigned int)h;
        c.stile = WIN_ST_VISIBILE
                | ((stile & EX_CAPTION) ? WIN_ST_TITOLO : 0)
                | ((stile & EX_BORDER)  ? WIN_ST_BORDO  : 0)
                | ((stile & EX_CLOSEBOX) ? WIN_ST_CHIUDI : 0)
                | ((stile & EX_BACKGROUND) ? WIN_ST_SFONDO : 0)
                | ((stile & EX_TOPMOST)  ? WIN_ST_SOPRA  : 0)
                | ((stile & EX_MODAL) ? WIN_ST_MODALE : 0)
                | ((stile & EX_RESIZABLE)  ? WIN_ST_RIDIM  : 0)
                | ((stile & EX_POPUP) ? WIN_ST_COMPARSA : 0);
        {
            unsigned char m[IPC_MSG_MAX_DATA];
            unsigned int  l = titolo_nel_messaggio(m, &c, sizeof(c),
                                  (unsigned int)__builtin_offsetof(WinCrea, titolo),
                                  o->titolo);

            if (ipc_send((unsigned int)g_server, WIN_MSG_CREA, m, l) < 0) {
                o->usato = 0; return 0;
            }
        }

        /* ! SI MANDA UNA VOLTA SOLA E SI ASPETTA A LUNGO, non il contrario.
         * Ripetere la richiesta sarebbe la cosa istintiva e sbagliata: se la
         * prima risposta e' solo IN RITARDO, il secondo invio fa creare al
         * server una SECONDA finestra di cui nessuno sa niente — che resta
         * sullo schermo e non si chiude piu'.
         *
         * ! E SI CONTINUA AD ASPETTARE ANCHE SE SCADE, invece di arrendersi.
         * Qui c'era `break`, e bastava che il server fosse occupato a
         * comporre perche' un'applicazione avviata in SFONDO si arrendesse
         * dicendo «il server non risponde» — mentre la stessa in primo piano
         * funzionava, perche' li' la shell e' ferma e lascia la CPU al
         * server. E' il genere di difetto che la prova comoda non vede. */
        /* ! AND WHAT IS NOT THE ANSWER STAYS ON THE SHELF (0.047, voce 184):
         * this was ipc_recv_timeout, and every event, new zone (MISURATA)
         * and position that came while a window was being made went in the
         * bin. Found when the screen changed mode and pm opened its "keep
         * it?" window at once: the desktop never heard of the new size and
         * kept drawing into its old zone. */
        r.id = 0;
        for (giri = 0; giri < 30 && r.id == 0; giri++) {
            if (ipc_scegli(filtro_creata, 0, &meta, buf, sizeof(buf), 500) < 0) continue;
            if (meta.tipo == WIN_MSG_CREATA && meta.len >= sizeof(r))
                memcpy(&r, buf, sizeof(r));
            /* ! THE TASKBAR LIST IS KEPT, NOT DROPPED: the server has
             * already counted it as delivered and will not send it again
             * until something else changes. */
            else if (meta.tipo == WIN_MSG_ELENCATA ||
                     meta.tipo == WIN_MSG_ELENCO_SEGUE)
                (void)elenco_prendi(meta.tipo, buf, meta.len);
        }
        if (r.id == 0) { o->usato = 0; return 0; }

        memset(&z, 0, sizeof(z));
        win_nome_zona(z.nome, r.id, r.giro);
        z.byte = r.byte;
        z.flag = 0;                 /* la crea il server, noi ci attacchiamo */
        if (shm_apri(&z) != 0) { o->usato = 0; return 0; }

        o->win_id   = r.id;
        o->w        = (int)r.larghezza;
        o->h        = (int)r.altezza;
        o->zona     = (unsigned int *)z.virt;
        o->passo_px = r.larghezza;
        o->pix      = retro_nuovo(o->zona, o->passo_px, r.altezza);

        /* ! DOVE E' FINITA LO DICE IL SERVER, e con EX_AUTO e' l'unico modo di
         * saperlo: qui dentro x e y valgono ancora il -1 che si e' chiesto. */
        o->x = (int)r.x;
        o->y = (int)r.y;

        /* ! THE LONG KEY EVENT FOR EVERY WINDOW (exwin.so 0.021): a key
         * like the euro has no CP437 code and comes only that way. What the
         * program did not ask for (releases, modifiers) stops in prendi_msg.
         * An older server does not know the message and ignores it. */
        {
            WinRegione w;

            memset(&w, 0, sizeof(w));
            w.id = r.id;
            w.x  = 1;
            (void)ipc_send((unsigned int)g_server, WIN_MSG_TASTI, &w, sizeof(w));
            /* (0.043) and told when the keyboard comes and goes, for the
             * caret: the server answers at once with how it is now */
            (void)ipc_send((unsigned int)g_server, WIN_MSG_FUOCO, &w, sizeof(w));
        }
    }

    return (ExWindow)(i + 1);
}

void ex_destroy(ExWindow f)
{
    Oggetto   *o = ogg(f);
    ExWindow rh;
    int i;

    if (!o) return;
    rh = radice_h(f);           /* prima di sganciare: dopo non si trova piu' */

    for (i = 0; i < (int)g_ogg_posti; i++)
        if ((*OGG(i)).usato && (*OGG(i)).padre == f)
            ex_destroy((ExWindow)(i + 1));

    if (o->classe == CL_FINESTRA && g_server >= 0) {
        WinRegione w;
        memset(&w, 0, sizeof(w));
        w.id = o->win_id;
        (void)ipc_send((unsigned int)g_server, WIN_MSG_DISTRUGGI, &w, sizeof(w));
        if (o->pix && o->pix != o->zona) free(o->pix);
        if (o->zona) shm_chiudi((void *)o->zona);
        o->pix = o->zona = 0;
    }

    /* ! IL POSTO DELLE VOCI SI LIBERA, quello della lista e dell'area no, e la
     * differenza non e' una svista. Lista e area tengono un buffer chiesto con
     * malloc, e in un allocatore a bump liberare il POSTO senza poter liberare
     * il BUFFER vorrebbe dire perdere quella memoria a ogni giro di
     * crea-distruggi: meglio un posto che resta occupato di una perdita che
     * cresce. Le voci stanno in una tabella statica: non c'e' niente da
     * perdere, quindi il posto torna libero. */
    /* ! IL POSTO SI LIBERA, IL BUFFER RESTA ATTACCATO — e fino a oggi non si
     * liberava niente. Una finestra con dentro una lista, aperta e chiusa
     * quattro volte, esauriva i quattro posti delle liste e alla quinta la
     * lista non si apriva piu': un difetto che non da' nessun errore, si vede
     * come un elenco vuoto, e si scopre solo usando il programma a lungo.
     *
     * Il buffer non si puo' restituire — free() qui non restituisce niente —
     * quindi resta agganciato al posto, e ex_create riusa il posto CON il suo
     * buffer. Cosi' aprire e chiudere mille volte costa quanto aprire una. */
    {
        Voci  *V = voci_di(o);
        Lista *L = lista_di(o);
        Area  *A = area_di(o);
        Menu  *M = menu_di(o);

        if (V) V->usato = 0;
        if (L) L->usato = 0;
        if (A) A->usato = 0;
        if (M) M->usato = 0;
    }
    if (o->classe == CL_GRIGLIA) griglia_via(o);
    if (o->classe == CL_ALBERO) albero_via(o);
    if (g_combo_aperto == f) g_combo_aperto = 0;
    if (g_mdi_trascina == f) g_mdi_trascina = 0;
    if (g_mdi_ridim == f) g_mdi_ridim = 0;

    o->usato = 0;

    /* ! IL FUOCO NON RESTA SU QUALCOSA CHE NON C'E' PIU'. Chiudendo una
     * finestra MDI si distrugge anche il controllo che aveva i tasti: il
     * numero resterebbe scritto nella radice, e Tab ricomincerebbe da capo
     * senza che si capisca perche'. Si sposta su cio' che e' rimasto davanti. */
    {
        Oggetto *r = ogg(rh);

        if (r && r->fuoco && !ogg(r->fuoco)) {
            r->fuoco = 0;
            fuoco_avanti(rh);
        }
    }
}

void ex_set_title(ExWindow f, const char *s)
{
    Oggetto *o = ogg(f);

    if (!o || !s) return;
    testo_metti(o, s);
    if (o->classe == CL_TESTO) {
        o->cursore = (unsigned int)strlen(o->titolo);
        o->c_sel = 0;
        o->vista = 0;
    }

    if (o->classe == CL_FINESTRA && g_server >= 0) {
        WinTitolo     t;
        unsigned char m[IPC_MSG_MAX_DATA];
        unsigned int  l;

        memset(&t, 0, sizeof(t));
        t.id = o->win_id;
        l = titolo_nel_messaggio(m, &t, sizeof(t),
                                 (unsigned int)__builtin_offsetof(WinTitolo, titolo),
                                 o->titolo);
        (void)ipc_send((unsigned int)g_server, WIN_MSG_TITOLO, m, l);
    }
}

void ex_move(ExWindow f, int x, int y)
{
    Oggetto *o = ogg(f);

    if (!o) return;
    o->x = x; o->y = y;

    if (o->classe == CL_FINESTRA && g_server >= 0) {
        WinRegione w;
        w.id = o->win_id;
        w.x = (unsigned int)x; w.y = (unsigned int)y;
        w.larghezza = (unsigned int)o->w; w.altezza = (unsigned int)o->h;
        (void)ipc_send((unsigned int)g_server, WIN_MSG_SPOSTA, &w, sizeof(w));
    }
}

/* =============================================================================
 * ex_resize — cambiare misura
 *
 * ! DUE COSE DIVERSE SOTTO UN NOME SOLO, e va detto invece che nascosto. Su un
 * CONTROLLO e' un fatto compiuto: i pixel sono quelli del padre, e cambiargli
 * misura e' cambiare due numeri e la geometria di dentro. Su una FINESTRA DI
 * PRIMO LIVELLO e' una RICHIESTA: la zona di pixel la crea il server, e la
 * misura vera torna indietro con EXM_SIZE — che puo' anche essere piu'
 * piccola di quella chiesta, se non ci stava nello schermo.
 *
 * ! E QUI NON SI TOCCA o->w, apposta. Segnarsi la misura chiesta come se fosse
 * quella concessa vorrebbe dire un toolkit che disegna in un'area piu' grande
 * della zona di pixel che ha davvero — cioe' scritture oltre la fine di una
 * memoria condivisa. La misura la scrive un posto solo: rimappa(), quando la
 * zona nuova e' aperta per davvero.
 * ============================================================================= */
/* WIN_MSG_TELAIO (voce 121): see exwin.h. The size comes back as EXM_SIZE. */
void ex_window_frame(ExWindow f, int modo)
{
    Oggetto   *o = ogg(f);
    WinRegione r;

    if (!o || o->classe != CL_FINESTRA || g_server < 0 || modo < 0 || modo > 2) return;
    memset(&r, 0, sizeof(r));
    r.id = o->win_id;
    r.x  = (unsigned int)modo;
    (void)ipc_send((unsigned int)g_server, WIN_MSG_TELAIO, &r, sizeof(r));
}

void ex_resize(ExWindow f, int w, int h)
{
    Oggetto *o = ogg(f);

    if (!o || w <= 0 || h <= 0) return;

    if (o->classe == CL_FINESTRA) {
        WinRegione r;

        if (g_server < 0) return;

        /* ! SI MANDA LA MISURA E BASTA, e non si riusa WIN_MSG_SPOSTA: la
         * posizione vera la sa solo il server — se l'utente ha trascinato la
         * finestra per la barra, qui dentro c'e' ancora quella di partenza — e
         * mandarla vorrebbe dire una finestra che, ridimensionandosi, torna da
         * sola dove e' nata. */
        r.id = o->win_id;
        r.x = 0; r.y = 0;
        r.larghezza = (unsigned int)w; r.altezza = (unsigned int)h;
        (void)ipc_send((unsigned int)g_server, WIN_MSG_MISURA, &r, sizeof(r));
        return;
    }

    o->w = w;
    o->h = h;

    /* La geometria di dentro, per i controlli che ne hanno una. */
    if (o->classe == CL_TERMINALE) {
        Terminale *t = term_di(o);
        if (t) term_misura(t, (unsigned int)(w / 8), (unsigned int)(h / 16));
    } else if (o->classe == CL_LISTA) {
        Lista *L = lista_di(o);
        if (L) {
            lista_geometria(L, w, h);
            lista_segui(L);
        }
    } else if (o->classe == CL_AREA) {
        Area *A = area_di(o);
        if (A) {
            A->righe = (unsigned int)((h - AREA_BARRA) / AREA_RIGA_H);
            area_colonne(A, w);
            if (A->righe == 0) A->righe = 1;
            area_segui(A);
        }
    }
}

void ex_show(ExWindow f, int visibile)
{
    Oggetto *o = ogg(f);
    if (!o) return;
    if (visibile) { o->stile |= EX_VISIBLE; return; }
    o->stile &= ~(unsigned int)EX_VISIBLE;

    /* ! UN CONTROLLO NASCOSTO NON TIENE IL FUOCO (7 ottobre 2026): Tab non ci
     * arrivava gia' (vedi accetta_fuoco), ma chi lo aveva nel momento in cui
     * veniva nascosto se lo teneva, e i tasti finivano in una casella che non
     * si vede. Come fa ex_enable(c, 0), per la stessa ragione. */
    if (o->padre) {
        Oggetto *r = radice(f);

        o->premuto = 0;
        if (r && r->fuoco == f) fuoco_avanti(f);
    }
}

/* =============================================================================
 * VISIBILE E ATTIVO, coi nomi che uno si aspetta (7 ottobre 2026, chiesto
 * dall'utente): ex_set_visible / ex_is_visible, ex_set_enabled / ex_is_enabled.
 *
 * Sono ex_show() ed ex_enable(), che c'erano, piu' le due domande che
 * mancavano. Valgono per OGNI controllo, e tutti nascono visibili e attivi.
 *
 *   nascosto   non si disegna, non riceve clic, Tab lo salta. Esiste ancora:
 *              testo, righe, scelta restano, e ex_set_visible(c, 1) lo riporta
 *              com'era.
 *   spento     si vede, velato, con dentro quel che il programma ci mette; non
 *              si preme, non si scrive, non prende il fuoco. E' la «sola
 *              lettura» di chi usa il programma: il programma continua a
 *              poterlo cambiare con ex_set_text e le altre.
 *
 * ! IL RIDISEGNO ARRIVA DA SOLO quando il gestore del messaggio torna
 * (ex_dispatch), come per ex_set_text. Chi le chiama fuori da un gestore
 * ridisegna la finestra.
 * ============================================================================= */
void ex_set_visible(ExWindow c, int si) { ex_show(c, si); }

int ex_is_visible(ExWindow c)
{
    Oggetto *o = ogg(c);

    return (o && (o->stile & EX_VISIBLE)) ? 1 : 0;
}

void ex_enable(ExWindow c, int si);
void ex_set_enabled(ExWindow c, int si) { ex_enable(c, si); }

int ex_is_enabled(ExWindow c)
{
    Oggetto *o = ogg(c);

    return (o && !(o->stile & EX_DISABLED)) ? 1 : 0;
}

void ex_set_text(ExWindow f, const char *s) { ex_set_title(f, s); }

const char *ex_get_text(ExWindow f)
{
    Oggetto *o = ogg(f);
    return o ? o->titolo : "";
}

/* -----------------------------------------------------------------------------
 * Il ciclo dei messaggi
 * --------------------------------------------------------------------------- */
static ExWindow da_win_id(unsigned int win_id)
{
    int i;
    for (i = 0; i < (int)g_ogg_posti; i++)
        if ((*OGG(i)).usato && (*OGG(i)).classe == CL_FINESTRA &&
            (*OGG(i)).win_id == win_id) return (ExWindow)(i + 1);
    return 0;
}

/* Il controllo sotto un punto dell'area del client. */
/* =============================================================================
 * rimappa — prendere la zona di pixel nuova dopo un ridimensionamento
 *
 * ! SI APRE LA NUOVA PRIMA DI CHIUDERE LA VECCHIA, e non e' un dettaglio di
 * stile. Chiudendo per prima, un'apertura fallita lascerebbe la finestra senza
 * pixel — che non vuol dire lenta o brutta, vuol dire un puntatore nullo dentro
 * ogni disegno. Cosi' invece, quando fallisce, resta tutto com'era: la finestra
 * e' congelata ma viva, e il server ripete la notizia cinque volte al secondo.
 *
 * ! LE DUE ZONE CONVIVONO PER UN ISTANTE, ed e' proprio per questo che il nome
 * porta dentro il giro: due zone con lo stesso nome sarebbero la stessa zona.
 *
 * Rende 1 se da qui in poi si puo' disegnare nella misura nuova.
 * ============================================================================= */
static int rimappa(ExWindow f, const WinCreata *r)
{
    Oggetto      *o = ogg(f);
    ShmZona       z;
    unsigned int *vecchio;

    if (!o || o->classe != CL_FINESTRA) return 0;

    memset(&z, 0, sizeof(z));
    win_nome_zona(z.nome, r->id, r->giro);
    z.byte = r->byte;
    z.flag = 0;                     /* la crea il server, noi ci attacchiamo */

    if (shm_apri(&z) != 0) {
        /* ! -EEXIST VUOL DIRE «CE L'HO GIA'», cioe' che questa e' una
         * ripetizione e la ricevuta e' andata persa. Si risponde ridisegnando,
         * che e' anche il modo con cui la ricevuta si manda. */
        return (o->zona && (int)r->larghezza == o->w &&
                          (int)r->altezza   == o->h);
    }

    vecchio     = o->zona;
    {
        unsigned int *retro_vecchio = o->pix;
        unsigned int  passo_vecchio = o->passo_px;
        int           w_vecchio = o->w, h_vecchio = o->h;
        int           j, cw, ch;

        o->zona     = (unsigned int *)z.virt;
        o->w        = (int)r->larghezza;
        o->h        = (int)r->altezza;
        o->passo_px = r->passo / 4;
        o->pix      = retro_nuovo(o->zona, o->passo_px, (unsigned int)o->h);

        /* What was drawn stays where it was until the program redraws in the
         * new size: the part that fits is carried over, so a composition
         * before that redraw shows the old picture and not a black one. */
        if (retro_vecchio && o->pix != o->zona) {
            cw = (w_vecchio < o->w) ? w_vecchio : o->w;
            ch = (h_vecchio < o->h) ? h_vecchio : o->h;
            for (j = 0; j < ch; j++)
                memcpy(o->pix + (unsigned int)j * o->passo_px,
                       retro_vecchio + (unsigned int)j * passo_vecchio,
                       (unsigned int)cw * sizeof(unsigned int));
        }
        if (retro_vecchio && retro_vecchio != vecchio) free(retro_vecchio);
    }

    /* ! ANCHE LA POSIZIONE ARRIVA QUI DENTRO, e va presa. Il server la mette
     * nella ricevuta della misura perche' ridimensionare dall'angolo puo'
     * spostare la finestra — se non ci stava piu' nello schermo. Buttandola
     * via, la finestra saprebbe la misura nuova e la posizione vecchia, che e'
     * lo stesso ricordo sbagliato che WIN_MSG_POSTA esiste per correggere. */
    o->x = (int)r->x;
    o->y = (int)r->y;

    if (vecchio) shm_chiudi((void *)vecchio);

    /* ! LA BARRA DEI MENU LA ALLARGA IL TOOLKIT, NON L'APPLICAZIONE. E' l'unico
     * controllo la cui misura non e' una scelta di chi scrive il programma: sta
     * in cima e va da un bordo all'altro, sempre. Lasciarlo fare a ognuno
     * vorrebbe dire che chi se ne dimentica ha una barra corta con lo sfondo
     * grigio accanto, e sembra un difetto del toolkit — perche' lo sarebbe. */
    {
        int j;

        for (j = 0; j < (int)g_ogg_posti; j++)
            if ((*OGG(j)).usato && (*OGG(j)).classe == CL_MENU &&
                (*OGG(j)).padre == f)
                (*OGG(j)).w = o->w;
    }
    return 1;
}

/* =============================================================================
 * PUNTARE — dove cade il puntatore dentro un'area o una lista
 *
 * ! UNA FUNZIONE SOLA PER IL CLIC E PER IL TRASCINAMENTO. Erano lo stesso
 * calcolo scritto due volte, e la seconda copia sarebbe nata gia' sbagliata:
 * quella del clic aveva dovuto imparare, il 18 agosto, che origine() rende la
 * posizione del PADRE e che la propria va sommata. Una copia nuova non lo
 * saprebbe, e il difetto tornerebbe identico — clic su una riga, scelta di
 * un'altra.
 * ============================================================================= */
static void area_punta(Oggetto *co, int x, int y)
{
    Area *A = area_di(co);
    int   ox, oy;
    unsigned int r, c;

    if (!A) return;

    origine(co, &ox, &oy);
    ox += co->x;
    oy += co->y;

    /* Sopra la prima riga si punta la prima: trascinando all'insu' il cursore
     * deve fermarsi in cima, non saltare in fondo per un numero negativo che
     * diventa enorme da senza segno. */
    r = ((int)y - oy - 2 < 0) ? A->top
                              : A->top + (unsigned int)(((int)y - oy - 2) / AREA_RIGA_H);
    {
        int dx = (int)x - ox - 2 - area_margine(A);   /* a click on a number: column 0 */

        c = (dx < 0) ? A->left : A->left + (unsigned int)(dx / AREA_CAR_W);
    }

    if (r >= A->n) r = A->n - 1;
    A->cy = r;
    A->cx = area_vbyte(A, area_riga(A, r), c);  /* the column, as a byte */
    area_segui(A);
}

/* =============================================================================
 * THE SCROLL BARS OF A TEXT AREA (30 September 2026, asked for exide's source)
 *
 * ! ALWAYS THERE, both of them, and not only when the text overflows: a bar
 * that appears when the text grows would change how many columns fit while
 * the user types, and the line under the caret would jump. The space is
 * taken once, at creation (AREA_BARRA off rows and columns).
 *
 * They move the VIEW (top, left), not the caret, as scroll bars do in every
 * editor: the arrows by one line (four columns), the gutter by a page, the
 * thumb by dragging. The geometry is the same as the "scorrimento" control's.
 * ============================================================================= */
static void barra_geo(int lun, int sp, unsigned int massimo, unsigned int pagina,
                      unsigned int valore, int *gola, int *cp, int *cl)
{
    unsigned int ampiezza = massimo + pagina;
    int tot = lun - 2 * sp;

    if (tot < 8) tot = 8;
    *gola = tot;
    *cl = (ampiezza > 0) ? (int)((unsigned int)tot * pagina / ampiezza) : tot;
    if (*cl < 8)   *cl = 8;
    if (*cl > tot) *cl = tot;
    if (valore > massimo) valore = massimo;
    *cp = massimo ? (int)((unsigned int)(tot - *cl) * valore / massimo) : 0;
}

static void barra_disegna(ExWindow f, int x, int y, int lun, int sp, int oriz,
                          unsigned int massimo, unsigned int pagina, unsigned int valore)
{
    int gola, cp, cl;

    barra_geo(lun, sp, massimo, pagina, valore, &gola, &cp, &cl);
    if (oriz) {
        ex_fill_rect(f, x, y, lun, sp, TC.scorri_fondo);
        tasto_tema(f, x, y, sp, sp, 0);
        triangolino(f, x + 3, y + 3, sp - 6, 2, TC.testo);
        tasto_tema(f, x + lun - sp, y, sp, sp, 0);
        triangolino(f, x + lun - sp + 3, y + 3, sp - 6, 3, TC.testo);
        tasto_tema(f, x + sp + cp, y, cl, sp, 0);
    } else {
        ex_fill_rect(f, x, y, sp, lun, TC.scorri_fondo);
        tasto_tema(f, x, y, sp, sp, 0);
        triangolino(f, x + 3, y + 3, sp - 6, 0, TC.testo);
        tasto_tema(f, x, y + lun - sp, sp, sp, 0);
        triangolino(f, x + 3, y + lun - sp + 3, sp - 6, 1, TC.testo);
        tasto_tema(f, x, y + sp + cp, sp, cl, 0);
    }
}

/* How far the view can go: rows past the page, and columns past the longest
 * line (plus one, for the caret after the last character). */
static void area_massimi(Area *A, unsigned int *mv, unsigned int *mo)
{
    unsigned int i, lunga = 0;

    for (i = 0; i < A->n; i++) {
        unsigned int l = A->tab > 1 ? area_vcol(A, area_riga(A, i), area_lung(A, i)) : area_lung(A, i);
        if (l > lunga) lunga = l;
    }
    *mv = (A->n > A->righe) ? A->n - A->righe : 0;
    *mo = (lunga + 1 > A->cols) ? lunga + 1 - A->cols : 0;
}

static void area_barre_disegna(const Oggetto *o, Area *A, int x, int y)
{
    unsigned int mv, mo;
    int bx = x + o->w - AREA_BARRA - 1, hy = y + o->h - AREA_BARRA - 1;

    if (!A) return;
    area_massimi(A, &mv, &mo);
    barra_disegna(o->padre, bx, y + 1, o->h - AREA_BARRA - 2, AREA_BARRA, 0, mv, A->righe, A->top);
    barra_disegna(o->padre, x + 1, hy, o->w - AREA_BARRA - 2, AREA_BARRA, 1, mo, A->cols, A->left);
    ex_fill_rect(o->padre, bx, hy, AREA_BARRA, AREA_BARRA, TC.fondo);
}

/* A press on a bar: 1 if it was on one (the view moved, or a drag began). */
static int area_barra_clic(Oggetto *co, int x, int y)
{
    Area *A = area_di(co);
    int   ox, oy, lx, ly, vert, pos, lun, gola, cp, cl;
    unsigned int mv, mo, massimo, pagina, *val, passo;

    if (!A) return 0;
    origine(co, &ox, &oy);
    lx = x - (ox + co->x);
    ly = y - (oy + co->y);
    vert = (lx >= co->w - AREA_BARRA - 1 && ly < co->h - AREA_BARRA - 1);
    if (!vert && !(ly >= co->h - AREA_BARRA - 1 && lx < co->w - AREA_BARRA - 1))
        return (lx >= co->w - AREA_BARRA - 1 && ly >= co->h - AREA_BARRA - 1);

    area_massimi(A, &mv, &mo);
    if (vert) { pos = ly - 1; lun = co->h - AREA_BARRA - 2; massimo = mv; pagina = A->righe; val = &A->top;  passo = 1; }
    else      { pos = lx - 1; lun = co->w - AREA_BARRA - 2; massimo = mo; pagina = A->cols;  val = &A->left; passo = 4; }
    barra_geo(lun, AREA_BARRA, massimo, pagina, *val, &gola, &cp, &cl);

    if (pos < AREA_BARRA)                       *val = (*val > passo) ? *val - passo : 0;
    else if (pos >= lun - AREA_BARRA)           *val += passo;
    else if (pos < AREA_BARRA + cp)             *val = (*val > pagina) ? *val - pagina : 0;
    else if (pos >= AREA_BARRA + cp + cl)       *val += pagina;
    else { g_area_barra = vert ? 1 : 2; g_area_presa = pos - AREA_BARRA - cp; }
    if (*val > massimo) *val = massimo;
    return 1;
}

/* The thumb dragged: the view follows the pointer. */
static void area_barra_trascina(Oggetto *co, int x, int y)
{
    Area *A = area_di(co);
    int   ox, oy, pos, lun, gola, cp, cl, libero, nuovo;
    unsigned int mv, mo, massimo, pagina, *val;

    if (!A || !g_area_barra) return;
    origine(co, &ox, &oy);
    area_massimi(A, &mv, &mo);
    if (g_area_barra == 1) { pos = y - (oy + co->y) - 1; lun = co->h - AREA_BARRA - 2; massimo = mv; pagina = A->righe; val = &A->top; }
    else                   { pos = x - (ox + co->x) - 1; lun = co->w - AREA_BARRA - 2; massimo = mo; pagina = A->cols;  val = &A->left; }
    barra_geo(lun, AREA_BARRA, massimo, pagina, *val, &gola, &cp, &cl);
    libero = gola - cl;
    if (libero <= 0 || massimo == 0) { *val = 0; return; }
    nuovo = pos - AREA_BARRA - g_area_presa;
    if (nuovo < 0) nuovo = 0;
    if (nuovo > libero) nuovo = libero;
    *val = (unsigned int)((long)nuovo * (long)massimo / libero);
}

/* Una riga sola scelta, quella del cursore: e' quel che fanno il clic
 * semplice e le frecce in una lista a scelta multipla. */
static void lista_uno(Lista *L)
{
    if (!L || !L->multi) return;
    memset(L->segni, 0, L->n);
    if (L->sel < L->n) L->segni[L->sel] = 1;
    L->ancora = L->sel;
}

/* Il clic su una riga di una lista a scelta multipla, coi modificatori:
 * Ctrl aggiunge o toglie, Shift prende l'intervallo dall'ancora, niente
 * sceglie quella sola — tranne se era gia' fra le scelte: allora il gruppo
 * resta, perche' e' cosi' che lo si trascina via tutto insieme. */
static void lista_clic_multi(Lista *L, unsigned int mod)
{
    unsigned int a, b, i;

    if (!L || !L->multi || L->sel >= L->n) return;
    if (mod & KBD_MOD_CTRL) {
        L->segni[L->sel] = (unsigned char)!L->segni[L->sel];
        L->ancora = L->sel;
    } else if (mod & KBD_MOD_SHIFT) {
        a = L->ancora < L->sel ? L->ancora : L->sel;
        b = L->ancora < L->sel ? L->sel : L->ancora;
        memset(L->segni, 0, L->n);
        for (i = a; i <= b && i < L->n; i++) L->segni[i] = 1;
    } else if (!L->segni[L->sel]) {
        lista_uno(L);
    }
}

/* (0.039) the item under (ex, ey), window coordinates: -1 on empty space.
 * In the icon view a cell, in rows the row (x does not count). */
static int lista_voce_xy(Oggetto *co, Lista *L, int ex, int ey)
{
    int ox, oy, lx, ly;
    unsigned int r;

    if (!L || L->n == 0) return -1;
    origine(co, &ox, &oy);
    lx = ex - (ox + co->x) - 2;
    ly = ey - (oy + co->y) - 2;
    if (ly < 0 || lx < 0) return -1;
    if (!L->vista) {
        r = L->primo + (unsigned int)(ly / LISTA_RIGA_H);
    } else {
        unsigned int c = (unsigned int)(lx / lista_cella_w(L));

        if (c >= L->colonne) return -1;
        r = (L->primo + (unsigned int)(ly / lista_alto(L))) * L->colonne + c;
    }
    return r < L->n ? (int)r : -1;
}

int ex_list_item_at(ExWindow f, int x, int y)
{
    Oggetto *co = ogg(f);

    return co ? lista_voce_xy(co, lista_di(co), x, y) : -1;
}

static void lista_punta(Oggetto *co, int x, int y)
{
    Lista *L = lista_di(co);
    int    ox, oy;
    unsigned int r;

    if (!L || L->n == 0) return;
    if (L->vista) {
        int i = lista_voce_xy(co, L, x, y);

        if (i >= 0) { L->sel = (unsigned int)i; lista_segui(L); }
        return;
    }

    origine(co, &ox, &oy);
    oy += co->y;
    (void)ox;

    r = ((int)y - oy - 2 < 0) ? L->primo
                              : L->primo + (unsigned int)(((int)y - oy - 2) / LISTA_RIGA_H);
    if (r < L->n) { L->sel = r; lista_segui(L); }
}

/* In quale colonna della riga e' caduto il clic. Il testo comincia a +4: e'
 * dove lo scrive il disegno della lista, e i due posti vanno d'accordo o il
 * segno «+» dell'albero si preme un carattere piu' in la'. */
static int lista_colonna(Oggetto *co, int x)
{
    int ox, oy, c;

    origine(co, &ox, &oy);
    ox += co->x;

    c = (x - ox - 4) / LISTA_CAR_W;
    return (c < 0) ? 0 : c;
}

/* =============================================================================
 * THE RUBBER BAND (0.038, voce 129)
 *
 * Pressed in a multiple-choice list on the empty space under the rows, or on
 * a row from column elastico_col - 1 on (the file manager: Tipo, Dimensione,
 * Data - the name keeps dragging the rows away), a dashed rectangle follows
 * the pointer and every row it touches is chosen; with Ctrl the rows chosen
 * before stay. Past the top or the bottom the list scrolls. A press that
 * does not move is the click it always was: on a row it chooses the row (a
 * double click there still opens), on the empty space it clears the choice.
 * ============================================================================= */
static int elastico_parte(Oggetto *co, Lista *L, int ex, int ey, unsigned int mod)
{
    int          ox, oy, ly;
    unsigned int r;

    if (!L || !L->multi) return 0;
    origine(co, &ox, &oy);
    ox += co->x; oy += co->y;
    ly = ey - oy;
    if (L->vista) {
        /* (0.039) icons: only from the space between them, a cell drags */
        if (lista_voce_xy(co, L, ex, ey) >= 0) return 0;
        r = L->n;
    } else
    r  = (ly - 2 < 0) ? L->primo : L->primo + (unsigned int)((ly - 2) / LISTA_RIGA_H);
    if (r < L->n && r < L->primo + L->righe) {
        /* the column of the TEXT: the icon lane, when there is one, is two
         * characters before it (see the drawing of CL_LISTA) */
        int c = lista_colonna(co, ex);
        unsigned int i;

        for (i = 0; i < L->n; i++) if (L->ic[i]) { c -= LISTA_ICONA_CAR; break; }
        if (L->elastico_col <= 0 || c < L->elastico_col - 1) return 0;
    }
    free(g_el_base);
    g_el_base = (unsigned char *)malloc(L->n ? L->n : 1);
    if (!g_el_base) return 0;
    memcpy(g_el_base, L->segni, L->n);
    g_el_base_n = L->n;
    g_el_attivo = 1;
    g_el_mosso  = 0;
    g_el_mod    = mod;
    g_el_riga   = r;
    g_el_ax = ex - ox;
    g_el_ay = (ly - 2) + (int)L->primo * lista_alto(L);
    g_el_px = ex - ox;
    g_el_py = ly;
    return 1;
}

/* the rows between the anchor and the pointer, on top of the base */
/* (0.039) icons: every cell the rectangle touches, in content coordinates */
static void elastico_celle(Lista *L)
{
    int x0 = g_el_ax - 2, x1 = g_el_px - 2;
    int y0 = g_el_ay, y1 = (g_el_py - 2) + (int)L->primo * lista_alto(L), t;
    int cw = lista_cella_w(L), ch = lista_alto(L);
    unsigned int i, primo = L->n, ultimo = L->n;

    if (x0 > x1) { t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { t = y0; y0 = y1; y1 = t; }
    if ((g_el_mod & KBD_MOD_CTRL) && g_el_base_n == L->n) memcpy(L->segni, g_el_base, L->n);
    else                                                  memset(L->segni, 0, L->n);
    for (i = 0; i < L->n && L->colonne; i++) {
        int cx = (int)(i % L->colonne) * cw, cy = (int)(i / L->colonne) * ch;

        if (cx + cw - 4 < x0 || cx + 4 > x1 || cy + ch - 2 < y0 || cy + 2 > y1) continue;
        L->segni[i] = 1;
        if (primo == L->n) primo = i;
        ultimo = i;
    }
    if (primo == L->n) return;
    L->ancora = primo;
    L->sel    = ultimo;
}

static void elastico_righe(Lista *L)
{
    int a = g_el_ay, b = (g_el_py - 2) + (int)(L->primo * LISTA_RIGA_H), t;
    unsigned int r0, r1, i;

    if (L->vista) { elastico_celle(L); return; }

    if (a > b) { t = a; a = b; b = t; }
    if (a < 0) a = 0;
    if ((g_el_mod & KBD_MOD_CTRL) && g_el_base_n == L->n) memcpy(L->segni, g_el_base, L->n);
    else                                                  memset(L->segni, 0, L->n);
    if (b < 0 || L->n == 0) return;
    r0 = (unsigned int)a / LISTA_RIGA_H;
    r1 = (unsigned int)b / LISTA_RIGA_H;
    if (r0 >= L->n) return;
    if (r1 >= L->n) r1 = L->n - 1;
    for (i = r0; i <= r1; i++) L->segni[i] = 1;
    /* the cursor row is the one on the pointer's side, the anchor the other */
    if (g_el_ay <= (g_el_py - 2) + (int)(L->primo * LISTA_RIGA_H)) { L->sel = r1; L->ancora = r0; }
    else                                                            { L->sel = r0; L->ancora = r1; }
}

static void elastico_muovi(Oggetto *co, Lista *L, int ex, int ey)
{
    int ox, oy;

    origine(co, &ox, &oy);
    ox += co->x; oy += co->y;
    if (!g_el_mosso && abs(ex - ox - g_el_ax) < 4 &&
        abs((ey - oy - 2) + (int)L->primo * lista_alto(L) - g_el_ay) < 4) return;
    g_el_mosso = 1;
    g_el_px = ex - ox;
    g_el_py = ey - oy;
    /* past an edge the list scrolls a row per movement */
    if (g_el_py < 2 && L->primo > 0) L->primo--;
    else if (g_el_py > co->h - 2 && L->primo + L->righe < lista_linee(L)) L->primo++;
    elastico_righe(L);
}

static void elastico_fine(void)
{
    g_el_attivo = 0;
    free(g_el_base);
    g_el_base = 0;
    g_el_base_n = 0;
}

/* a dashed line, three dark and three light: one colour alone vanishes on
 * the rows it has just chosen (black on the blue of the choice) */
static void elastico_tratto(ExWindow f, int x, int y, int lung, int oriz, unsigned int c)
{
    int i;

    for (i = 0; i < lung; i += 3) {
        int          l = lung - i < 3 ? lung - i : 3;
        unsigned int k = ((i / 3) & 1) ? EX_WHITE : c;

        if (oriz) ex_fill_rect(f, x + i, y, l, 1, k);
        else      ex_fill_rect(f, x, y + i, 1, l, k);
    }
}

/* the lit row under the pointer while rows travel: 1 if it changed */
static int meta_aggiorna(ExWindow f, ExWindow sorgente, int ex, int ey)
{
    ExWindow     dove = ex ? controllo_in(f, ex, ey) : 0;
    Oggetto     *od   = ogg(dove);
    Lista       *L    = od ? lista_di(od) : 0;
    ExWindow     nuova = 0;
    unsigned int riga = 0;

    if (L && L->accetta && dove != sorgente) {
        int r = lista_voce_xy(od, L, ex, ey);

        if (r >= 0) { nuova = dove; riga = (unsigned int)r; }
    }
    if (nuova == g_meta_lista && riga == g_meta_riga) return 0;
    g_meta_lista = nuova;
    g_meta_riga  = riga;
    g_meta_t     = uptime_ms();
    g_meta_detto = 0;
    return 1;
}

static void elastico_disegna(Oggetto *o, Lista *L, int x, int y)
{
    int x0 = g_el_ax, y0 = g_el_ay - (int)L->primo * lista_alto(L) + 2;
    int x1 = g_el_px, y1 = g_el_py, t;
    int dx = o->w - 3 - (lista_linee(L) > L->righe ? AREA_BARRA : 0), dy = o->h - 3;

    if (x0 > x1) { t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { t = y0; y0 = y1; y1 = t; }
    if (x0 < 2) x0 = 2;
    if (y0 < 2) y0 = 2;
    if (x1 > dx) x1 = dx;
    if (y1 > dy) y1 = dy;
    if (x1 < x0 || y1 < y0) return;
    elastico_tratto(o->padre, x + x0, y + y0, x1 - x0 + 1, 1, TC.campo_testo);
    elastico_tratto(o->padre, x + x0, y + y1, x1 - x0 + 1, 1, TC.campo_testo);
    elastico_tratto(o->padre, x + x0, y + y0, y1 - y0 + 1, 0, TC.campo_testo);
    elastico_tratto(o->padre, x + x1, y + y0, y1 - y0 + 1, 0, TC.campo_testo);
}

/* =============================================================================
 * LA BARRA DI SCORRIMENTO DI UNA LISTA (23 ottobre 2026, l'utente: nel
 * pannello Video «non si puo' scorrere usando il solo mouse»)
 *
 * ! C'E' SOLO QUANDO LE RIGHE NON CI STANNO, al contrario dell'area di testo
 * che la tiene sempre: li' comparire mentre si scrive farebbe saltare le
 * colonne sotto il cursore, qui le righe le mette il programma e non chi
 * guarda. Una lista che ci sta tutta resta com'era, larga quanto prima.
 *
 * Muove la VISTA (primo), non la scelta, come la rotella: le frecce di una
 * riga, la gola di una pagina, il cursore trascinandolo. La geometria e il
 * disegno sono quelli delle barre dell'area (barra_geo, barra_disegna).
 * ============================================================================= */
static unsigned int lista_barra_max(const Lista *L)
{
    return (L && lista_linee(L) > L->righe) ? lista_linee(L) - L->righe : 0;
}

static void lista_barra_disegna(const Oggetto *o, Lista *L, int x, int y)
{
    if (!L || lista_linee(L) <= L->righe) return;
    barra_disegna(o->padre, x + o->w - AREA_BARRA - 1, y + 1, o->h - 2, AREA_BARRA, 0,
                  lista_barra_max(L), L->righe, L->primo);
}

/* Un clic sulla barra: 1 se era li' (la vista si e' mossa, o si e' preso il
 * cursore), e allora non sceglie nessuna riga. */
static int lista_barra_clic(Oggetto *co, int x, int y)
{
    Lista *L = lista_di(co);
    int    ox, oy, pos, lun, gola, cp, cl;
    unsigned int massimo;

    if (!L || lista_linee(L) <= L->righe) return 0;
    origine(co, &ox, &oy);
    if (x - (ox + co->x) < co->w - AREA_BARRA - 1) return 0;

    pos = y - (oy + co->y) - 1;
    lun = co->h - 2;
    massimo = lista_barra_max(L);
    barra_geo(lun, AREA_BARRA, massimo, L->righe, L->primo, &gola, &cp, &cl);

    if (pos < AREA_BARRA)                   L->primo = L->primo ? L->primo - 1 : 0;
    else if (pos >= lun - AREA_BARRA)       L->primo++;
    else if (pos < AREA_BARRA + cp)         L->primo = L->primo > L->righe ? L->primo - L->righe : 0;
    else if (pos >= AREA_BARRA + cp + cl)   L->primo += L->righe;
    else { g_lista_barra = 1; g_lista_presa = pos - AREA_BARRA - cp; }
    if (L->primo > massimo) L->primo = massimo;
    return 1;
}

/* Il cursore trascinato: la vista segue il puntatore. */
static void lista_barra_trascina(Oggetto *co, int y)
{
    Lista *L = lista_di(co);
    int    ox, oy, gola, cp, cl, libero, nuovo;
    unsigned int massimo;

    if (!L || !g_lista_barra) return;
    origine(co, &ox, &oy);
    massimo = lista_barra_max(L);
    barra_geo(co->h - 2, AREA_BARRA, massimo, L->righe, L->primo, &gola, &cp, &cl);
    libero = gola - cl;
    if (libero <= 0 || massimo == 0) { L->primo = 0; return; }
    nuovo = y - (oy + co->y) - 1 - AREA_BARRA - g_lista_presa;
    if (nuovo < 0) nuovo = 0;
    if (nuovo > libero) nuovo = libero;
    L->primo = (unsigned int)((long)nuovo * (long)massimo / libero);
}

/* ! QUEL CHE SI VEDE SI PUO' TOCCARE, E QUEL CHE E' COPERTO NO. Un controllo
 * dentro una finestra MDI si raggiunge solo se QUELLA finestra e' quella davanti
 * nel punto in cui si e' cliccato, e solo dentro la sua area del client: un
 * pulsante di una finestra dietro, o la meta' di un pulsante che sporge fuori
 * dal telaio, si vedono tagliati e non si devono poter premere. Senza questo
 * controllo il clic passerebbe ATTRAVERSO le finestre, che e' il difetto che si
 * nota per primo e si spiega per ultimo. */
static int mdi_toccabile(Oggetto *o, ExWindow padre, int x, int y)
{
    ExWindow mio = mdi_di((ExWindow)(o->maniglia));
    Oggetto   *f;
    int        cx, cy, cw, ch;

    if (mio == 0) return 1;                 /* non sta in un MDI: sempre */

    f = ogg(mio);
    if (!f) return 0;
    if (mdi_figlio_in(f->padre, x, y) != mio) return 0;   /* ce n'e' una sopra */

    (void)padre;
    mdi_client(f, &cx, &cy, &cw, &ch);
    return x >= cx && x < cx + cw && y >= cy && y < cy + ch;
}

static ExWindow controllo_in(ExWindow padre, int x, int y);

/* Muove `*primo` di `passo` restando fra 0 e `n - visibili`. Rende 1 se si
 * e' mosso. */
static int rotella_sposta(unsigned int *primo, int passo,
                          unsigned int n, unsigned int visibili)
{
    long v = (long)*primo + passo;
    long max = (n > visibili) ? (long)(n - visibili) : 0;

    if (v > max) v = max;
    if (v < 0) v = 0;
    if ((unsigned int)v == *primo) return 0;
    *primo = (unsigned int)v;
    return 1;
}

/* =============================================================================
 * ! LA ROTELLA LA USA PRIMA IL CONTROLLO SOTTO IL PUNTATORE (28 settembre
 * 2026), e l'applicazione la riceve solo se nessuno l'ha presa: una lista o
 * un'area di testo scorrono da sole, come scorrono da sole con PagGiu', e una
 * finestra fatta di controlli non deve scrivere una riga per averla. Si
 * sposta la VISTA, non la scelta ne' il cursore: guardare piu' in basso non
 * e' scegliere. Una barra di scorrimento invece e' il documento
 * dell'applicazione, e si muove come col trascinamento: EXM_COMMAND.
 * Rende 1 se l'ha presa.
 * ============================================================================= */
static int rotella_controllo(ExWindow f, int x, int y, int scatti)
{
    Oggetto *o = ogg(controllo_in(f, x, y));
    int      passo = scatti * EX_WHEEL_LINES;

    if (!o || scatti == 0) return 0;

    /* (0.046) the wheel to a terminal's program that asked for the mouse:
     * xterm's buttons 4 (64, up) and 5 (65, down), one per notch */
    if (o->classe == CL_TERMINALE) {
        Terminale   *t = term_di(o);
        unsigned int k;
        int          n;

        if (!t || !t->mouse) return 0;
        k = term_cella(o, t, x, y);
        for (n = scatti < 0 ? -scatti : scatti; n > 0; n--)
            term_mouse_manda(t, k, scatti > 0 ? 65u : 64u, 0);
        return 1;
    }

    if (o->classe == CL_LISTA) {
        Lista *L = lista_di(o);
        return L ? rotella_sposta(&L->primo, passo, lista_linee(L), L->righe) || 1 : 0;
    }
    if (o->classe == CL_AREA) {
        Area *A = area_di(o);
        return A ? rotella_sposta(&A->top, passo, A->n, A->righe) || 1 : 0;
    }
    if (o->classe == CL_GRIGLIA) return griglia_rotella(o, passo) || 1;
    if (o->classe == CL_ALBERO) return albero_rotella(o, passo) || 1;
    if (o->classe == CL_SCORRI) {
        unsigned int prima = o->valore;
        scorri_muovi(o, passo);
        if (o->valore != prima)
            manda_comando((ExWindow)(o->maniglia), o->id, (long)o->valore);
        return 1;
    }
    return 0;
}

static ExWindow controllo_in(ExWindow padre, int x, int y)
{
    int i;

    for (i = (int)g_ogg_posti - 1; i >= 0; i--) {
        Oggetto *o = &(*OGG(i));
        int ox, oy;

        if (!o->usato || o->padre == 0 || !(o->stile & EX_VISIBLE)) continue;
        if (o->stile & EX_DISABLED) continue;     /* spento: il clic non e' suo */
        if (radice((ExWindow)(i + 1)) != ogg(padre)) continue;
        if (o->classe == CL_RIQUADRO || o->classe == CL_SEPARATORE ||
            o->classe == CL_ETICHETTA || o->classe == CL_INTESTAZIONE) continue;
        /* Il contenitore e le finestre figlie li tratta mdi_clic, prima di qui:
         * se arrivassero fin qui si prenderebbero il clic al posto dei loro
         * stessi controlli. */
        if (o->classe == CL_MDI || o->classe == CL_MDIFIGLIO) continue;
        if (!mdi_toccabile(o, padre, x, y)) continue;

        origine(o, &ox, &oy);
        if (x >= ox + o->x && x < ox + o->x + o->w &&
            y >= oy + o->y && y < oy + o->y + o->h)
            return (ExWindow)(i + 1);
    }
    return 0;
}

/* -----------------------------------------------------------------------------
 * Le modifiche al testo dentro l'area
 *
 * ! OGNI MODIFICA PASSA DI QUI, E QUI SI SEGNANO DUE COSE INSIEME: che il testo
 * e' cambiato e da quale riga la catena dei colori non vale piu'. Erano cinque
 * `A->modificato = 1` sparsi; con la colorazione sarebbero diventati cinque
 * posti in cui ricordarsi anche dell'altra meta', e il quinto che se ne
 * dimentica da' un commento colorato a meta' che nessuno sa spiegare.
 * --------------------------------------------------------------------------- */
static void area_tocca(Area *A, unsigned int prima_riga)
{
    A->modificato = 1;
    if (A->stati_validi > prima_riga) A->stati_validi = prima_riga;
}

static void area_inserisci(Area *A, char c)
{
    unsigned int l = area_lung(A, A->cy), i;
    char        *r;

    if (!area_col_posto(A, l + 1)) return;  /* no memory: the key is ignored */
    r = area_riga(A, A->cy);

    for (i = l + 1; i > A->cx; i--) r[i] = r[i - 1];
    r[A->cx] = c;
    A->cx++;
    area_tocca(A, A->cy);
}

static void area_spezza(Area *A)
{
    unsigned int i;

    if (!area_righe_posto(A)) return;

    for (i = A->n; i > A->cy + 1; i--)
        strcpy(area_riga(A, i), area_riga(A, i - 1));

    strcpy(area_riga(A, A->cy + 1), area_riga(A, A->cy) + A->cx);
    area_riga(A, A->cy)[A->cx] = '\0';

    A->n++;
    A->cy++;
    A->cx = 0;
    area_tocca(A, A->cy - 1);
}

/* Toglie il carattere PRIMA del cursore; a inizio riga unisce con quella
 * sopra, che e' quello che ci si aspetta da un Backspace. */
static void area_indietro(Area *A)
{
    unsigned int i;

    if (A->cx > 0) {
        char        *r = area_riga(A, A->cy);
        unsigned int l = area_lung(A, A->cy);
        unsigned int da = u8_prima(r, A->cx), k = A->cx - da;

        for (i = da; i + k <= l; i++) r[i] = r[i + k];   /* the whole letter */
        A->cx = da;
        area_tocca(A, A->cy);
        return;
    }
    if (A->cy == 0) return;

    {
        unsigned int sopra = area_lung(A, A->cy - 1);

        if (!area_col_posto(A, sopra + area_lung(A, A->cy))) return;

        strcat(area_riga(A, A->cy - 1), area_riga(A, A->cy));
        for (i = A->cy; i + 1 < A->n; i++)
            strcpy(area_riga(A, i), area_riga(A, i + 1));
        A->n--;
        A->cy--;
        A->cx = sopra;
        area_tocca(A, A->cy);
    }
}

/* Toglie il carattere SOTTO il cursore: e' il Backspace della riga dopo. */
static void area_avanti(Area *A)
{
    if (A->cx < area_lung(A, A->cy)) {
        char        *r = area_riga(A, A->cy);
        unsigned int i, l = area_lung(A, A->cy), k = u8_dopo(r, A->cx) - A->cx;

        for (i = A->cx; i + k <= l; i++) r[i] = r[i + k];
        area_tocca(A, A->cy);
        return;
    }
    if (A->cy + 1 >= A->n) return;

    A->cy++;
    A->cx = 0;
    area_indietro(A);
}

/* =============================================================================
 * LA SELEZIONE — l'ancora, il testo in mezzo, e cosa se ne fa
 *
 * ! LE COORDINATE SI ORDINANO QUANDO SERVONO, NON QUANDO SI POSANO. Un'ancora
 * puo' stare dopo il cursore (si e' selezionato all'indietro) e va benissimo:
 * ordinarle subito farebbe perdere da che parte si sta allargando.
 * ============================================================================= */
static int area_sel_ordina(Area *A, unsigned int *y1, unsigned int *x1,
                           unsigned int *y2, unsigned int *x2)
{
    if (!A->sel) return 0;
    if (A->ay == A->cy && A->ax == A->cx) return 0;     /* vuota */

    if (A->ay < A->cy || (A->ay == A->cy && A->ax < A->cx)) {
        *y1 = A->ay; *x1 = A->ax; *y2 = A->cy; *x2 = A->cx;
    } else {
        *y1 = A->cy; *x1 = A->cx; *y2 = A->ay; *x2 = A->ax;
    }
    return 1;
}

/* Rende quanti byte ha messo negli appunti, 0 se non c'era niente. */
static unsigned int area_sel_copia(Area *A)
{
    unsigned int y1, x1, y2, x2, y, n = 0, posti = 0;
    char        *b = 0;

    if (!area_sel_ordina(A, &y1, &x1, &y2, &x2)) return 0;

    /* the whole selection, as long as it is: the server has no ceiling */
    for (y = y1; y <= y2 && y < A->n; y++) posti += area_lung(A, y) + 1;
    b = (char *)malloc(posti + 1);
    if (!b) return 0;

    for (y = y1; y <= y2 && y < A->n; y++) {
        const char  *r = area_riga(A, y);
        unsigned int l = area_lung(A, y);
        unsigned int da = (y == y1) ? x1 : 0;
        unsigned int a  = (y == y2) ? x2 : l;

        if (da > l) da = l;
        if (a  > l) a  = l;

        while (da < a) b[n++] = r[da++];
        if (y < y2) b[n++] = '\n';
    }

    n = n ? ex_clipboard_set(b, n) : 0;
    free(b);
    return n;
}

static void area_sel_via(Area *A)
{
    unsigned int y1, x1, y2, x2, i;

    if (!area_sel_ordina(A, &y1, &x1, &y2, &x2)) return;

    /* ! SI CANCELLA DALLA FINE VERSO L'INIZIO USANDO IL Backspace CHE C'E'
     * GIA'. Riscrivere la cancellazione di un intervallo vorrebbe dire una
     * seconda attuazione dell'unione fra due righe — e le due divergerebbero
     * al primo caso limite (una riga piena, l'ultima riga, il testo vuoto). */
    A->cy = y2; A->cx = x2;
    A->sel = 0;

    while (A->cy > y1 || A->cx > x1) {
        unsigned int py = A->cy, px = A->cx;

        area_indietro(A);
        if (A->cy == py && A->cx == px) break;   /* non si e' mosso: basta */
    }

    /* Le righe possono essere sparite sotto i piedi al cursore. */
    if (A->cy >= A->n) A->cy = A->n ? A->n - 1 : 0;
    if (A->cx > area_lung(A, A->cy)) A->cx = area_lung(A, A->cy);
    (void)i;
}

static unsigned int area_incolla(Area *A)
{
    unsigned int n = 0, i;
    char        *t = ex_clipboard_take(&n);

    if (!t) return 0;
    if (n) {
        area_sel_via(A);
        for (i = 0; i < n; i++) {
            if (t[i] == '\n')      area_spezza(A);
            else if (t[i] != '\r') area_inserisci(A, t[i]);
        }
        area_segui(A);
    }
    free(t);
    return n;
}

/* ! L'ANCORA SI POSA QUANDO SI COMINCIA A TENERE Shift, E SI TOGLIE QUANDO SI
 * MUOVE SENZA. E' l'unica regola che non stupisce: una freccia normale
 * cancella la selezione — come dappertutto — e una col Shift la allarga da
 * dove si era. */
static void area_ancora(Area *A, int con_shift)
{
    if (!con_shift) { A->sel = 0; return; }
    if (!A->sel) { A->sel = 1; A->ax = A->cx; A->ay = A->cy; }
}

static int area_tasto(Area *A, unsigned int k)
{
    unsigned int passo = A->righe ? A->righe : 1;
    unsigned int c = k & KBD_KEY_MASK;
    int muove = (c == KBD_K_UP   || c == KBD_K_DOWN || c == KBD_K_LEFT ||
                 c == KBD_K_RIGHT || c == KBD_K_HOME || c == KBD_K_END  ||
                 c == KBD_K_PGUP || c == KBD_K_PGDN);

    /* ! CHI SCRIVE SU UNA SELEZIONE LA SOSTITUISCE, e non ci scrive dentro:
     * battere una lettera con del testo scelto lo cancella e mette la lettera
     * al suo posto. E' quello che fa qualunque editor, ed e' anche l'unica
     * cosa che non lascia il testo in uno stato che nessuno ha chiesto. */
    if (A->sel && !muove &&
        (c == '\b' || c == KBD_K_DEL || c == '\n' || c == '\r' ||
         c == '\t' || c == KBD_K_UNICODE || (c >= 0x20 && c != 0x7F && c < 0x100))) {
        area_sel_via(A);
        if (c == '\b' || c == KBD_K_DEL) { area_segui(A); return 1; }
    }

    if (muove) area_ancora(A, (k & KBD_MOD_SHIFT) != 0);
    else       A->sel = 0;

    /* ! UP AND DOWN KEEP THE COLUMN, not the byte: on a line with accented
     * letters the same byte is further left, or inside a letter. */
    if (c == KBD_K_UP || c == KBD_K_DOWN || c == KBD_K_PGUP || c == KBD_K_PGDN) {
        unsigned int col = area_colonna(A, A->cy, A->cx);

        if (c == KBD_K_UP   && A->cy > 0)        A->cy--;
        if (c == KBD_K_DOWN && A->cy + 1 < A->n) A->cy++;
        if (c == KBD_K_PGUP) A->cy = (A->cy > passo) ? A->cy - passo : 0;
        if (c == KBD_K_PGDN) {
            A->cy += passo;
            if (A->cy >= A->n) A->cy = A->n - 1;
        }
        A->cx = area_vbyte(A, area_riga(A, A->cy), col);
        area_segui(A);
        return 1;
    }

    switch (c) {
    case KBD_K_LEFT:
        if (A->cx > 0) A->cx = u8_prima(area_riga(A, A->cy), A->cx);
        else if (A->cy > 0) { A->cy--; A->cx = area_lung(A, A->cy); }
        break;
    case KBD_K_RIGHT:
        if (A->cx < area_lung(A, A->cy)) A->cx = u8_dopo(area_riga(A, A->cy), A->cx);
        else if (A->cy + 1 < A->n) { A->cy++; A->cx = 0; }
        break;
    case KBD_K_HOME:  A->cx = 0;                                       break;
    case KBD_K_END:   A->cx = area_lung(A, A->cy);                     break;
    case KBD_K_DEL:   area_avanti(A);                                  break;
    case '\b':        area_indietro(A);                                break;
    case '\n':
    case '\r':        area_spezza(A);                                  break;
    default:
        /* ! SOLO I CARATTERI STAMPABILI E IL TAB. I tasti speciali stanno da
         * 0x100 in su apposta per non poterli confondere con un carattere;
         * infilarne uno nel testo darebbe un file con dentro un valore che
         * nessun altro programma sa leggere. */
        if (c == '\t') area_inserisci(A, '\t');
        else {
            char         u[4];
            unsigned int k8 = tasto_utf8(c, u), j;

            if (k8 == 0) return 0;
            for (j = 0; j < k8; j++) area_inserisci(A, u[j]);
        }
        break;
    }

    /* Il cursore non puo' stare oltre la fine della riga in cui e' finito. */
    if (A->cx > area_lung(A, A->cy)) A->cx = area_lung(A, A->cy);
    area_segui(A);
    return 1;
}

/* Rende 1 se il tasto e' stato consumato da un controllo.
 *
 * ! LE COMBINAZIONI CON Ctrl NON SI MANGIANO. Un Ctrl+Q dentro una casella
 * deve arrivare all'applicazione, o non ci sarebbe modo di dare una scorciatoia
 * a un programma che ha una casella col fuoco. Il servizio 'kbd' tiene i
 * modificatori in un campo a parte apposta. */
/* =============================================================================
 * THE TEXT BOX — a one-line editor (24 September 2026)
 *
 * ! IT COULD ONLY TYPE AT THE END AND RUB OUT THE LAST LETTER: no caret to
 * move, no Delete, no selection, no clipboard — asked for the browser's
 * address and search boxes, and it serves every program. The keys are
 * Firefox's: arrows, Home, End, with Shift to select, Ctrl+arrows by word,
 * Ctrl+A, Ctrl+C, Ctrl+X, Ctrl+V on the desktop's clipboard (the same one
 * ex_area uses), Delete and Backspace on the selection or one character.
 * ============================================================================= */
static int casella_sel(const Oggetto *o, unsigned int *a, unsigned int *b)
{
    if (!o->c_sel || o->ancora == o->cursore) return 0;
    *a = o->ancora < o->cursore ? o->ancora : o->cursore;
    *b = o->ancora < o->cursore ? o->cursore : o->ancora;
    return 1;
}

static void casella_via(Oggetto *o, unsigned int a, unsigned int b)
{
    unsigned int n = (unsigned int)strlen(o->titolo);

    if (b > n) b = n;
    if (a >= b) return;
    memmove(o->titolo + a, o->titolo + b, n - b + 1);
    o->cursore = a;
    o->c_sel = 0;
}

static int casella_via_sel(Oggetto *o)
{
    unsigned int a, b;

    if (!casella_sel(o, &a, &b)) return 0;
    casella_via(o, a, b);
    return 1;
}

/* Puts `k` bytes at the caret, over the selection. A new line becomes a
 * space: the box has one line. */
static void casella_scrivi(Oggetto *o, const char *t, unsigned int k)
{
    unsigned int n, i;

    casella_via_sel(o);
    n = (unsigned int)strlen(o->titolo);
    if (o->cursore > n) o->cursore = n;
    if (!testo_posto(o, n + k)) k = o->titolo_posti - 1 - n;
    memmove(o->titolo + o->cursore + k, o->titolo + o->cursore, n - o->cursore + 1);
    for (i = 0; i < k; i++) {
        char ch = t[i];

        if ((unsigned char)ch < 0x20) ch = ' ';
        o->titolo[o->cursore + i] = ch;
    }
    o->cursore += k;
}

static void casella_muovi(Oggetto *o, unsigned int dove, int estendi)
{
    if (estendi) {
        if (!o->c_sel) { o->c_sel = 1; o->ancora = o->cursore; }
    } else {
        o->c_sel = 0;
    }
    o->cursore = dove;
}

/* The start of the word before `i`, or the end of the one after it. */
static unsigned int casella_parola(const Oggetto *o, unsigned int i, int avanti)
{
    const char  *t = o->titolo;
    unsigned int n = (unsigned int)strlen(t);

    if (avanti) {
        while (i < n && t[i] == ' ') i++;
        while (i < n && t[i] != ' ') i++;
    } else {
        while (i > 0 && t[i - 1] == ' ') i--;
        while (i > 0 && t[i - 1] != ' ') i--;
    }
    return i;
}

/* The keys of a text box. Returns 1 if the box used the key. */
static int casella_tasto(Oggetto *o, unsigned int k)
{
    unsigned int c = k & KBD_KEY_MASK, n = (unsigned int)strlen(o->titolo), a, b;
    int          shift = (k & KBD_MOD_SHIFT) != 0;

    if (o->cursore > n) o->cursore = n;

    if (k & KBD_MOD_CTRL) {
        unsigned int l = (c < 128) ? (c | 0x20) : c;

        if (c == KBD_K_LEFT)  { casella_muovi(o, casella_parola(o, o->cursore, 0), shift); return 1; }
        if (c == KBD_K_RIGHT) { casella_muovi(o, casella_parola(o, o->cursore, 1), shift); return 1; }
        if (l == 'a') { o->ancora = 0; o->cursore = n; o->c_sel = (n > 0); return 1; }
        if (l == 'c' || l == 'x') {
            if (casella_sel(o, &a, &b)) {
                ex_clipboard_set(o->titolo + a, b - a);
                if (l == 'x') casella_via(o, a, b);
            }
            return 1;
        }
        if (l == 'v') {
            unsigned int m = 0;
            char        *buf = ex_clipboard_take(&m);   /* the whole clipboard */

            if (buf) { casella_scrivi(o, buf, m); free(buf); }
            return 1;
        }
        return 0;                   /* every other Ctrl is the program's */
    }

    switch (c) {
    case KBD_K_LEFT:
        if (!shift && casella_sel(o, &a, &b)) casella_muovi(o, a, 0);
        else casella_muovi(o, u8_prima(o->titolo, o->cursore), shift);
        return 1;
    case KBD_K_RIGHT:
        if (!shift && casella_sel(o, &a, &b)) casella_muovi(o, b, 0);
        else casella_muovi(o, u8_dopo(o->titolo, o->cursore), shift);
        return 1;
    case KBD_K_HOME: casella_muovi(o, 0, shift); return 1;
    case KBD_K_END:  casella_muovi(o, n, shift); return 1;
    case KBD_K_DEL:
        if (!casella_via_sel(o) && o->cursore < n)
            casella_via(o, o->cursore, u8_dopo(o->titolo, o->cursore));
        return 1;
    case '\b':
        if (!casella_via_sel(o) && o->cursore > 0)
            casella_via(o, u8_prima(o->titolo, o->cursore), o->cursore);
        return 1;
    }
    if (c == '\n' || c == '\r') return 0;         /* Invio va all'applicazione */
    /* ! A PASSWORD BOX STAYS ASCII: it draws one asterisk per byte, and the
     * console where the same password is typed at login has only ASCII. */
    if ((o->stile & EX_PASSWORD) && c > 0x7E) return 0;
    {
        char         u[4];
        unsigned int k8 = tasto_utf8(c, u);

        if (k8 == 0) return 0;
        casella_scrivi(o, u, k8);
    }
    return 1;
}

/* How wide the first `k` bytes of `s` are. */
static int larg_n(const char *s, unsigned int k)
{
    static char        *buf = 0;
    static unsigned int posti = 0;
    unsigned int i;

    if (!buf_cresci(&buf, &posti, k + 1)) return 0;
    for (i = 0; i < k && s[i]; i++) buf[i] = s[i];
    buf[i] = '\0';
    return larg(buf);
}

/* A click at window x `mx` on a text box whose text starts at `x0`: the caret
 * goes to the nearest gap between two letters. */
static void casella_clic(Oggetto *o, int mx, int x0)
{
    unsigned int n = (unsigned int)strlen(o->titolo), i, meglio = o->vista;
    int          dist = 1 << 30;

    for (i = o->vista; i <= n; i = u8_dopo(o->titolo, i)) {
        int d = larg_n(o->titolo + o->vista, i - o->vista) - (mx - x0);

        if (d < 0) d = -d;
        if (d < dist) { dist = d; meglio = i; }
        else break;
        if (i == n) break;
    }
    o->cursore = meglio;
    o->c_sel = 0;
}

/* =============================================================================
 * I TASTI DELLE SCHEDE, dalla finestra intera (@TOOLKIT-SCHEDE)
 *
 * Ctrl+Tab e Ctrl+PgGiu la scheda dopo, Ctrl+Shift+Tab e Ctrl+PgSu quella
 * prima (girando in tondo), Ctrl+W chiede di chiudere quella scelta. Solo se
 * la finestra ha una barra in modalita' schede: altrove Ctrl+Tab resta quel
 * che era. Rende il controllo, e il messaggio da mandare, o 0.
 * ========================================================================== */
static ExWindow schede_tasto(ExWindow f, unsigned int k, unsigned int *msg,
                               unsigned int *wp, long *lp)
{
    unsigned int c = k & KBD_KEY_MASK, i;
    Oggetto     *r = radice(f);
    int          dove = 0;

    if (!r || !(k & KBD_MOD_CTRL)) return 0;
    if (c == '\t')                   dove = (k & KBD_MOD_SHIFT) ? -1 : 1;
    else if (c == KBD_K_PGDN)        dove = 1;
    else if (c == KBD_K_PGUP)        dove = -1;
    else if (c == 'w' || c == 'W')   dove = 2;
    else return 0;

    for (i = 0; i < (int)g_voci_posti; i++) {
        Voci    *V = g_voci[i];
        Oggetto *o;

        if (!V->usato || !V->schede) continue;
        o = ogg(V->ogg);
        if (!o || o->classe != CL_TAB || radice(V->ogg) != r) continue;
        if (V->n == 0) return 0;
        if (dove == 2) {
            *msg = EXM_TAB_CLOSE;
            *wp  = o->id;
            *lp  = (long)V->sel;
            return V->ogg;
        }
        if (V->n < 2) return 0;
        V->sel = (dove > 0) ? (V->sel + 1) % V->n : (V->sel + V->n - 1) % V->n;
        *msg = EXM_COMMAND;
        *wp  = o->id;
        *lp  = (long)V->sel;
        return V->ogg;
    }
    return 0;
}

/* =============================================================================
 * (voce 175) TYPING CHOOSES: the letters typed within a second make a prefix
 * and the first entry that starts with it (no case, from the current one on)
 * is chosen - "rom" finds Roma among eight thousand comuni. The same letter
 * again steps to the next entry with it, as every system's list does.
 * ============================================================================= */
static int combo_lettera(Voci *V, unsigned int k)
{
    static char        *pre = 0;
    static unsigned int pre_posti = 0, pre_n = 0, quando = 0;
    unsigned int        c = k & KBD_KEY_MASK, ora = uptime_ms(), i, j, da;

    if (c < 32 || c == 127 || c > 255 || (k & (KBD_MOD_CTRL | KBD_MOD_ALT))) return 0;
    if (ora - quando > 1000u) pre_n = 0;
    quando = ora;
    if (!buf_cresci(&pre, &pre_posti, pre_n + 2)) return 0;
    /* the same letter again: next entry, not a two-letter prefix */
    if (pre_n == 1 && (unsigned char)pre[0] == c) pre_n = 0;
    pre[pre_n++] = (char)c;
    pre[pre_n] = '\0';

    da = (pre_n == 1) ? V->sel + 1 : V->sel;
    for (j = 0; j < V->n; j++) {
        const char *t;

        i = (da + j) % V->n;
        t = V->testo[i];
        if (strncasecmp(t, pre, pre_n) == 0) { V->sel = i; return 1; }
    }
    return 1;                               /* taken, nothing found */
}

static int tasto_al_fuoco(ExWindow f, unsigned int k)
{
    Oggetto *r = radice(f);
    Oggetto *o;
    unsigned int c = k & KBD_KEY_MASK;

    if (!r) return 0;

    /* (0.048) an area's helper sees the key first - Ctrl+Space, and Up, Down,
     * Enter, Tab, Esc while its box is open - before the filters below take
     * Tab and the Ctrl keys away from the area */
    o = ogg(r->fuoco);
    if (o && o->classe == CL_AREA && area_di(o) && area_di(o)->gancio &&
        area_di(o)->gancio(area_di(o)->gancio_dato, r->fuoco, k, EX_AREA_PRIMA))
        return 1;

    /* ! AN AREA WITH TAB STOPS (ex_textarea_set_tab > 1) TAKES TAB AS A
     * CHARACTER: the program asked for tabs, so it is an editor. Shift+Tab
     * still moves the focus; areas without stops are as before. (0.022) */
    if (c == '\t' && !(k & (KBD_MOD_SHIFT | KBD_MOD_CTRL)) && o && o->classe == CL_AREA &&
        area_di(o) && area_di(o)->tab > 1) {
        /* to the area, below */
    } else if (c == '\t' && !(k & KBD_MOD_CTRL) && o &&
               (o->classe == CL_GRIGLIA || griglia_e_editore(o))) {
        /* (0.034) Tab moves between cells, as in a spreadsheet; Ctrl+Tab leaves */
    } else if (c == '\t') {
        if (r->tab_contenuto && !(k & KBD_MOD_SHIFT) &&
            (r->fuoco == 0 || !fuoco_ce_dopo(f))) {
            r->fuoco = 0;           /* the application takes it from here */
            return 0;
        }
        if (k & KBD_MOD_SHIFT) fuoco_indietro(f);
        else                   fuoco_avanti(f);
        return 1;
    }

    o = ogg(r->fuoco);

    /* ! IL TERMINALE VUOLE ANCHE I Ctrl, E VA GUARDATO PRIMA DEL FILTRO. Per
     * ogni altro controllo un Ctrl+lettera e' una scorciatoia
     * dell'applicazione e non deve essere mangiata; per un terminale e' un
     * CARATTERE — Ctrl+C e' il byte 3, Ctrl+D il 4 — e senza questa eccezione
     * Ctrl+C non arriverebbe mai al pty, cioe' tutto il lavoro sulla
     * disciplina di linea resterebbe irraggiungibile da qui. */
    if (o && o->classe == CL_TERMINALE) {
        Terminale *t = term_di(o);

        if (!t) return 0;
        /* (0.030) paste as xterm does: Ctrl+Shift+V and Shift+Ins. Plain
         * Ctrl+V stays the byte 22 (the shell's "next key literally"). */
        if (((k & KBD_MOD_CTRL) && (k & KBD_MOD_SHIFT) && (c | 0x20) == 'v') ||
            (!(k & KBD_MOD_CTRL) && (k & KBD_MOD_SHIFT) && c == KBD_K_INS)) {
            unsigned int n = 0;
            char        *s = ex_clipboard_take(&n);

            if (s) { if (n) write(t->fd_in, s, n); free(s); }
            return 1;
        }
        /* (0.031) copy the mouse selection: Ctrl+Shift+C, Ctrl+Ins. Plain
         * Ctrl+C stays the interrupt. */
        if (((k & KBD_MOD_CTRL) && (k & KBD_MOD_SHIFT) && (c | 0x20) == 'c') ||
            ((k & KBD_MOD_CTRL) && c == KBD_K_INS)) {
            term_sel_copia(t);
            return 1;
        }
        if (k & KBD_MOD_CTRL) {
            unsigned int l = c | 0x20;      /* Ctrl+C e Ctrl+c sono lo stesso */

            if (l >= 'a' && l <= 'z') return term_tasto(t, l - 'a' + 1);
            return 0;                       /* Ctrl+altro: non e' roba nostra */
        }
        return term_tasto(t, c);
    }

    /* (0.034) a grid and its cell editor take their Ctrl keys too */
    if (o && o->classe == CL_GRIGLIA) return griglia_tasto(o, k);
    if (o && o->classe == CL_ALBERO && !(k & KBD_MOD_CTRL)) return albero_tasto(o, k);
    if (o && griglia_e_editore(o)) return griglia_tasto_ed(o, k);

    /* the text box takes its own Ctrl keys (copy, cut, paste, select all) */
    if (o && o->classe == CL_TESTO) return casella_tasto(o, k);

    if (k & KBD_MOD_CTRL) return 0;

    if (!o) return 0;

    /* ! LA LISTA CONSUMA SOLO CIO' CHE SA USARE. Frecce, PgSu/PgGiu, Home/End
     * e Invio sono suoi; una lettera no — e lasciarla passare e' quello che
     * permette a un'applicazione di dare una scorciatoia mentre la lista ha il
     * fuoco. Un controllo che mangia tutto e' un controllo che si prende
     * l'applicazione. */
    if (o->classe == CL_AREA) {
        Area *A = area_di(o);
        /* ! ALL'AREA SI PASSA IL TASTO INTERO, MODIFICATORI COMPRESI, e non
         * il solo carattere: senza il bit dello Shift non c'e' modo di
         * distinguere una freccia che sposta il cursore da una che allarga la
         * selezione. E' l'unico controllo a cui serva. */
        int preso;

        if (!A) return 0;
        preso = area_tasto(A, k);
        if (preso && A->gancio && ogg(r->fuoco) == o)
            A->gancio(A->gancio_dato, r->fuoco, k, EX_AREA_DOPO);
        return preso;
    }

    /* =====================================================================
     * ! DA TASTIERA LA SPUNTA SCATTA CON LA BARRA SPAZIATRICE, ed e' l'unico
     * tasto che ha senso: Invio, ovunque, e' «conferma il modulo» e non «cambia
     * questa opzione». Chi arriva con Tab su una spunta e preme Invio si
     * aspetta di aver risposto alla finestra, non di aver acceso una casella.
     * ================================================================= */
    /* ! UN PULSANTE COL FUOCO SI PREME CON LA BARRA SPAZIATRICE (9 ottobre
     * 2026, exwin.so 0.016). Mancava del tutto: Tab portava il fuoco su un
     * pulsante, la cornice lo mostrava, e nessun tasto lo faceva scattare -
     * in nessun programma. Trovato provando il lettore audio senza mouse.
     * Solo lo spazio, come per la spunta qui sotto: Invio resta al programma,
     * che di solito ne fa «il pulsante predefinito» della finestra. */
    if (come_pulsante(o)) {
        if (c != ' ' || (o->stile & EX_DISABLED)) return 0;
        manda_comando((ExWindow)(o->maniglia), o->id, 0);
        return 1;
    }

    if (o->classe == CL_SPUNTA || o->classe == CL_RADIO) {
        if (c != ' ') return 0;
        spunta_scatta(o);
        manda_comando((ExWindow)(o->maniglia), o->id, (long)o->valore);
        return 1;
    }

    if (o->classe == CL_SCORRI) {
        unsigned int prima = o->valore;
        int pagina = (int)(o->pagina ? o->pagina : 1);

        switch (c) {
        case KBD_K_UP:
        case KBD_K_LEFT:  scorri_muovi(o, -1);      break;
        case KBD_K_DOWN:
        case KBD_K_RIGHT: scorri_muovi(o, +1);      break;
        case KBD_K_PGUP:  scorri_muovi(o, -pagina); break;
        case KBD_K_PGDN:  scorri_muovi(o, +pagina); break;
        case KBD_K_HOME:  o->valore = 0;            break;
        case KBD_K_END:   o->valore = o->massimo;   break;
        default: return 0;
        }

        if (o->valore != prima)
            manda_comando((ExWindow)(o->maniglia), o->id, (long)o->valore);
        return 1;
    }

    /* ! CON LA TENDINA CHIUSA LE FRECCE CAMBIANO VALORE, e non aprono niente.
     * E' cio' che fanno dappertutto, ed e' anche il modo piu' veloce di
     * scorrere tre valori senza guardare. La barra spaziatrice apre. */
    if (o->classe == CL_COMBO) {
        Voci *V = voci_di(o);
        unsigned int prima;

        if (!V || V->n == 0) return 0;
        prima = V->sel;

        switch (c) {
        case ' ':
            if (g_combo_aperto == (ExWindow)(o->maniglia)) { g_combo_aperto = 0; return 1; }
            g_combo_aperto = (ExWindow)(o->maniglia);
            V->segui = 1;
            return 1;
        /* (voce 175) Enter and Esc close an open drop-down (the choice is
         * already made, the arrows made it); closed they belong to the window */
        case '\r':
        case '\n':
        case 27:
            if (g_combo_aperto != (ExWindow)(o->maniglia)) return 0;
            g_combo_aperto = 0;
            return 1;
        case KBD_K_PGUP: {
            unsigned int p = VOCI_TENDINA_RIGHE - 1;
            V->sel = (V->sel > p) ? V->sel - p : 0;
            break;
        }
        case KBD_K_PGDN: {
            unsigned int p = VOCI_TENDINA_RIGHE - 1;
            V->sel = (V->sel + p < V->n) ? V->sel + p : V->n - 1;
            break;
        }
        case KBD_K_UP:   if (V->sel > 0) V->sel--;            break;
        case KBD_K_DOWN: if (V->sel + 1 < V->n) V->sel++;     break;
        case KBD_K_HOME: V->sel = 0;                          break;
        case KBD_K_END:  V->sel = V->n - 1;                   break;
        default:
            if (!combo_lettera(V, k)) return 0;
            break;
        }

        V->segui = 1;
        if (V->sel != prima)
            manda_comando((ExWindow)(o->maniglia), o->id, (long)V->sel);
        return 1;
    }

    if (o->classe == CL_TAB) {
        Voci *V = voci_di(o);
        unsigned int prima;

        if (!V || V->n == 0) return 0;
        prima = V->sel;

        switch (c) {
        case KBD_K_LEFT:  if (V->sel > 0) V->sel--;        break;
        case KBD_K_RIGHT: if (V->sel + 1 < V->n) V->sel++; break;
        default: return 0;
        }

        if (V->sel != prima)
            manda_comando((ExWindow)(o->maniglia), o->id, (long)V->sel);
        return 1;
    }

    if (o->classe == CL_LISTA) {
        Lista *L = lista_di(o);
        unsigned int passo;

        unsigned int riga = 1;          /* (0.039) items per line: cells */

        if (!L || L->n == 0) return 0;
        if (L->vista && L->colonne) riga = L->colonne;
        passo = (L->righe ? L->righe : 1) * riga;

        switch (c) {
        case KBD_K_DOWN:
            if (L->sel + riga < L->n) L->sel += riga;
            else if (riga > 1 && L->sel / riga < (L->n - 1) / riga) L->sel = L->n - 1;
            lista_uno(L);
            break;
        case KBD_K_UP:    if (L->sel >= riga) L->sel -= riga; lista_uno(L); break;
        case KBD_K_RIGHT:
            if (riga == 1) return 0;
            if (L->sel + 1 < L->n) L->sel++;
            lista_uno(L);
            break;
        case KBD_K_LEFT:
            if (riga == 1) return 0;
            if (L->sel > 0) L->sel--;
            lista_uno(L);
            break;
        case KBD_K_HOME:  L->sel = 0;                                     break;
        case KBD_K_END:   L->sel = L->n - 1;                              break;
        case KBD_K_PGUP:  L->sel = (L->sel > passo) ? L->sel - passo : 0;  break;
        case KBD_K_PGDN:
            L->sel += passo;
            if (L->sel >= L->n) L->sel = L->n - 1;
            break;

        /* ! INVIO NON MUOVE NIENTE: DICE CHE SI E' SCELTO. Arriva
         * all'applicazione come EXM_COMMAND con l'id della lista, cioe' con lo
         * stesso meccanismo di un pulsante premuto — e chi lo riceve non deve
         * imparare un secondo modo di sentire le cose. */
        case '\n':
        case '\r': {
            lista_segui(L);
            /* L'ultimo argomento e' il bit che EX_IS_OPEN legge. I bit della
             * colonna restano a zero, ed e' cio' che fa dire -1 a EX_COLUMN: da
             * tastiera una colonna non c'e'. */
            manda_comando((ExWindow)(o->maniglia), o->id, 1);
            return 1;
        }

        default:
            return 0;
        }

        lista_segui(L);
        return 1;
    }

    return 0;
}

/* ! DUE PORTE SULLO STESSO CICLO, e il corpo e' uno solo. `ex_get_message`
 * dorme finche' non succede qualcosa; `ex_peek_message` guarda e torna. La seconda
 * e' nata perche' un programma che sta ASPETTANDO ALTRO — una risposta dalla
 * rete, per dirne una — deve poter restare vivo senza rinunciare a quel che
 * sta facendo: se dormisse qui dentro, l'attesa diventerebbe due.
 *
 * ! E IL CORPO NON SI DUPLICA. Le due funzioni fanno le stesse otto cose —
 * sveglie, terminali, mailbox, misure, tasti, clic — e due copie sarebbero
 * due copie da tenere d'accordo per sempre. Cambia una riga: quanto si aspetta
 * dentro poll(), e se al giro dopo si riprova o si torna a mani vuote. */
/* =============================================================================
 * ! CHE COSA E' NOSTRO, E CHE COSA E' DI QUALCUN ALTRO
 *
 * La mailbox e' una sola per processo e i consumatori sono piu' d'uno: qui
 * arrivano gli eventi del server a finestre, e nello stesso posto arrivano le
 * risposte dello stack IP a chi sta scaricando una pagina. `ipc_scegli` prende
 * il nostro e LASCIA DOV'E' quel che non lo e' — non lo si tiene in mano,
 * quindi non lo si puo' perdere.
 *
 * ! CHI DORME PUO' BUTTARE, CHI NON DORME NO, e la differenza non e' un
 * dettaglio di comodo. `ex_get_message` dorme solo quando l'applicazione non sta
 * aspettando nient'altro: se siamo li', nessun'altra attesa e' aperta e una
 * risposta rimasta indietro non serve piu' a nessuno — buttarla tiene pulito lo
 * scaffale. `ex_peek_message` invece si chiama PROPRIO MENTRE si aspetta altro, e
 * li' quella stessa risposta e' di qualcuno: buttarla vuol dire che chi
 * l'aspetta aspetta per sempre. E' il guasto che ha fatto smettere di aprirsi
 * le pagine https quando la stretta di mano ha cominciato a leggere a pezzi.
 *
 * ! E ADESSO ANCHE CHI NON DORME PUO' ANDARE AVANTI. Prima un messaggio non
 * nostro si RIMETTEVA sullo scaffale e si tornava a mani vuote — ma lo scaffale
 * si serve prima della coda del kernel, quindi al giro dopo si ritrovava
 * davanti lo stesso messaggio, e la pompa della finestra restava ferma li'
 * sopra per tutto il tempo che lo stack aveva una risposta da parte. Un ALTRUI
 * si SALTA: quel che sta dietro si vede.
 * ========================================================================== */
static int filtro_finestra(const IpcMessage *m, void *dato)
{
    int bloccante = *(const int *)dato;

    if (m->tipo == WIN_MSG_EVENTO || m->tipo == WIN_MSG_MISURATA ||
        m->tipo == WIN_MSG_POSTA || m->tipo == WIN_MSG_ELENCATA ||
        m->tipo == WIN_MSG_ELENCO_SEGUE ||
        m->tipo == WIN_MSG_SISTEMA)
        return IPC_MIO;

    return bloccante ? IPC_BUTTA : IPC_ALTRUI;
}

/* =============================================================================
 * ex_watch_fd — a descriptor watched by the message loop (23 September 2026)
 *
 * The loop already slept on the IPC mailbox AND on the pipes of the terminal
 * controls together: the thing SYS_POLL was made for. This opens the same
 * door to anyone — a program, or a library like the downloads of exdlg —
 * that has a pipe to read while the windows stay alive: the function is
 * called when there is something to read (or the other end closed), from
 * inside ex_get_message, between one message and the next.
 *
 * ! NO TIMER, AND NO WINDOW NEEDED. The first version of the download window
 * would have polled on EXM_TIMER — but EXM_TIMER belongs to a window, and a
 * download must go on when its window is closed. A descriptor belongs to
 * the process.
 * ============================================================================= */
#define GUARDATI_INIZIO 16     /* watched descriptors: the first slots, then doubling */

typedef struct {
    int        fd;
    ExWatchProc   fn;
    void      *dato;
} Guardato;
static Guardato *g_guardati = 0;
static int g_n_guardati = 0, g_guardati_posti = 0;

int ex_watch_fd(int fd, ExWatchProc fn, void *dato)
{
    int i;

    for (i = 0; i < g_n_guardati; i++)
        if (g_guardati[i].fd == fd) {
            if (fn) { g_guardati[i].fn = fn; g_guardati[i].dato = dato; return 0; }
            g_guardati[i] = g_guardati[--g_n_guardati];
            return 0;
        }
    if (!fn) return 0;
    if (g_n_guardati >= g_guardati_posti) {
        /* entries are copied by value and read by index, so moving is fine */
        int       posti = g_guardati_posti ? g_guardati_posti * 2 : GUARDATI_INIZIO;
        Guardato *nuovo = (Guardato *)realloc(g_guardati,
                                              (size_t)posti * sizeof(Guardato));

        if (!nuovo) return -1;
        g_guardati = nuovo;
        g_guardati_posti = posti;
    }
    g_guardati[g_n_guardati].fd   = fd;
    g_guardati[g_n_guardati].fn   = fn;
    g_guardati[g_n_guardati].dato = dato;
    g_n_guardati++;
    return 0;
}

/* =============================================================================
 * ridisegna_finestra — the whole window again, through ITS procedure
 * (30 September 2026, @GRAFICA-FLUIDA)
 *
 * ! THE MESSAGE LOOP REDREW WITH THE BASE, twenty-two times: a button going
 * down, a scroll bar dragged, a row chosen, a menu closed. The base fills the
 * window with grey and draws the controls — and presents it. On a window that
 * paints its own pixels (EXBrowser's page, the desktop, Pennello's canvas)
 * that was a grey flash every time, until the application drew again; on the
 * desktop, after the right-button menu, it stayed grey for as long as the
 * name was being asked. ex_dispatch learnt this on 18 August 2026; the loop had
 * not. A procedure that does not handle EXM_PAINT falls back to the base by
 * itself, so windows made only of controls see no difference.
 * ============================================================================= */
static void ridisegna_finestra(ExWindow f)
{
    ExWindow rh = radice_h(f);
    Oggetto   *ro = ogg(rh);

    long       esito = 1;

    if (ro && ro->proc) esito = ro->proc(rh, EXM_PAINT, 0, 0);
    /* Not handled (anything but 0 and EX_NO_REDRAW): the base, as
     * ex_dispatch does. */
    if (esito != 0 && esito != EX_NO_REDRAW)
        ex_default_proc(rh, EXM_PAINT, 0, 0);
}

/* =============================================================================
 * SUL MOUSE, E IL RIQUADRO ACCANTO AL PUNTATORE (7 ottobre 2026, chiesti
 * dall'utente in correzioni.txt: @EXWIN-SULMOUSE)
 *
 * ex_show_popup_pointer(testo, sfondo, scritta, bordo) fa comparire un
 * riquadro col testo accanto al puntatore, dentro la finestra su cui sta. I
 * tre colori sono stringhe «rosso,verde,blu» (0..255); "0", "" o NULL vuol
 * dire quello di tutti: sfondo giallo sbiadito, quasi beige, per non
 * confonderlo col bianco di una casella; scritta nera; bordo grigio scuro.
 * Il testo puo' andare a capo, fino a quattro righe.
 *
 * ! SE NON CI STA DA UNA PARTE VA DALL'ALTRA: di norma sta sotto a destra del
 * puntatore; vicino al margine destro si apre a sinistra, vicino al fondo si
 * apre sopra. Il margine e' quello della finestra, che e' anche quello dello
 * schermo quando la finestra ci arriva.
 *
 * ! SE NE VA DA SOLO: quando il puntatore passa a un altro controllo o esce
 * dalla finestra, a un clic, a un tasto. Chi lo vuole togliere prima chiama
 * ex_hide_popup_pointer().
 *
 * ! STA NEI PIXEL DELLA FINESTRA, NON IN UNA FINESTRA SUA. Una finestra nuova,
 * per il server, prende il fuoco dei tasti: un aiuto che compare passando
 * sopra un pulsante e si porta via la tastiera sarebbe peggio di nessun
 * aiuto. Si disegna per ultimo in ex_update, come le tendine.
 * ============================================================================= */
#define AVVISO_TESTO   200
#define AVVISO_RIGHE   4

static ExWindow g_sopra_f, g_sopra_c;   /* finestra e controllo sotto il puntatore */

/* (0.026) the button under the pointer is lit by the theme (EXT_SOPRA): only
 * the two buttons that change are redrawn, never the window */
static void sopra_ridisegna(ExWindow c, unsigned int acceso)
{
    Oggetto *o = c ? ogg(c) : 0;
    int ox, oy;

    if (!o || !o->usato || !come_pulsante(o) || o->sopra == acceso) return;
    o->sopra = acceso;
    if (!o->padre || !(o->stile & EX_VISIBLE)) return;
    disegna_oggetto(o);
    origine(o, &ox, &oy);
    ex_update_rect(o->padre, ox + o->x, oy + o->y, o->w, o->h);
}

static void sopra_cambia(ExWindow vecchio, ExWindow nuovo)
{
    if (vecchio == nuovo) return;
    sopra_ridisegna(vecchio, 0);
    sopra_ridisegna(nuovo, 1);
}
static int        g_sopra_giu;          /* un bottone e' giu': vedi WIN_EV_USCITO */
static int        g_punta_x, g_punta_y; /* dove, nell'area della finestra */

static struct {
    ExWindow     f;                     /* 0 = spento */
    char         testo[AVVISO_TESTO];
    unsigned int sfondo, scritta, bordo;
    int          x, y;                  /* il puntatore quando e' stato chiesto */
} g_avviso;

static unsigned int avviso_colore(const char *s, unsigned int predefinito)
{
    unsigned int v[3] = { 0, 0, 0 };
    int k = 0, cifre = 0;

    if (!s) return predefinito;
    for (; *s; s++) {
        if (*s >= '0' && *s <= '9') { v[k] = v[k] * 10 + (unsigned int)(*s - '0'); cifre++; }
        else if (*s == ',' && k < 2) k++;
        else if (*s != ' ') return predefinito;
    }
    if (k != 2 || cifre < 3) return predefinito;    /* «0», vuota, o non tre numeri */
    if (v[0] > 255) v[0] = 255;
    if (v[1] > 255) v[1] = 255;
    if (v[2] > 255) v[2] = 255;
    return (v[0] << 16) | (v[1] << 8) | v[2];
}

/* Spegne il riquadro e rifa' la finestra, che ce l'ha ancora nei pixel. */
static void avviso_via(void)
{
    ExWindow f = g_avviso.f;

    if (!f) return;
    g_avviso.f = 0;
    if (ogg(f)) { ridisegna_finestra(f); ex_update(f); }
}

void ex_hide_popup_pointer(void) { avviso_via(); }

void ex_show_popup_pointer(const char *testo, const char *sfondo,
                           const char *scritta, const char *bordo)
{
    ExWindow f = g_sopra_f;

    if (!testo || !testo[0] || !f || !ogg(f)) { avviso_via(); return; }
    if (g_avviso.f && g_avviso.f != f) avviso_via();

    strncpy(g_avviso.testo, testo, AVVISO_TESTO - 1);
    g_avviso.testo[AVVISO_TESTO - 1] = '\0';
    g_avviso.sfondo  = avviso_colore(sfondo,  0x00FFF8DC);
    g_avviso.scritta = avviso_colore(scritta, EX_BLACK);
    g_avviso.bordo   = avviso_colore(bordo,   EX_DARK_GRAY);
    g_avviso.x = g_punta_x;
    g_avviso.y = g_punta_y;
    g_avviso.f = f;
    /* Si vede al prossimo ex_update: quello che ex_dispatch fa quando il
     * gestore del messaggio torna. */
}

static void avviso_sopra(ExWindow f)
{
    Oggetto *r = radice(f);
    char     riga[AVVISO_RIGHE][AVVISO_TESTO];
    int      n = 0, i, k = 0, w = 0, h, x, y, alt;

    if (!g_avviso.f || g_avviso.f != f || !r) return;

    riga[0][0] = '\0';
    for (i = 0; g_avviso.testo[i]; i++) {
        if (g_avviso.testo[i] == '\n') {
            riga[n][k] = '\0';
            if (n + 1 >= AVVISO_RIGHE) break;
            n++; k = 0; riga[n][0] = '\0';
            continue;
        }
        riga[n][k++] = g_avviso.testo[i];
    }
    riga[n][k] = '\0';
    n++;

    alt = ex_font_height(0);
    if (alt < 8) alt = 16;
    for (i = 0; i < n; i++) if (larg(riga[i]) > w) w = larg(riga[i]);
    w += 10;
    h  = n * alt + 6;

    x = g_avviso.x + 12;
    y = g_avviso.y + 18;
    if (x + w > r->w) x = g_avviso.x - w - 4;       /* non ci sta a destra */
    if (y + h > r->h) y = g_avviso.y - h - 4;       /* non ci sta sotto */
    if (x + w > r->w) x = r->w - w;
    if (x < 0) x = 0;
    if (y < 0) y = 0;

    ex_fill_rect(f, x, y, w, h, g_avviso.sfondo);
    ex_draw_rect(f, x, y, w, h, g_avviso.bordo);
    for (i = 0; i < n; i++)
        ex_draw_text(f, x + 5, y + 3 + i * alt, riga[i], g_avviso.scritta);
}

/* =============================================================================
 * THE SHEET BESIDE THE POINTER WHILE ROWS ARE DRAGGED (exwin.so 0.027,
 * voce 114: the user, 23/11/2026). Rows of a list dragged out of it carry a
 * sheet with lines next to the pointer; more than one row chosen, three
 * sheets one over the other. Every list has it, the file manager first.
 *
 * ! IT LIVES IN THE WINDOW'S PIXELS, AS THE POPUP, and what it covers is
 * kept aside and put back at every move: redrawing the whole window at every
 * pixel would be the river EXM_MOUSE_MOVE warns about. A window drawn again
 * while it is up loses nothing either: foglio_via puts back what was under
 * it only if the window is the same one.
 * ============================================================================= */
#define FOGLIO_W   20
#define FOGLIO_H   26
#define FOGLIO_SC  4                    /* the shift between three sheets */

static struct {
    ExWindow      f;                    /* 0 = none */
    int           x, y, w, h;
    unsigned int *sotto;                /* w * h pixels it covers */
    unsigned int  posti;
} g_foglio;

static void foglio_via(void)
{
    Oggetto *r = radice(g_foglio.f);
    int j;

    if (!g_foglio.f) return;
    if (r && r->pix) {
        for (j = 0; j < g_foglio.h; j++)
            memcpy(r->pix + (unsigned int)(g_foglio.y + j) * r->passo_px + (unsigned int)g_foglio.x,
                   g_foglio.sotto + (unsigned int)(j * g_foglio.w),
                   (size_t)g_foglio.w * sizeof(unsigned int));
        ex_update_rect(g_foglio.f, g_foglio.x, g_foglio.y, g_foglio.w, g_foglio.h);
    }
    g_foglio.f = 0;
}

static void foglio_uno(ExWindow f, int x, int y)
{
    int k;

    ex_fill_rect(f, x, y, FOGLIO_W, FOGLIO_H, EX_WHITE);
    ex_draw_rect(f, x, y, FOGLIO_W, FOGLIO_H, EX_DARK_GRAY);
    for (k = 0; k < 5; k++)
        ex_fill_rect(f, x + 4, y + 5 + k * 4, k == 4 ? 7 : FOGLIO_W - 8, 1, EX_GRAY);
}

/* The sheet with the pointer at x, y (the window's area); molti: three. */
static void foglio_a(ExWindow f, int x, int y, int molti)
{
    Oggetto *r = radice(f);
    int fx = x + 14, fy = y + 16, w, h, j, k;
    unsigned int serve;

    foglio_via();
    if (!r || !r->pix) return;
    w = FOGLIO_W + (molti ? 2 * FOGLIO_SC : 0);
    h = FOGLIO_H + (molti ? 2 * FOGLIO_SC : 0);
    if (fx + w > r->w) fx = x - w - 4;          /* no room on the right */
    if (fy + h > r->h) fy = y - h - 4;          /* no room below */
    if (fx < 0) fx = 0;
    if (fy < 0) fy = 0;
    if (fx + w > r->w) w = r->w - fx;
    if (fy + h > r->h) h = r->h - fy;
    if (w <= 0 || h <= 0) return;
    serve = (unsigned int)(w * h);
    if (serve > g_foglio.posti) {
        unsigned int *n = (unsigned int *)realloc(g_foglio.sotto, serve * sizeof(unsigned int));

        if (!n) return;                         /* no sheet, the drag goes on */
        g_foglio.sotto = n; g_foglio.posti = serve;
    }
    for (j = 0; j < h; j++)
        memcpy(g_foglio.sotto + (unsigned int)(j * w),
               r->pix + (unsigned int)(fy + j) * r->passo_px + (unsigned int)fx,
               (size_t)w * sizeof(unsigned int));
    g_foglio.f = f; g_foglio.x = fx; g_foglio.y = fy; g_foglio.w = w; g_foglio.h = h;
    if (molti)
        for (k = 2; k >= 0; k--) foglio_uno(f, fx + (2 - k) * FOGLIO_SC, fy + k * FOGLIO_SC);
    else
        foglio_uno(f, fx, fy);
    ex_update_rect(f, fx, fy, w, h);
}

/* More than one row chosen in a list? */
static int lista_molte(const Lista *L)
{
    unsigned int i, n = 0;

    if (!L) return 0;
    if (L->trascina_n) return L->trascina_n > 1;
    if (!L->multi || !L->segni) return 0;
    for (i = 0; i < L->n; i++) if (L->segni[i] && ++n > 1) return 1;
    return 0;
}

/* EXM_CHANGED for this window's text boxes and text areas: 1 to receive it. */
void ex_notify_changes(ExWindow f, int si)
{
    Oggetto *r = radice(f);

    if (r) r->avvisa_cambi = si ? 1 : 0;
}

/* =============================================================================
 * ! «E' CAMBIATO» SI DICE A CHI L'HA CHIESTO (ex_notify_changes, 7 ottobre
 * 2026). Una casella o un'area consumano i loro tasti dentro il toolkit, e
 * all'applicazione arrivava solo «ridisegna»: non c'era modo di sapere che il
 * testo era diverso senza rileggerlo a ogni giro — e gli eventi «Changed» che
 * exide prometteva per caselle e aree non scattavano mai.
 *
 * Passa il tasto al controllo col fuoco. Se lo prende, lascia g_tasto_preso a
 * 1; se in piu' il testo e' cambiato e la finestra vuole saperlo, riempie `m`
 * con EXM_CHANGED e rende 1. Per la casella si confronta il testo prima e
 * dopo; per l'area, che puo' essere lunga, vale il tasto: uno che scrive o
 * cancella.
 * ============================================================================= */
static int g_tasto_preso;

static int tasto_e_cambio(ExWindow f, unsigned int tasto, ExMsg *m)
{
    Oggetto     *rr = radice(f);
    ExWindow     fh = rr ? rr->fuoco : 0;
    Oggetto     *fo = ogg(fh);
    static char        *prima = 0;
    static unsigned int prima_posti = 0;
    unsigned int kc = tasto & KBD_KEY_MASK;
    int          cambiato = 0;

    if (!buf_cresci(&prima, &prima_posti,
                    fo && fo->classe == CL_TESTO ? (unsigned int)strlen(fo->titolo) + 1 : 1))
        return 0;
    prima[0] = '\0';
    if (fo && fo->classe == CL_TESTO) strcpy(prima, fo->titolo);

    g_tasto_preso = tasto_al_fuoco(f, tasto);
    if (!g_tasto_preso || !rr || !rr->avvisa_cambi) return 0;

    fo = ogg(fh);                       /* il tasto puo' aver tolto il controllo */
    if (!fo) return 0;
    if (fo->classe == CL_TESTO) {
        cambiato = strcmp(prima, fo->titolo) != 0;
    } else if (fo->classe == CL_AREA) {
        if (tasto & KBD_MOD_CTRL)
            cambiato = ((kc | 0x20) == 'v' || (kc | 0x20) == 'x');
        else
            cambiato = (kc >= 0x20 && kc != 0x7F && kc < 0x100) || kc == '\n' || kc == '\r' ||
                       kc == '\b' || kc == '\t' || kc == KBD_K_DEL || kc == KBD_K_UNICODE;
    }
    if (!cambiato) return 0;

    ridisegna_finestra(f);
    m->finestra = destinatario(fh);
    m->msg = EXM_CHANGED;
    m->wp  = fo->id;
    m->lp  = (long)fh;
    return 1;
}

/* The key message being handled, for ex_key_info (exwin.so 0.021). */
static ExKeyInfo g_tasto_info;
static int       g_tasto_info_ok = 0;

int ex_key_info(ExKeyInfo *out)
{
    if (!g_tasto_info_ok) return 0;
    if (out) *out = g_tasto_info;
    return 1;
}

/* The server already sends this window the long event (ex_create): here the
 * toolkit only stops holding back what the program now wants. */
void ex_track_keys(ExWindow f, int si)
{
    Oggetto *r = radice(f);

    if (r) r->tasti_prog = si ? 1 : 0;
}

static int prendi_msg(ExMsg *m, int bloccante)
{
    IpcMessage    meta;
    unsigned char buf[IPC_MSG_MAX_DATA];
    /* one entry for the mailbox, one per terminal slot, one per watched
     * descriptor: grown before every poll, never smaller than what is asked */
    static struct pollfd *g_pv = 0;
    static unsigned int   g_pv_posti = 0;
    struct pollfd         solo_ipc[1], *v = solo_ipc;
    unsigned int          v_posti = 1;
    int           giri = 0;

    g_tasto_info_ok = 0;            /* it belongs to the message handed out */
    for (;;) {
        WinEvento e;
        ExWindow f;

        if (g_uscita) return 0;

        /* ! CHI NON DORME FA UN GIRO SOLO. Tutti i «continue» qui sotto
         * vogliono dire «non c'era niente, riprova»: per chi non blocca,
         * riprovare vuol dire girare a vuoto, e la risposta giusta e' «adesso
         * non c'e' niente». */
        if (!bloccante && giri++ > 0) return 0;

        /* A list that arrived while a window was being created. */
        if (g_el_nuovo && g_segui) {
            g_el_nuovo  = 0;
            m->finestra = g_segui;
            m->msg      = EXM_WINDOW_LIST;
            m->wp       = 0;
            m->lp       = 0;
            return 1;
        }

        /* ! LE SVEGLIE SI GUARDANO PRIMA DI DORMIRE, non dopo: guardarle dopo
         * vorrebbe dire che la prima scade sempre con 200 ms di ritardo anche
         * quando era gia' scaduta entrando. */
        {
            unsigned int ora = uptime_ms();
            int          j;

            for (j = 0; j < (int)g_ogg_posti; j++) {
                Oggetto *o = &(*OGG(j));

                if (!o->usato || o->classe != CL_FINESTRA) continue;
                if (o->sveglia_ms == 0) continue;

                /* ! LA DIFFERENZA SI GUARDA CON LA SOTTRAZIONE, non con «>=».
                 * uptime_ms torna a zero dopo quarantanove giorni: con un
                 * confronto diretto, quel giorno la sveglia smetterebbe di
                 * scattare per sempre. Con la sottrazione senza segno il giro
                 * si chiude da se'. */
                if ((int)(ora - o->sveglia_quando) >= 0) {
                    o->sveglia_quando = ora + o->sveglia_ms;
                    m->finestra = (ExWindow)(j + 1);
                    m->msg      = EXM_TIMER;
                    m->wp       = 0;
                    m->lp       = (long)ora;
                    return 1;
                }
            }
            /* (0.043) the caret's blink: only the box that still has the
             * keys in a window that has the keyboard */
            if (g_lamp_h) {
                Oggetto *c  = ogg(g_lamp_h);
                Oggetto *rr = c ? radice(c->padre) : 0;

                if (!c || c->classe != CL_TESTO || !rr || rr->fuoco != g_lamp_h ||
                    rr->senza_fuoco) {
                    g_lamp_h = 0;
                } else if ((int)(ora - g_lamp_t) >= LAMP_MS) {
                    g_lamp_t = ora;
                    g_lamp_spento = !g_lamp_spento;
                    if (!lampeggia_casella(c)) g_lamp_spento = 0;
                }
            }
            /* (0.038) dragged rows resting a second on a lit row. The poll
             * below wakes every 200 ms, so it comes within 1.2 s. The sheet
             * goes first: the program will redraw the window under it. */
            if (g_meta_lista && !g_meta_detto && ogg(g_meta_lista) &&
                (int)(ora - g_meta_t) >= 1000) {
                g_meta_detto = 1;
                foglio_via();
                m->finestra = destinatario(g_meta_lista);
                m->msg      = EXM_DROP_HOVER;
                m->wp       = ogg(g_meta_lista)->id;
                m->lp       = (long)g_meta_riga;
                return 1;
            }
        }

        /* ! SI DORME DAVVERO, E SU TUTTE LE SORGENTI INSIEME. poll() mette il
         * processo in BLOCKED finche' non succede qualcosa; e le sorgenti sono
         * due specie diverse — la mailbox IPC da cui arrivano i tasti e i
         * clic, e le pipe da cui arriva cio' che le shell hanno scritto.
         *
         * ! E' ESATTAMENTE IL CASO PER CUI SYS_POLL E' NATA: descrittori e
         * mailbox nella stessa attesa. Guardarne una sola vorrebbe dire o una
         * finestra che non risponde al mouse mentre la shell lavora, o
         * l'uscita della shell che compare solo quando si preme un tasto. */
        {
            int nv = 0, j;
            unsigned int serve = 1 + g_term_posti + (unsigned int)g_n_guardati;

            if (serve > g_pv_posti) {
                struct pollfd *nuovo = (struct pollfd *)realloc(g_pv, serve * sizeof(struct pollfd));

                if (nuovo) { g_pv = nuovo; g_pv_posti = serve; }
            }
            /* out of memory and nothing yet: at least the mailbox is heard */
            if (g_pv) { v = g_pv; v_posti = g_pv_posti; }
            else      { v = solo_ipc; v_posti = 1; }
            /* ! poll() GUARDA LA CODA DEL KERNEL, NON LO SCAFFALE. Un messaggio
             * lasciato da parte mentre si scaricava una pagina non la fa
             * scattare: senza questo controllo resterebbe li' fino al prossimo
             * messaggio che arriva davvero, e su uno schermo fermo vuol dire
             * per sempre. */
            int gia = (int)ipc_pronto();

            v[nv].fd = FD_IPC; v[nv].events = POLLIN; v[nv].revents = 0; nv++;

            for (j = 0; j < (int)g_term_posti && nv < (int)v_posti; j++)
                if (g_term[j]->usato && g_term[j]->fd_out >= 0) {
                    v[nv].fd = g_term[j]->fd_out;
                    v[nv].events = POLLIN;
                    v[nv].revents = 0;
                    nv++;
                }

            {
                int primo_guardato = nv, quanti = g_n_guardati, k;

                for (k = 0; k < quanti && nv < (int)v_posti; k++) {
                    v[nv].fd = g_guardati[k].fd;
                    v[nv].events = POLLIN;
                    v[nv].revents = 0;
                    nv++;
                }

                /* (0.043) no longer than the caret's next blink: with 200
                 * ms steps a 500 ms blink came at 400 or 600 */
                int attesa = (bloccante && !gia) ? 200 : 0;

                if (attesa && g_lamp_h) {
                    int resta = LAMP_MS - (int)(uptime_ms() - g_lamp_t);

                    if (resta < 1) resta = 1;
                    if (resta < attesa) attesa = resta;
                }
                if (poll(v, (unsigned int)nv, attesa) <= 0
                    && !gia && !term_uscite()) continue;

                /* ! BY DESCRIPTOR, NOT BY POSITION: a function called here may
                 * remove itself (ex_watch_fd(fd, 0, 0) at the end of a
                 * download), and the table shifts under the loop. */
                for (k = primo_guardato; k < nv; k++) {
                    int q;

                    if (!(v[k].revents & (POLLIN | POLLHUP | POLLERR))) continue;
                    for (q = 0; q < g_n_guardati; q++)
                        if (g_guardati[q].fd == v[k].fd) {
                            g_guardati[q].fn(g_guardati[q].dato, v[k].fd);
                            break;
                        }
                }
            }

            /* Cio' che le shell hanno scritto si raccoglie prima dei
             * messaggi: se qualcosa e' cambiato, la finestra si ridisegna. */
            {
                int cambiato = 0;

                for (j = 0; j < (int)g_term_posti; j++) {
                    if (!g_term[j]->usato) continue;

                    if (term_leggi(g_term[j])) {
                        cambiato = 1;
                        if (!ridisegna_controllo(ogg(g_term[j]->ogg)))
                            ex_default_proc(radice_h(g_term[j]->ogg), EXM_PAINT, 0, 0);
                    }

                    term_uscite();          /* the program's own end: see there */

                    /* ! E SE IL PROGRAMMA DENTRO E' USCITO, SI DICE — una
                     * volta sola. Si consegna come un messaggio normale, cosi'
                     * l'applicazione decide lei: chiudere la finestra, dirlo,
                     * o riaprire un'altra shell. */
                    if (g_term[j]->finito && !g_term[j]->detto) {
                        g_term[j]->detto = 1;
                        m->finestra = radice_h(g_term[j]->ogg);
                        m->msg      = EXM_TERM_EXITED;
                        m->wp       = 0;
                        m->lp       = 0;
                        return 1;
                    }
                }
                if (!(v[0].revents & POLLIN) && !gia) {
                    if (cambiato) continue;
                    continue;
                }
            }
        }

        /* ! IPC_SUBITO E NON UNA SCADENZA CORTA: qui si arriva solo dopo che
         * poll() (o lo scaffale) ha detto che c'e' qualcosa, e la scadenza piu'
         * breve che il kernel sappia rappresentare e' un tick intero — dieci
         * millisecondi che la pompa dei messaggi, chiamata otto volte per giro
         * mentre si scarica, non puo' pagare. */
        if (ipc_scegli(filtro_finestra, &bloccante, &meta, buf, sizeof(buf),
                       IPC_SUBITO) < 0) continue;

        /* ! LA ZONA NUOVA SI PRENDE PRIMA DI SVEGLIARE L'APPLICAZIONE, e non
         * dopo: consegnando EXM_SIZE con i pixel ancora vecchi, la prima
         * cosa che l'applicazione fa — ridisegnarsi nella misura nuova —
         * scriverebbe oltre la fine della zona vecchia. */
        if (meta.tipo == WIN_MSG_MISURATA && meta.len >= sizeof(WinCreata)) {
            WinCreata r;

            memcpy(&r, buf, sizeof(r));
            f = da_win_id(r.id);
            if (f == 0 || !rimappa(f, &r)) continue;

            m->finestra = f;
            m->msg      = EXM_SIZE;
            m->wp       = 0;
            m->lp       = (long)((r.larghezza & 0xFFFF) |
                                 ((r.altezza & 0xFFFF) << 16));
            return 1;
        }

        /* ! LA POSIZIONE NUOVA SI PRENDE E NON SI DICE A NESSUNO: e' il
         * toolkit che si tiene aggiornato, non una notizia per
         * l'applicazione. Chi ha trascinato la finestra l'ha gia' vista
         * muoversi; a chi scrive il programma serve solo che ex_move() e
         * ex_resize() non partano da un ricordo sbagliato. */
        if (meta.tipo == WIN_MSG_POSTA && meta.len >= sizeof(WinRegione)) {
            WinRegione r;
            Oggetto   *o;

            memcpy(&r, buf, sizeof(r));
            o = ogg(da_win_id(r.id));
            if (o) { o->x = (int)r.x; o->y = (int)r.y; }
            continue;
        }

        if (meta.tipo == WIN_MSG_SISTEMA) {
            if (!g_segui) continue;
            m->finestra = g_segui;
            m->msg      = EXM_SYSTEM;
            /* wp dice quale tasto di sistema: 0 = Ctrl+Alt+Canc, 1 = il menu
             * di avvio (tasto Windows o Ctrl+Esc). */
            m->wp       = 0;
            if (meta.len >= sizeof(unsigned int)) memcpy(&m->wp, buf, sizeof(unsigned int));
            m->lp       = 0;
            return 1;
        }

        if (meta.tipo == WIN_MSG_ELENCATA || meta.tipo == WIN_MSG_ELENCO_SEGUE) {
            ExWindow a = g_segui ? g_segui : g_chiede;

            if (!elenco_prendi(meta.tipo, buf, meta.len)) continue;
            if (!a) continue;
            if (!g_segui) g_chiede = 0;
            g_el_nuovo  = 0;
            m->finestra = a;
            m->msg      = EXM_WINDOW_LIST;
            m->wp       = 0;
            m->lp       = 0;
            return 1;
        }

        if (meta.tipo != WIN_MSG_EVENTO || meta.len < sizeof(e)) continue;

        memcpy(&e, buf, sizeof(e));
        f = da_win_id(e.id);
        if (f == 0) continue;

        m->finestra = f;
        m->wp = 0;
        m->lp = (long)((e.x & 0xFFFF) | ((e.y & 0xFFFF) << 16));

        /* (0.043) the keyboard came or went (wserver 0.028): the caret of
         * the box with the focus appears or goes. The toolkit's own: the
         * program never sees it. */
        if (e.tipo == WIN_EV_FUOCO) {
            Oggetto      *rf = ogg(f);
            unsigned char ora_senza = e.tasto ? 0 : 1;

            if (rf && rf->senza_fuoco != ora_senza) {
                Oggetto *c = ogg(rf->fuoco);

                rf->senza_fuoco = ora_senza;
                if (c && c->classe == CL_TESTO) {
                    g_lamp_h = 0;               /* drawn lit when it comes back */
                    (void)lampeggia_casella(c);
                }
            }
            continue;
        }

        /* =================================================================
         * PRESSES AND RELEASES (exwin.so 0.021, ex_track_keys): the details
         * go to ex_key_info; a release and a key with no code are messages
         * of their own; a press with a code goes on as WIN_EV_TASTO, so the
         * menu, the tabs and the control with the focus see it exactly as
         * they always did.
         * ================================================================= */
        if (e.tipo == WIN_EV_PREMUTO || e.tipo == WIN_EV_RILASCIATO) {
            Oggetto *rf = ogg(f);

            /* ! WHAT THE PROGRAM DID NOT ASK FOR STOPS HERE: a program that
             * never called ex_track_keys gets the keys exactly as before,
             * plus KBD_K_UNICODE for the text controls. */
            if (rf && !rf->tasti_prog &&
                (e.tipo == WIN_EV_RILASCIATO || e.tasto == 0)) continue;
            g_tasto_info.code     = e.tasto;
            g_tasto_info.unicode  = e.x;
            g_tasto_info.physical = e.y;
            g_tasto_info.mods     = e.bottoni & KBD_MOD_TUTTI;
            g_tasto_info.repeat   = (e.bottoni & KBD_EV_RIPETUTO) != 0;
            g_tasto_info.up       = (e.tipo == WIN_EV_RILASCIATO);
            g_tasto_info.time     = e.tempo;
            g_tasto_info_ok       = 1;
            m->lp = 0;
            if (e.tipo == WIN_EV_RILASCIATO) {
                m->msg = EXM_KEY_UP;
                m->wp  = e.tasto;
                return 1;
            }
            if (e.tasto == 0) {
                avviso_via();
                m->msg = EXM_KEY_DOWN;
                return 1;
            }
            e.tipo = WIN_EV_TASTO;
        }

        /* The pointer passing with no button (@EXWIN-PASSAGGIO): only a
         * window that asked gets these, and they go straight to it — the
         * drag logic below is for a button held down. */
        if (e.tipo == WIN_EV_MOUSE_MOSSO && e.bottoni == 0) {
            /* ! SOPRA QUALE CONTROLLO, E SOLO QUANDO CAMBIA (7 ottobre 2026,
             * @EXWIN-SULMOUSE). Il movimento arriva cento volte al secondo;
             * «il puntatore e' arrivato su questo controllo» succede una
             * volta, ed e' quello che serve a chi vuole mostrare un aiuto o
             * cambiare un colore: EXM_MOUSE_OVER al posto di QUEL movimento,
             * con l'id in wp e il controllo in lp. Gli altri movimenti
             * restano EXM_MOUSE_ENTER, come prima. */
            ExWindow c = controllo_in(f, (int)e.x, (int)e.y);

            g_punta_x = (int)e.x;
            g_punta_y = (int)e.y;
            if (c && ogg(c)->classe == CL_TERMINALE) {          /* (0.046) ?1003 */
                Terminale *tt = term_di(ogg(c));

                if (tt && tt->mouse == 1003) term_mouse_moto(tt, ogg(c), (int)e.x, (int)e.y, 35);
            }
            if (c != g_sopra_c || f != g_sopra_f) {
                sopra_cambia(g_sopra_c, c);
                g_sopra_f = f;
                g_sopra_c = c;
                avviso_via();
                if (c) {
                    m->msg = EXM_MOUSE_OVER;
                    m->wp  = ogg(c)->id;
                    m->lp  = (long)c;
                    return 1;
                }
            }
            m->msg = EXM_MOUSE_ENTER;
            return 1;
        }
        if (e.tipo == WIN_EV_USCITO) {
            /* ! «USCITO» ARRIVA ANCHE A OGNI CLIC, e non e' un'uscita: il
             * server smette di mandare il passaggio finche' un bottone e'
             * giu', e lo dice cosi'. Dimenticare su quale controllo si era
             * vorrebbe dire richiamare <nome>_MouseOver appena il bottone
             * torna su — l'aiuto che ricompare sotto il dito di chi ha appena
             * cliccato. Col bottone giu' il riquadro si toglie e basta. */
            if (!g_sopra_giu) {
                sopra_cambia(g_sopra_c, 0);
                g_sopra_f = 0;
                g_sopra_c = 0;
            }
            avviso_via();
            m->msg = EXM_MOUSE_LEAVE;
            m->lp  = 0;
            return 1;
        }

        /* Un tasto o un bottone: il riquadro accanto al puntatore ha finito. */
        if (e.tipo == WIN_EV_TASTO || e.tipo == WIN_EV_MOUSE_GIU) avviso_via();
        if (e.tipo == WIN_EV_MOUSE_GIU) g_sopra_giu = 1;
        if (e.tipo == WIN_EV_MOUSE_SU) {
            /* Rilasciato altrove (un trascinamento finito fuori): li' si' che
             * il puntatore se n'e' andato, e il prossimo arrivo conta. */
            g_sopra_giu = 0;
            if (g_sopra_f != f || controllo_in(f, (int)e.x, (int)e.y) != g_sopra_c) {
                sopra_cambia(g_sopra_c, 0);
                g_sopra_f = 0;
                g_sopra_c = 0;
            }
        }

        switch (e.tipo) {
        case WIN_EV_CHIUDI:     m->msg = EXM_CLOSE;    return 1;
        case WIN_EV_SCHERMO:    m->msg = EXM_SCREEN;   return 1;   /* lp: w | h << 16 */
        case WIN_EV_DESTRO: {
            ExWindow c = controllo_in(f, (int)e.x, (int)e.y);
            Oggetto   *co = ogg(c);

            if (co && co->classe == CL_ALBERO) albero_destro(co, (int)e.x, (int)e.y);
            if (co && co->classe == CL_TERMINALE) {     /* (0.046) button 3, press and release */
                Terminale *t = term_di(co);

                if (t && t->mouse && !(e.tasto & KBD_MOD_SHIFT)) {
                    unsigned int k = term_cella(co, t, (int)e.x, (int)e.y);

                    term_mouse_manda(t, k, 2, 0);
                    term_mouse_manda(t, k, 2, 1);
                    continue;
                }
            }
            if (co && co->classe == CL_GRIGLIA) {
                griglia_destro(co, (int)e.x, (int)e.y);
                ridisegna_finestra(f);
            }
            /* su una lista si sceglie prima la riga sotto il puntatore */
            if (co && co->classe == CL_LISTA) {
                Lista *L = lista_di(co);
                lista_punta(co, (int)e.x, (int)e.y);
                /* una riga fuori dal gruppo scelto ne diventa l'unica */
                if (L && L->multi && L->sel < L->n && !L->segni[L->sel]) lista_uno(L);
                ridisegna_finestra(f);
            }
            m->msg = EXM_RIGHT_CLICK;
            m->wp  = (unsigned int)c;
            return 1;
        }
        case WIN_EV_ROTELLA:
            if (combo_rotella(f, (int)e.tasto) ||
                rotella_controllo(f, (int)e.x, (int)e.y, (int)e.tasto)) {
                ridisegna_finestra(f);
                continue;
            }
            m->msg = EXM_WHEEL;
            m->wp  = e.tasto;
            return 1;
        case WIN_EV_TASTO:
            /* ! IL TASTO ARRIVA GIA' TRADOTTO dal servizio 'kbd': carattere
             * nei bit bassi, tasti speciali da 0x100, modificatori in alto.
             * Qui non si tocca nessuna mappa di tastiera — quella e' di chi
             * la tastiera la possiede, e cambia a caldo con `keymap`. */
            /* ! IL MENU GUARDA I TASTI PRIMA DEL CONTROLLO COL FUOCO, e non
             * dopo: con una tendina aperta le frecce muovono la tendina, non
             * la lista sotto. Ma a menu chiuso lascia passare tutto tranne
             * F10 — vedi menu_tasto(). */
            {
                unsigned int cmd = 0;

                if (menu_tasto(f, e.tasto, &cmd)) {
                    ridisegna_finestra(f);
                    /* ! L'APPLICAZIONE SI RIDISEGNA ANCHE LEI (27 settembre
                     * 2026): la base rifa' solo i controlli, e il display di
                     * Calctor spariva a ogni tendina aperta. Stessa regola
                     * della casella di testo, qui sotto. */
                    if (cmd == 0) { m->msg = EXM_PAINT; m->wp = 0; m->lp = 0; return 1; }
                    m->msg = EXM_COMMAND;
                    m->wp  = cmd;
                    return 1;
                }
            }

            /* Le schede di documenti: Ctrl+Tab, Ctrl+W... da tutta la
             * finestra, prima del controllo col fuoco (che per Ctrl+Tab
             * sposterebbe il fuoco). */
            {
                unsigned int msg = 0, wp = 0;
                long         lp = 0;
                ExWindow   t = schede_tasto(f, e.tasto, &msg, &wp, &lp);

                if (t) {
                    ridisegna_finestra(f);
                    m->finestra = destinatario(t);
                    m->msg = msg;
                    m->wp  = wp;
                    m->lp  = lp;
                    return 1;
                }
            }

            if (tasto_e_cambio(f, e.tasto, m)) return 1;
            if (g_tasto_preso) {
                /* =========================================================
                 * ! CONSUMATO DA UNA CASELLA — MA L'APPLICAZIONE VA AVVISATA
                 * LO STESSO, e qui c'era scritto il contrario.
                 *
                 * `ex_default_proc(EXM_PAINT)` rifa' lo SFONDO della
                 * finestra e i controlli del toolkit. Per una finestra fatta
                 * di soli controlli e' tutto, e non svegliare l'applicazione
                 * a ogni lettera era un risparmio giusto. Ma una finestra che
                 * disegna ANCHE del suo — il browser dipinge la pagina, e
                 * l'editor di testo che verra' dipingera' il testo — si vedeva
                 * cancellare quel disegno a ogni tasto battuto in una casella:
                 * bastava scrivere nella barra dell'indirizzo per far sparire
                 * la pagina, e restava sparita finche' qualcos'altro non
                 * provocava un ridisegno.
                 *
                 * ! IL MESSAGGIO IN PIU' COSTA UN NIENTE, ed e' il confronto
                 * che conta: un messaggio per ogni TASTO BATTUTO — non per
                 * ogni pixel di mouse mosso, che e' il caso per cui quella
                 * regola era nata. Chi non disegna niente di suo non fa
                 * niente e paga solo il giro del ciclo.
                 * ========================================================= */
                ridisegna_finestra(f);
                m->msg = EXM_PAINT;
                m->wp  = 0;
                m->lp  = 0;
                return 1;
            }
            m->msg = EXM_KEY;
            m->wp  = e.tasto;
            return 1;
        /* ! IL TRASCINAMENTO VA AL CONTROLLO CHE HA PRESO IL BOTTONE, non a
         * quello sotto il puntatore, e non sveglia l'applicazione: allargare
         * una selezione e' lavoro del controllo, e un messaggio per ogni
         * pixel percorso sarebbe un fiume per chi non lo guarda. */
        case WIN_EV_MOUSE_MOSSO: {
            Oggetto *co = ogg(g_trascinato);

            /* the drop-down's thumb, held (combo_trascina) */
            if (g_combo_presa >= 0) {
                if (combo_trascina(f, (int)e.y)) ridisegna_finestra(f);
                continue;
            }

            /* ! LA FINESTRA TRASCINATA SI SERVE PRIMA DI TUTTO, e non sveglia
             * l'applicazione: spostare una finestra figlia e' lavoro del
             * toolkit, e un messaggio per ogni pixel percorso sarebbe un fiume
             * per chi non lo guarda — la stessa regola della selezione in una
             * lista. */
            if (g_mdi_trascina) {
                mdi_sposta(g_mdi_trascina, (int)e.x, (int)e.y);
                ridisegna_finestra(f);
                continue;
            }
            if (g_mdi_ridim) {
                mdi_ridimensiona((int)e.x, (int)e.y);
                ridisegna_finestra(f);
                continue;
            }

            /* ! IL PULSANTE SI ALZA SE IL DITO SCIVOLA VIA, e si riabbassa se
             * torna. Senza, «scivolare fuori per annullare» resterebbe una
             * cosa vera che non si vede: il pulsante continuerebbe a sembrare
             * premuto mentre ormai non farebbe piu' niente, e chi guarda
             * crederebbe di aver comandato. Il disegno deve dire in ogni
             * istante cosa succedera' alzando il dito adesso. */
            {
                Oggetto *pr = ogg(g_premuto);

                if (pr && pr->usato &&
                    (come_pulsante(pr) || pr->classe == CL_SPUNTA ||
                     pr->classe == CL_RADIO)) {
                    unsigned int giu =
                        (controllo_in(f, (int)e.x, (int)e.y) == g_premuto);

                    if (giu != pr->premuto) {
                        pr->premuto = giu;
                        ridisegna_finestra(f);
                    }
                }
            }

            /* ! IL TRASCINAMENTO DI UNA BARRA SVEGLIA L'APPLICAZIONE A OGNI
             * PIXEL, e qui la regola della lista si rovescia apposta. Una
             * lista trascinata dice «ho scelto» una volta sola, al rilascio,
             * perche' le righe attraversate non interessano a nessuno; una
             * barra trascinata E' il documento che scorre, e mandarne notizia
             * solo al rilascio vorrebbe dire un cursore che si muove sopra una
             * pagina ferma. */
            if (co && co->classe == CL_SCORRI) {
                int spess, gola, cp, cl, ox, oy;
                int oriz = scorri_geo(co, &spess, &gola, &cp, &cl);
                unsigned int prima = co->valore;

                origine(co, &ox, &oy);
                scorri_trascina(co,
                                (oriz ? ((int)e.x - ox - co->x)
                                      : ((int)e.y - oy - co->y)) - spess,
                                g_scorri_presa);
                if (co->valore == prima) continue;
                ridisegna_finestra(f);
                m->finestra = destinatario(g_trascinato);
                m->msg = EXM_COMMAND;
                m->wp  = co->id;
                m->lp  = (long)co->valore;
                return 1;
            }

            if (co && co->classe == CL_AREA) {
                if (g_area_barra) area_barra_trascina(co, (int)e.x, (int)e.y);
                else              area_punta(co, (int)e.x, (int)e.y);
                if (!ridisegna_controllo(co)) ridisegna_finestra(f);
                continue;
            }
            if (co && co->classe == CL_TERMINALE) {
                Terminale   *t = term_di(co);
                unsigned int k = t ? term_cella(co, t, (int)e.x, (int)e.y) : 0;

                if (t && t->m_giu) {        /* (0.046) the program has the mouse */
                    if (t->mouse >= 1002) term_mouse_moto(t, co, (int)e.x, (int)e.y, 32);
                    continue;
                }
                if (t && t->sel && !(t->sel == 1 && k == t->sa) && !(t->sel == 2 && k == t->sb)) {
                    t->sb  = k;
                    t->sel = 2;
                    if (!ridisegna_controllo(co)) ridisegna_finestra(f);
                }
                continue;
            }
            if (co && co->classe == CL_GRIGLIA) {
                if (griglia_trascina(co, (int)e.x, (int)e.y)) ridisegna_finestra(f);
                continue;
            }
            if (co && co->classe == CL_ALBERO) {
                if (albero_trascina(co, (int)e.x, (int)e.y)) ridisegna_finestra(f);
                continue;
            }
            if (co && co->classe == CL_LISTA && g_el_attivo) {
                Lista *L = lista_di(co);

                if (L) {
                    elastico_muovi(co, L, (int)e.x, (int)e.y);
                    if (g_el_mosso && !ridisegna_controllo(co)) ridisegna_finestra(f);
                }
                continue;
            }
            if (co && co->classe == CL_LISTA && g_lista_barra) {
                lista_barra_trascina(co, (int)e.y);
                if (!ridisegna_controllo(co)) ridisegna_finestra(f);
                continue;
            }
            if (co && co->classe == CL_LISTA) {
                /* ! FUORI DALLA LISTA LA SCELTA NON SI MUOVE (29 settembre
                 * 2026): chi trascina via delle righe — verso una cartella
                 * dell'albero del file manager — le porta con se', e la
                 * scelta non deve scorrere dietro al puntatore. */
                if (controllo_in(f, (int)e.x, (int)e.y) == g_trascinato) {
                    Lista *L = lista_di(co);
                    unsigned int prima = L ? L->sel : 0;

                    foglio_via();               /* back inside: no sheet */
                    if (meta_aggiorna(f, g_trascinato, 0, 0)) ridisegna_finestra(f);
                    lista_punta(co, (int)e.x, (int)e.y);
                    if (L && L->multi && L->sel != prima && !L->segni[L->sel]) lista_uno(L);
                    if (!ridisegna_controllo(co)) ridisegna_finestra(f);
                } else if (lista_di(co) && lista_di(co)->n > 0) {
                    /* out of the list: the rows travel, the sheet shows it;
                     * (0.038) the sheet goes first, so that the lit row is
                     * drawn on the screen and not under the sheet's copy */
                    if (meta_aggiorna(f, g_trascinato, (int)e.x, (int)e.y)) {
                        foglio_via();
                        ridisegna_finestra(f);
                    }
                    foglio_a(f, (int)e.x, (int)e.y, lista_molte(lista_di(co)));
                }
                continue;
            }
            m->msg = EXM_MOUSE_MOVE;
            return 1;
        }

        case WIN_EV_MOUSE_SU: {
            foglio_via();                       /* the dragged rows' sheet */
            if (meta_aggiorna(f, 0, 0, 0)) ridisegna_finestra(f);   /* (0.038) */
            g_area_barra = 0;                   /* a thumb, if one was held */
            g_combo_presa = -1;
            g_lista_barra = 0;
            griglia_su();
            g_mdi_trascina = 0;
            /* (0.036) an MDI child resized: its new client size, as EXM_SIZE
             * gives it to a window */
            if (g_mdi_ridim) {
                ExWindow rf = g_mdi_ridim;
                Oggetto *ro = ogg(rf);

                g_mdi_ridim = 0;
                if (ro && ro->proc && (ro->w != g_mdi_w0 || ro->h != g_mdi_h0)) {
                    int cx, cy, cw, ch;

                    mdi_client(ro, &cx, &cy, &cw, &ch);
                    m->finestra = rf;
                    m->msg      = EXM_SIZE;
                    m->wp       = 0;
                    m->lp       = (long)(((unsigned int)cw & 0xFFFF) |
                                         (((unsigned int)ch & 0xFFFF) << 16));
                    return 1;
                }
                continue;
            }
            /* (0.035) a tree: a drag that ends on another item moves it */
            {
                Oggetto *ta = ogg(g_trascinato);

                if (ta && ta->classe == CL_ALBERO) {
                    ExWindow th = g_trascinato;
                    long     ev = albero_su(ta);

                    ridisegna_finestra(f);
                    if (ev) {
                        g_trascinato = 0;
                        m->finestra = destinatario(th);
                        m->msg = EXM_COMMAND;
                        m->wp  = ta->id;
                        m->lp  = ev;
                        return 1;
                    }
                }
            }
            /* =================================================================
             * ! QUI PARTE IL COMANDO, ed e' il rilascio a farlo partire.
             *
             * Il perche' sta accanto a CL_PULSANTE in WIN_EV_MOUSE_GIU. Qui
             * c'e' la seconda meta': il comando parte SOLO se il dito si alza
             * ancora sopra il pulsante su cui si era posato. Scivolare via
             * prima di alzarlo annulla, e non serve spiegarlo a nessuno —
             * chiunque abbia usato un mouse lo sa gia' senza saperlo.
             *
             * ! I PULSANTI SI ALZANO TUTTI, non solo quello sotto il
             * puntatore: chi preme e poi trascina fuori lascerebbe altrimenti
             * un pulsante schiacciato per sempre.
             * ============================================================= */
            /* (0.038) the rubber band ends: what it chose, or the click it was */
            if (g_el_attivo) {
                Oggetto *co = ogg(g_trascinato);
                Lista   *L  = co ? lista_di(co) : 0;
                ExWindow quale = g_trascinato;

                g_trascinato = 0;
                if (L && !g_el_mosso) {
                    if (g_el_riga < L->n) {
                        L->sel = g_el_riga;
                        lista_segui(L);
                        /* out of the name a plain click chooses that row
                         * alone: from here rows are not dragged, so there is
                         * no group to keep */
                        if (g_el_mod & (KBD_MOD_CTRL | KBD_MOD_SHIFT)) lista_clic_multi(L, g_el_mod);
                        else                                         lista_uno(L);
                    } else if (!(g_el_mod & KBD_MOD_CTRL)) {
                        memset(L->segni, 0, L->n);
                    }
                }
                elastico_fine();
                ridisegna_finestra(f);
                if (!L) continue;
                m->finestra = destinatario(quale);
                m->msg = EXM_COMMAND;
                m->wp  = co->id;
                m->lp  = (long)(1 << 8);        /* column 0, not "open" */
                return 1;
            }
            unsigned int cmd_id = 0;
            long         cmd_lp = 0;
            ExWindow   cmd_h  = 0;
            {
                Oggetto *pr = ogg(g_premuto);
                int j, cambiato = 0;

                if (pr && pr->usato &&
                    (come_pulsante(pr) || pr->classe == CL_SPUNTA ||
                     pr->classe == CL_RADIO) &&
                    controllo_in(f, (int)e.x, (int)e.y) == g_premuto) {
                    cmd_id = pr->id;
                    cmd_h  = g_premuto;
                    /* ! E' QUI CHE LA SPUNTA CAMBIA, non alla pressione: fino
                     * a questo istante il dito poteva ancora scivolare via. */
                    if (!come_pulsante(pr)) {
                        spunta_scatta(pr);
                        cmd_lp = (long)pr->valore;
                    }
                }

                g_premuto = 0;

                for (j = 0; j < (int)g_ogg_posti; j++)
                    if ((*OGG(j)).usato && (*OGG(j)).premuto) {
                        (*OGG(j)).premuto = 0;
                        cambiato = 1;
                    }
                if (cambiato) ridisegna_finestra(f);
            }

            /* ! IL PULSANTE SI SERVE PRIMA DELLA LISTA TRASCINATA. Sono due
             * cose che non possono essere vere insieme — o si e' posato il
             * dito su un pulsante o dentro una lista — ma l'ordine va scelto
             * lo stesso, o domani lo sceglie il caso. */
            if (cmd_id) {
                g_trascinato = 0;
                m->finestra = destinatario(cmd_h);
                m->msg = EXM_COMMAND;
                m->wp  = cmd_id;
                m->lp  = cmd_lp;
                return 1;
            }

            /* ! SCEGLIERE TRASCINANDO E' SCEGLIERE, e va detto all'applicazione
             * come lo si dice per un clic — ma UNA VOLTA SOLA, al rilascio, e
             * solo se la riga e' davvero cambiata. Dirlo a ogni riga
             * attraversata vorrebbe dire, in un file manager, rileggere una
             * directory per ogni voce sfiorata dal puntatore. */
            {
                Oggetto *co = ogg(g_trascinato);
                Lista   *L  = co ? lista_di(co) : 0;

                ExWindow quale = g_trascinato;

                /* (0.031) a terminal's selection goes to the clipboard */
                if (co && co->classe == CL_TERMINALE) {
                    Terminale *t = term_di(co);

                    if (t && t->m_giu) {    /* (0.046) the release, to the program */
                        t->m_giu = 0;
                        term_mouse_manda(t, term_cella(co, t, (int)e.x, (int)e.y), 0, 1);
                    } else {
                        if (t && t->sel == 1) t->sel = 0;   /* a click, no drag */
                        if (t) term_sel_copia(t);
                    }
                }

                g_trascinato = 0;

                /* ! LASCIATO SU UN ALTRO CONTROLLO (29 settembre 2026,
                 * @FM-TRASCINA): righe di una lista portate sopra un altro
                 * controllo della stessa finestra. L'applicazione riceve
                 * EXM_DROP con i due id e il punto; che cosa voglia dire
                 * — copiare dei file in una cartella — lo sa lei. */
                if (L) {
                    ExWindow dove = controllo_in(f, (int)e.x, (int)e.y);
                    Oggetto   *od   = ogg(dove);

                    if (od && dove != quale) {
                        m->finestra = destinatario(quale);
                        m->msg = EXM_DROP;
                        m->wp  = (co->id & 0xFFFFu) | ((unsigned int)od->id << 16);
                        return 1;
                    }
                }
                if (L && L->sel != g_tras_sel) {
                    m->finestra = destinatario(quale);
                    m->msg = EXM_COMMAND;
                    m->wp  = co->id;
                    m->lp  = 0;         /* ne' aperto ne' su una colonna */
                    return 1;
                }
            }

            m->msg = EXM_MOUSE_UP;
            return 1;
        }
        case WIN_EV_MOUSE_GIU: {
            /* ! IL CLIC SU UN PULSANTE DIVENTA EXM_COMMAND, e il messaggio
             * grezzo non arriva all'applicazione. E' cio' che distingue un
             * toolkit da un pannello di pixel: chi scrive l'applicazione
             * guarda l'id del pulsante, non le coordinate. */
            ExWindow c;
            Oggetto *co;
            int      doppio;

            /* ! IL MENU GUARDA IL CLIC PRIMA DI TUTTI, perche' una tendina
             * aperta COPRE i controlli: un clic dentro la tendina cade sopra
             * un pulsante che si vede solo a menu chiuso, e senza questo
             * controllo sarebbe quel pulsante a riceverlo. */
            {
                unsigned int cmd = 0;

                if (menu_clic(f, (int)e.x, (int)e.y, &cmd)) {
                    ridisegna_finestra(f);
                    if (cmd == 0) { m->msg = EXM_PAINT; m->wp = 0; m->lp = 0; return 1; }
                    m->msg = EXM_COMMAND;
                    m->wp  = cmd;
                    return 1;
                }
            }

            /* ! E SUBITO DOPO LA TENDINA DI UN COMBO, per la stessa ragione
             * per cui il menu guarda per primo: e' aperta, copre, e il clic e'
             * suo dovunque cada. Vedi combo_clic. */
            {
                unsigned int cid = 0;
                int scelto = 0;
                ExWindow quale = 0;

                if (combo_clic(f, (int)e.x, (int)e.y, &cid, &scelto, &quale)) {
                    ridisegna_finestra(f);
                    if (!scelto) { m->msg = EXM_PAINT; m->wp = 0; m->lp = 0; return 1; }
                    m->finestra = destinatario(quale);
                    m->msg = EXM_COMMAND;
                    m->wp  = cid;
                    m->lp  = (long)(scelto - 1);
                    return 1;
                }
            }

            /* ! E POI IL CONTENITORE MDI: una finestra figlia copre quel che
             * ha sotto esattamente come una tendina, e in piu' il clic la
             * porta davanti. Vedi mdi_clic. */
            {
                ExWindow chiudi = 0;
                int esito = mdi_clic(f, (int)e.x, (int)e.y, &chiudi);

                if (esito != 0) {
                    ridisegna_finestra(f);
                    if (chiudi) {
                        /* ! LA CHIUSURA VA ALLA FINESTRA FIGLIA, non
                         * all'applicazione: e' lei che deve poter dire di no,
                         * o salvare prima di andarsene. Chi non la gestisce
                         * ricade sulla base, che la distrugge — e NON esce dal
                         * programma, come farebbe per una finestra vera. */
                        m->finestra = chiudi;
                        m->msg = EXM_CLOSE;
                        m->wp  = 0;
                        m->lp  = 0;
                        return 1;
                    }
                    if (esito == 1) continue;
                }
            }

            c  = controllo_in(f, (int)e.x, (int)e.y);
            co = ogg(c);

            /* Si chiede SEMPRE, anche quando la risposta non serve: e' la
             * chiamata stessa che si segna il clic per la volta dopo. */
            doppio = doppio_clic(c, (int)e.x, (int)e.y, e.tempo);
            griglia_altrove(f, c);

            /* ! UN PULSANTE NON SI PRENDE LA TASTIERA, e la differenza si vede
             * usando il file manager: premuto «Su» col mouse, le frecce non
             * muovevano piu' la selezione: il fuoco era passato al pulsante,
             * che i tasti non li usa — non consuma nemmeno l'Invio (vedi
             * tasto_al_fuoco) — e da li' non tornava indietro da solo.
             *
             * ! IL FUOCO VA A CHI SE NE FA QUALCOSA: una casella, una lista,
             * un'area, un terminale. Un pulsante lo si raggiunge con Tab, che
             * e' il modo in cui lo si chiede apposta invece di ottenerlo per
             * caso premendolo. */
            if (co && !come_pulsante(co)) fuoco_metti(f, c);
            if (co && co->classe == CL_TESTO) {
                int ox, oy;

                origine(co, &ox, &oy);
                casella_clic(co, (int)e.x, ox + co->x + 3);
            }

            /* =============================================================
             * ! PREMERE NON E' ANCORA COMANDARE.
             *
             * Fino a oggi EXM_COMMAND partiva qui, alla pressione. E' il
             * comportamento che si scrive per primo perche' e' il piu' corto,
             * ed e' anche quello che toglie a chi usa il programma l'unica
             * possibilita' di RIPENSARCI: un pulsante premuto per sbaglio era
             * gia' un pulsante eseguito. Su «Esci» o «Spegni» la differenza
             * non e' estetica.
             *
             * Ovunque — dai Macintosh in poi — un pulsante si arma premendo e
             * spara alzando il dito, e scivolare via prima di alzarlo annulla.
             * Qui si fa lo stesso: adesso si segna soltanto chi e' giu', il
             * disegno lo mostra sprofondato, e il comando parte da
             * WIN_EV_MOUSE_SU se il puntatore e' ancora sopra.
             * ============================================================= */
            if (co && come_pulsante(co)) {
                co->premuto = 1;
                g_premuto   = c;
                ridisegna_finestra(f);
                continue;
            }

            /* ! LA SPUNTA E IL RADIO SI ARMANO COME UN PULSANTE, e cambiano
             * valore solo quando il dito si alza ancora sopra: e' la stessa
             * regola di qui sopra, e vale a maggior ragione per una spunta —
             * un'opzione accesa per sbaglio non si vede finche' non fa danno,
             * mentre un pulsante premuto per sbaglio almeno succede subito. */
            if (co && (co->classe == CL_SPUNTA || co->classe == CL_RADIO)) {
                co->premuto = 1;
                g_premuto   = c;
                ridisegna_finestra(f);
                continue;
            }

            /* ! LA BARRA INVECE AGISCE SUBITO, e non e' un'incoerenza: una
             * freccia tenuta premuta deve scorrere, e il cursore si prende e
             * si trascina — non c'e' niente da «armare». Chi tiene premuto su
             * una freccia si aspetta che scorra, non che aspetti il rilascio. */
            if (co && co->classe == CL_SCORRI) {
                int presa = 0;

                if (scorri_clic(co, (int)e.x, (int)e.y, &presa)) {
                    g_trascinato   = c;
                    g_scorri_presa = presa;
                    continue;               /* preso il cursore: niente e' cambiato */
                }
                ridisegna_finestra(f);
                m->finestra = destinatario(c);
                m->msg = EXM_COMMAND;
                m->wp  = co->id;
                m->lp  = (long)co->valore;
                return 1;
            }

            if (co && co->classe == CL_TAB) {
                int   k, z = tab_zona(co, (int)e.x, &k);
                Voci *V = voci_di(co);

                if (!V) continue;
                if (z == 3 || z == 4) {             /* le frecce scorrono */
                    if (z == 3 && V->primo > 0) V->primo--;
                    if (z == 4 && V->primo + 1 < V->n) V->primo++;
                    if (V->sel < V->primo) V->sel = V->primo;
                    ridisegna_finestra(f);
                    m->finestra = destinatario(c);
                    m->msg = EXM_COMMAND;
                    m->wp  = co->id;
                    m->lp  = (long)V->sel;
                    return 1;
                }
                if (z == 2) {                       /* la X: decide il programma */
                    m->finestra = destinatario(c);
                    m->msg = EXM_TAB_CLOSE;
                    m->wp  = co->id;
                    m->lp  = (long)k;
                    return 1;
                }
                if (k < 0) continue;
                V->sel = (unsigned int)k;
                ridisegna_finestra(f);
                m->finestra = destinatario(c);
                m->msg = EXM_COMMAND;
                m->wp  = co->id;
                m->lp  = (long)k;
                return 1;
            }

            /* Aprire la tendina non e' scegliere: non si manda niente. */
            if (co && co->classe == CL_COMBO) {
                g_combo_aperto = c;
                if (voci_di(co)) voci_di(co)->segui = 1;
                ridisegna_finestra(f);
                continue;
            }

            /* ! UN CLIC SU UNA LISTA SCEGLIE LA RIGA, e l'applicazione lo
             * riceve come EXM_COMMAND con l'id della lista — lo stesso
             * messaggio dell'Invio, perche' sono la stessa decisione presa in
             * due modi. Chi vuole distinguere «ho scelto» da «ho aperto»
             * guarda EX_IS_OPEN(lp): il doppio clic lo accende come l'Invio. */
            /* (0.031) a terminal: the press anchors a selection, the old one
             * goes; a double click takes the word (copied on release) */
            if (co && co->classe == CL_TERMINALE) {
                Terminale *t = term_di(co);

                /* (0.046) a program that asked for the mouse gets the
                 * press; Shift keeps the selection, as in xterm */
                if (t && t->mouse && !(e.tasto & KBD_MOD_SHIFT)) {
                    unsigned int k = term_cella(co, t, (int)e.x, (int)e.y);

                    t->m_giu = 1;
                    t->m_ult = k;
                    term_mouse_manda(t, k, 0, 0);
                    g_trascinato = c;
                    continue;
                }
                if (t) {
                    unsigned int k = term_cella(co, t, (int)e.x, (int)e.y);

                    t->sa = t->sb = k;
                    t->sel = 1;
                    if (doppio) term_sel_parola(t, k);
                    g_trascinato = c;
                    if (!ridisegna_controllo(co)) ridisegna_finestra(f);
                }
                continue;
            }

            if (co && co->classe == CL_AREA) {
                Area *A = area_di(co);

                /* (0.048) a click on a row of the helper's box writes it, as
                 * Enter would; any other click closes box and tip */
                if (A && A->gancio) {
                    int riga_box = area_aiuto_riga(A, (int)e.x, (int)e.y);

                    if (riga_box >= 0) {
                        Oggetto *rd = radice(f);

                        A->gancio(A->gancio_dato, c, (unsigned int)riga_box, EX_AREA_SCELTA);
                        ridisegna_finestra(f);
                        if (!rd || !rd->avvisa_cambi || !ogg(c)) continue;
                        m->finestra = destinatario(c);
                        m->msg = EXM_CHANGED;
                        m->wp  = co->id;
                        m->lp  = (long)c;
                        return 1;
                    }
                    A->gancio(A->gancio_dato, c, 0, EX_AREA_CLIC);
                }

                /* A press on a scroll bar moves the view, not the caret. */
                if (area_barra_clic(co, (int)e.x, (int)e.y)) {
                    g_trascinato = c;
                    if (!ridisegna_controllo(co)) ridisegna_finestra(f);
                    continue;
                }

                area_punta(co, (int)e.x, (int)e.y);

                /* ! IL CLIC POSA L'ANCORA E TOGLIE LA SELEZIONE DI PRIMA, e il
                 * trascinamento la allarga da li'. E' l'unica sequenza che non
                 * stupisce: chi clicca ha smesso di essere interessato a cio'
                 * che aveva scelto prima. */
                if (A) { A->sel = 1; A->ax = A->cx; A->ay = A->cy; }

                g_trascinato = c;
                ridisegna_finestra(f);
                continue;
            }

            if (co && co->classe == CL_ALBERO) {
                long ev = albero_giu(co, (int)e.x, (int)e.y, doppio);

                g_trascinato = c;
                ridisegna_finestra(f);
                if (!ev || !ogg(c)) continue;
                m->finestra = destinatario(c);
                m->msg = EXM_COMMAND;
                m->wp  = co->id;
                m->lp  = ev;
                return 1;
            }
            if (co && co->classe == CL_GRIGLIA) {
                long ev = griglia_giu(co, (int)e.x, (int)e.y, doppio);

                g_trascinato = c;
                ridisegna_finestra(f);
                if (!ev || !ogg(c)) continue;
                m->finestra = destinatario(c);
                m->msg = EXM_COMMAND;
                m->wp  = co->id;
                m->lp  = ev;
                return 1;
            }

            if (co && co->classe == CL_LISTA) {
                Lista *L;

                /* Sulla barra si scorre: nessuna riga scelta, niente comando. */
                if (lista_barra_clic(co, (int)e.x, (int)e.y)) {
                    g_trascinato = c;
                    if (!ridisegna_controllo(co)) ridisegna_finestra(f);
                    continue;
                }

                /* (0.038) the rubber band: not on a double click, which
                 * still opens the row under it */
                if (!doppio && elastico_parte(co, lista_di(co), (int)e.x, (int)e.y, e.tasto)) {
                    g_trascinato = c;
                    continue;
                }

                lista_punta(co, (int)e.x, (int)e.y);
                g_trascinato = c;
                L = lista_di(co);
                lista_clic_multi(L, e.tasto);
                g_tras_sel = L ? L->sel : 0;
                ridisegna_finestra(f);
                m->finestra = destinatario(c);
                m->msg = EXM_COMMAND;
                m->wp  = co->id;
                /* La colonna sta nei bit alti aumentata di uno, il «aprire»
                 * nel bit zero: vedi EX_COLUMN e EX_IS_OPEN in exwin.h. */
                m->lp  = (long)(((lista_colonna(co, (int)e.x) + 1) << 8) |
                                (doppio ? 1 : 0));
                return 1;
            }

            /* ! IL DOPPIO CLIC CHE NESSUN CONTROLLO HA INTERPRETATO ARRIVA
             * ALL'APPLICAZIONE COM'E'. Sullo sfondo della scrivania, su
             * un'immagine, su qualunque cosa un programma disegni da se': li'
             * il toolkit non sa cosa voglia dire, e chi lo sa e' chi ha
             * disegnato. */
            m->msg = doppio ? EXM_DOUBLE_CLICK : EXM_MOUSE_DOWN;
            /* ! I MODIFICATORI DEL CLIC IN wp (29 settembre 2026): il server
             * li manda da wserver 0.006, e Ctrl+clic su un collegamento apre
             * una finestra nuova. Prima wp era sempre 0. */
            m->wp  = e.tasto;
            return 1;
        }
        default:
            m->msg = EXM_PAINT;
            return 1;
        }
    }
}

int ex_get_message(ExMsg *m) { return prendi_msg(m, 1); }

/* ! RENDE 0 ANCHE QUANDO L'APPLICAZIONE STA USCENDO, come l'altra: chi la usa
 * dentro un'attesa deve accorgersi che non ha piu' senso aspettare. */
int ex_peek_message(ExMsg *m) { return prendi_msg(m, 0); }

/* =============================================================================
 * tendine_ancora_sopra — an open drop-down goes back on top of what the
 * application drew (23 September 2026)
 *
 * ex_update() draws the open menu and combo drop-downs last, and that is
 * right for everything the TOOLKIT draws. But an application that paints
 * something of its own in its EXM_PAINT — archivi's header row, right
 * under the menu bar — usually does it AFTER calling the base, and so over
 * the drop-down that the base had just put on top. Reported as «the menu is
 * covered by the bar below it as soon as it opens with the mouse».
 *
 * ! HERE, AND NOT IN EVERY APPLICATION: the same shape is in every program
 * that draws its own pixels, and asking each of them to end with
 * ex_update() is a rule that the next program forgets. Only when a
 * drop-down is actually open, so it costs nothing otherwise.
 * ============================================================================= */
static void tendine_ancora_sopra(ExWindow f)
{
    ExWindow rh = radice_h(f);
    Menu      *M  = menu_della_finestra(rh);
    Oggetto   *c  = ogg(g_combo_aperto);
    int        a, b, w, h;

    if ((M && menu_tendina_dove(M, &a, &b, &w, &h)) ||
        (c && c->classe == CL_COMBO && radice(c->padre) == ogg(rh)))
        ex_update(rh);
}

void ex_dispatch(const ExMsg *m)
{
    Oggetto *o = ogg(m->finestra);

    if (!o) return;

    if (o->proc) {
        long esito = o->proc(m->finestra, m->msg, m->wp, m->lp);

        /* Handled, and the procedure says there is nothing to redraw (see
         * EX_NO_REDRAW in exwin.h). Only the drop-downs are put back on
         * top, in case the procedure drew under them. */
        if (esito == EX_NO_REDRAW) {
            tendine_ancora_sopra(m->finestra);
            return;
        }
        if (esito == 0) {
            /* La procedura ha gestito il messaggio: si ridisegna comunque,
             * perche' quasi sempre l'ha gestito cambiando qualcosa.
             *
             * ! E IL RIDISEGNO PASSA DALLA SUA PROCEDURA, NON DALLA BASE.
             * Fino al 18 agosto 2026 qui c'era ex_default_proc(), che
             * riempie la finestra di grigio e ridisegna i controlli: una
             * finestra che disegna i propri pixel — la scrivania, con il suo
             * colore e la sua immagine — se li vedeva cancellare al primo
             * messaggio gestito, e non aveva NESSUN modo di difendersi,
             * perche' il ridisegno non le veniva nemmeno chiesto. Il sintomo
             * era «un clic sullo sfondo lo fa diventare grigio».
             *
             * Chi non gestisce EXM_PAINT ricade sulla base da se', e per
             * quelle finestre non cambia niente. */
            if (m->msg != EXM_PAINT)
                o->proc(m->finestra, EXM_PAINT, 0, 0);

            /* ! E IL RIDISEGNO SI PRESENTA QUI (3 ottobre 2026). La base
             * presenta lo sfondo grigio a meta' del lavoro, e quel che la
             * procedura disegna DOPO restava nel buffer: la tabella di
             * archivi spariva dopo ogni dialogo, finche' un altro evento
             * non la portava a galla. ex_update rimette anche le tendine
             * sopra, come faceva tendine_ancora_sopra. */
            ex_update(m->finestra);
            return;
        }
    }
    ex_default_proc(m->finestra, m->msg, m->wp, m->lp);
}

long ex_default_proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    Oggetto *o = ogg(f);

    (void)wp; (void)lp;
    if (!o) return 0;

    switch (msg) {
    case EXM_CLOSE:
        /* ! CHIUDERE UNA FINESTRA FIGLIA NON CHIUDE IL PROGRAMMA, e la
         * distinzione va fatta QUI perche' e' qui che finisce chi non gestisce
         * la chiusura: senza, il pulsante di chiusura di una finestra MDI
         * spegnerebbe l'applicazione intera — un difetto che si scopre al primo
         * clic e costa il lavoro non salvato. */
        if (o->classe == CL_MDIFIGLIO) {
            ExWindow r = radice_h(f);

            ex_destroy(f);
            ex_default_proc(r, EXM_PAINT, 0, 0);
            return 0;
        }
        ex_quit(0);
        return 0;

    case EXM_PAINT:
        /* ! UNA FINESTRA FIGLIA NON SI RIDISEGNA DA SOLA: i suoi pixel stanno
         * nella zona del padre e sopra di lei possono essercene altre.
         * Ridisegnare solo lei la farebbe comparire davanti a chi la copre — e
         * `ex_fill_rect(f, 0, 0, ...)` per giunta dipingerebbe nell'angolo della
         * finestra vera, non nel suo. Si ridisegna tutto. */
        if (o->classe == CL_MDIFIGLIO) {
            ex_default_proc(radice_h(f), EXM_PAINT, 0, 0);
            return 0;
        }

        /* Lo sfondo dell'area del client, e poi i controlli sopra. */
        ex_fill_rect(f, 0, 0, o->w, o->h, TC.fondo);
        disegna_figli(f);
        ex_update(f);
        return 0;

    /* ! SI RIDIPINGE SOLO SU EXM_PAINT, E NON SU QUALUNQUE MESSAGGIO.
     *
     * Qui `default:` cadeva dentro il disegno, cioe' OGNI messaggio che
     * un'applicazione non gestisce riempiva la sua finestra di grigio. Si
     * vedeva sull'orologio: un clic sulla barra arriva come EXM_MOUSE_DOWN,
     * l'orologio non lo gestisce, e l'ora spariva — per tornare al cambio di
     * minuto, che e' l'unico momento in cui quel programma ridisegna.
     * Segnalato provandolo, non trovato leggendo.
     *
     * ! ED ERA ANCHE LAVORO CONTINUO PER NIENTE: ogni movimento del mouse
     * sopra una finestra che non ascolta il mouse ne ripitturava il fondo e
     * chiedeva al server di ricomporre lo schermo. Su una macchina che
     * ricompone tutto a ogni aggiornamento, e' il tipo di costo che non si
     * vede in un profilo perche' e' sparso dappertutto.
     *
     * Chi deve ridisegnarsi riceve EXM_PAINT dal server — e' il server a
     * saperlo, quando una finestra viene scoperta — quindi non si perde niente.
     */
    /* ! IL PUNTATORE CHE PASSA NON RIDISEGNA (7 ottobre 2026). Arrivano cento
     * volte al secondo a chi ha chiesto il passaggio, e una procedura che non
     * li guarda li lascia cadere qui: rendere 0 voleva dire rifare tutta la
     * finestra a ogni pixel di mouse. */
    case EXM_MOUSE_ENTER:
    case EXM_MOUSE_LEAVE:
        return EX_NO_REDRAW;

    default:
        return 0;
    }
}

void ex_quit(int codice) { g_uscita = 1; g_codice = codice; }

/* =============================================================================
 * LA SVEGLIA PERIODICA
 *
 * ! SENZA QUESTA UN'APPLICAZIONE NON PUO' FARE NIENTE DA SOLA. ex_get_message()
 * dorme finche' non arriva un evento: un orologio, un'animazione, una barra di
 * avanzamento non hanno nessuno che li svegli — si aggiornerebbero solo quando
 * l'utente muove il mouse, che e' esattamente il contrario di cio' che
 * servirebbe.
 *
 * ! E NON COSTA UN GIRO IN PIU'. Il poll() del ciclo dei messaggi ha gia' una
 * scadenza di 200 ms: il processo si sveglia cinque volte al secondo comunque,
 * per guardare le pipe dei terminali. Qui si guarda anche l'orologio mentre si
 * e' svegli, e non si aggiunge nessuna attesa.
 *
 * ! LA RISOLUZIONE E' QUELLA DEL poll, cioe' 200 ms, e va detto invece di
 * lasciarlo scoprire: chiedere 50 ms non da' 50 ms, da' 200. Per un orologio
 * al secondo e' irrilevante — il ritardo massimo e' un quinto di secondo — e
 * per un'animazione fluida servirebbe un'altra cosa, non questa.
 *
 * ! IL MESSAGGIO ARRIVA ALLA FINESTRA, NON AL PROGRAMMA, cosi' un programma
 * con due finestre puo' averne una che si aggiorna e una ferma senza
 * distinguere niente a mano.
 * ============================================================================= */
void ex_set_timer(ExWindow f, unsigned int ms)
{
    Oggetto *o = ogg(f);

    if (!o) return;

    o->sveglia_ms = ms;
    o->sveglia_quando = ms ? uptime_ms() + ms : 0;
}

/* =============================================================================
 * L'API DELLA LISTA
 *
 * ! LE VOCI SI AGGIUNGONO, NON SI PASSA UN VETTORE. Un vettore vorrebbe dire
 * che chi chiama lo tiene vivo finche' la lista esiste — e nessuno ricorda di
 * farlo. Qui il testo si COPIA dentro la lista al momento: il chiamante puo'
 * usare un buffer sullo stack e dimenticarsene.
 * ============================================================================= */
void ex_list_clear(ExWindow f)
{
    Lista *L = lista_da_h(f);
    if (!L) return;
    L->n = L->sel = L->primo = 0;
    L->ancora = 0;
}

/* (0.044, voce 143) one row's text changed in place, and the rows from
 * `n` on taken away: a list refreshed every second (Gestione risorse) keeps
 * its choice and where it is scrolled to, which clear and add would lose.
 * Defined after lista_larg, below. */
static int lista_larg(Lista *L, unsigned int lung);

int ex_list_set_text(ExWindow f, unsigned int riga, const char *testo)
{
    Lista *L = lista_da_h(f);
    char  *dst;

    if (!L || !testo || riga >= L->n) return 0;
    if (!lista_larg(L, (unsigned int)strlen(testo))) return 0;
    dst = &L->voci[riga * L->larg];
    strncpy(dst, testo, L->larg - 1);
    dst[L->larg - 1] = '\0';
    return 1;
}

void ex_list_truncate(ExWindow f, unsigned int n)
{
    Lista *L = lista_da_h(f);

    if (!L || n >= L->n) return;
    L->n = n;
    if (L->sel >= n)    L->sel = n ? n - 1 : 0;
    if (L->ancora >= n) L->ancora = L->sel;
    if (L->primo >= n)  L->primo = n ? n - 1 : 0;
}

/* Rende 1 se la voce c'e' entrata, 0 se la lista e' piena. */
/* Rows wide enough for `lung` bytes plus the zero: the width doubles and
 * every row is copied to its new place. 0 = no memory. */
static int lista_larg(Lista *L, unsigned int lung)
{
    unsigned int larg = L->larg, r;
    char        *nuovo;

    if (lung + 1 <= larg) return 1;
    while (lung + 1 > larg) larg *= 2u;
    nuovo = (char *)malloc((size_t)L->cap * larg);
    if (!nuovo) return 0;
    memset(nuovo, 0, (size_t)L->cap * larg);
    for (r = 0; r < L->n; r++)
        memcpy(nuovo + (size_t)r * larg, L->voci + (size_t)r * L->larg, L->larg);
    free(L->voci);
    L->voci = nuovo;
    L->larg = larg;
    return 1;
}

int ex_list_add(ExWindow f, const char *testo)
{
    Lista *L = lista_da_h(f);
    char *dst;

    if (!L || !testo) return 0;

    /* ! PIENA SI DICE, non si sovrascrive l'ultima. Un elenco che smette in
     * silenzio di crescere fa credere che la directory abbia meno file di
     * quanti ne ha. */
    if (L->n >= L->cap) {
        unsigned int nuovo = L->cap * 2;
        char        *v;
        ExIcon     *ic;

        v  = (char *)realloc(L->voci, (size_t)nuovo * L->larg);
        if (!v) return 0;
        L->voci = v;
        ic = (ExIcon *)realloc(L->ic, (size_t)nuovo * sizeof(ExIcon));
        if (!ic) return 0;
        L->ic  = ic;
        {
            unsigned char *sg = (unsigned char *)realloc(L->segni, nuovo);
            if (!sg) return 0;
            memset(sg + L->cap, 0, nuovo - L->cap);
            L->segni = sg;
        }
        L->cap = nuovo;
    }

    if (!lista_larg(L, (unsigned int)strlen(testo))) return 0;
    dst = &L->voci[L->n * L->larg];
    strncpy(dst, testo, L->larg - 1);
    dst[L->larg - 1] = '\0';

    /* ! LA RIGA NASCE SENZA ICONA, ANCHE SE QUELLA DI PRIMA NE AVEVA UNA. La
     * tabella si riusa (ex_list_clear non la ripulisce: sarebbero duemila
     * byte azzerati a ogni cambio di directory), quindi e' qui che si
     * azzera — altrimenti la voce nuova erediterebbe l'icona di quella che
     * occupava il posto prima. */
    L->ic[L->n] = 0;
    L->segni[L->n] = 0;

    L->n++;
    return 1;
}

/* Attacca un'icona a una riga. `ic` a 0 la toglie.
 *
 * ! SI DA' DOPO AVER AGGIUNTO LA RIGA, e non insieme, perche' e' il caso
 * raro: quasi tutte le liste di questo sistema sono testo e basta, e una
 * ex_list_add() con un argomento in piu' avrebbe voluto dire toccare
 * ogni chiamata gia' scritta per aggiungere uno zero. */
void ex_list_set_icon(ExWindow f, unsigned int riga, ExIcon ic)
{
    Lista *L = lista_da_h(f);

    if (!L || riga >= L->n) return;
    L->ic[riga] = ic;
}

/* Quanti pixel la lista tiene a sinistra per le icone: 0 se non ne ha
 * nessuna.
 *
 * ! ESISTE PERCHE' QUALCUNO INCOLONNA SOPRA DI LEI. Una lista con le colonne
 * fatte di spazi ha un'intestazione disegnata dall'applicazione, e quella deve
 * spostarsi insieme alle righe: senza questa domanda l'applicazione dovrebbe
 * sapere quanto e' larga una corsia di icone — cioe' portarsi dentro una
 * costante del toolkit, e sbagliarla il giorno che cambia. */
unsigned int ex_list_margin(ExWindow f)
{
    Lista *L = lista_da_h(f);
    unsigned int i;

    if (!L) return 0;
    for (i = 0; i < L->n; i++)
        if (L->ic[i]) return LISTA_ICONA_CAR * LISTA_CAR_W;
    return 0;
}

unsigned int ex_list_count(ExWindow f)
{
    Lista *L = lista_da_h(f);
    return L ? L->n : 0;
}

/* L'indice della voce scelta. Con la lista vuota rende 0, e ex_list_count()
 * dice che non c'e' niente: chi legge deve guardare prima quella. */
unsigned int ex_list_get_selected(ExWindow f)
{
    Lista *L = lista_da_h(f);
    return L ? L->sel : 0;
}

void ex_list_select(ExWindow f, unsigned int i)
{
    Lista *L = lista_da_h(f);
    if (!L || i >= L->n) return;
    L->sel = i;
    lista_segui(L);
}

/* Il testo di una voce. Rende "" e non 0 per un indice fuori posto: un
 * puntatore nullo dentro una printf e' un fault, una stringa vuota e' una riga
 * vuota — e la differenza si vede subito. */
const char *ex_list_text(ExWindow f, unsigned int i)
{
    Lista *L = lista_da_h(f);

    if (!L || i >= L->n) return "";
    return &L->voci[i * L->larg];
}

/* =============================================================================
 * IL CONTENITORE MDI — l'API
 *
 * ! DUE FUNZIONI SOLE, e non serve altro: chiedere chi e' davanti e portarci
 * qualcuno. Aprire, chiudere, spostare e ridisegnare sono gia' `ex_create`,
 * `ex_destroy`, `ex_move` e il ridisegno di sempre — una finestra figlia e'
 * un oggetto come gli altri, ed e' il motivo per cui l'MDI e' costato poche
 * righe invece di un sottosistema.
 * ============================================================================= */
ExWindow ex_mdi_get_active(ExWindow contenitore)
{
    Oggetto *o = ogg(contenitore);

    if (!o || o->classe != CL_MDI) return 0;
    return mdi_attivo(contenitore);
}

void ex_mdi_activate(ExWindow figlio)
{
    Oggetto *o = ogg(figlio);

    if (!o || o->classe != CL_MDIFIGLIO) return;
    o->z = ++g_mdi_z;

    /* ! E IL FUOCO LA SEGUE, come quando la si porta davanti col mouse: una
     * finestra attiva che non riceve i tasti e' attiva solo di nome. */
    mdi_fuoco_dentro(radice_h(figlio), figlio);
}

/* =============================================================================
 * LA SPUNTA, IL RADIO — l'API
 *
 * ! DUE FUNZIONI SOLE PER DUE CONTROLLI, e non quattro: da fuori sono la stessa
 * domanda — «e' acceso?» — e la differenza fra i due sta in cosa succede agli
 * ALTRI quando si accende questo. Chi scrive l'applicazione non ha motivo di
 * imparare due nomi per leggere un bit.
 * ============================================================================= */
int ex_is_checked(ExWindow c)
{
    Oggetto *o = ogg(c);

    if (!o || (o->classe != CL_SPUNTA && o->classe != CL_RADIO)) return 0;
    return o->valore ? 1 : 0;
}

void ex_set_checked(ExWindow c, int acceso)
{
    Oggetto *o = ogg(c);

    if (!o) return;
    if (o->classe == CL_SPUNTA) { o->valore = acceso ? 1u : 0u; return; }
    if (o->classe != CL_RADIO) return;

    /* ! ACCENDERE UN RADIO DA PROGRAMMA SPEGNE I FRATELLI COME LO SPEGNEREBBE
     * UN CLIC: se non lo facesse, un'applicazione che imposta i valori
     * iniziali potrebbe lasciarne accesi due — uno stato che dal disegno si
     * legge come «il toolkit e' rotto». */
    if (acceso) { spunta_scatta(o); return; }
    o->valore = 0;
}

void ex_enable(ExWindow c, int si)
{
    Oggetto *o = ogg(c);
    Oggetto *r;

    if (!o || !o->padre) return;
    if (si) { o->stile &= ~(unsigned int)EX_DISABLED; return; }
    o->stile |= EX_DISABLED;
    o->premuto = 0;
    r = radice(c);
    if (r && r->fuoco == c) fuoco_avanti(c);
}

/* =============================================================================
 * LA BARRA DI SCORRIMENTO — l'API. Il modello sta accanto a scorri_geo().
 * ============================================================================= */
void ex_scroll_set_range(ExWindow c, unsigned int massimo, unsigned int pagina)
{
    Oggetto *o = ogg(c);

    if (!o || o->classe != CL_SCORRI) return;
    o->massimo = massimo;
    o->pagina  = pagina ? pagina : 1;

    /* ! IL VALORE SI RIPORTA DENTRO, e non e' pedanteria: una finestra che si
     * rimpicciolisce mentre e' scorsa in fondo lascerebbe la barra oltre il
     * suo massimo, cioe' un cursore disegnato fuori dalla gola. */
    if (o->valore > o->massimo) o->valore = o->massimo;
}

unsigned int ex_scroll_get_pos(ExWindow c)
{
    Oggetto *o = ogg(c);

    if (!o || o->classe != CL_SCORRI) return 0;
    return o->valore;
}

void ex_scroll_set_pos(ExWindow c, unsigned int dove)
{
    Oggetto *o = ogg(c);

    if (!o || o->classe != CL_SCORRI) return;
    o->valore = (dove > o->massimo) ? o->massimo : dove;
}

/* =============================================================================
 * LE VOCI DI UN COMBO O DI UNA BARRA DI TAB — l'API
 *
 * ! SONO LE STESSE FUNZIONI PER TUTT'E DUE, e il nome lo dice: si chiamano
 * ex_voce_* e non ex_combo_*. Chi aggiunge una voce a un elenco a discesa e chi
 * aggiunge una linguetta a una barra stanno facendo la stessa cosa, e due serie
 * di nomi identici sarebbero due serie da tenere d'accordo per sempre.
 * ============================================================================= */
void ex_items_clear(ExWindow c)
{
    Voci *V = voci_da_h(c);

    if (!V) return;
    while (V->n) free(V->testo[--V->n]);
    V->sel  = 0;
    V->cima = 0;
}

int ex_item_add(ExWindow c, const char *testo)
{
    Voci *V = voci_da_h(c);

    if (!V || !testo) return 0;
    if (V->n >= V->testo_posti) {           /* full: double, or say so */
        unsigned int posti = V->testo_posti ? V->testo_posti * 2u : VOCI_N_INIZIO;
        char       **nuovo = (char **)realloc(V->testo, (size_t)posti * sizeof(char *));

        if (!nuovo) return 0;
        V->testo = nuovo;
        V->testo_posti = posti;
    }

    V->testo[V->n] = strdup(testo);         /* whole: no 31-character tail cut */
    if (!V->testo[V->n]) return 0;
    V->n++;
    return 1;
}

unsigned int ex_items_count(ExWindow c)
{
    Voci *V = voci_da_h(c);

    return V ? V->n : 0;
}

unsigned int ex_item_get_selected(ExWindow c)
{
    Voci *V = voci_da_h(c);

    return V ? V->sel : 0;
}

void ex_item_select(ExWindow c, unsigned int i)
{
    Voci *V = voci_da_h(c);

    if (!V || i >= V->n) return;
    V->sel = i;
}

const char *ex_item_text(ExWindow c, unsigned int i)
{
    Voci *V = voci_da_h(c);

    if (!V || i >= V->n) return "";
    return V->testo[i];
}

void ex_items_as_tabs(ExWindow c, int si)
{
    Voci *V = voci_da_h(c);

    if (!V) return;
    V->schede = si ? 1 : 0;
    V->primo  = 0;
}

int ex_item_remove(ExWindow c, unsigned int i)
{
    Voci        *V = voci_da_h(c);
    unsigned int j;

    if (!V || i >= V->n) return 0;
    free(V->testo[i]);
    for (j = i; j + 1 < V->n; j++) V->testo[j] = V->testo[j + 1];
    V->n--;
    /* ! LA SCELTA RESTA DOV'ERA SE SI TOGLIE UNA SCHEDA DOPO, scala di uno
     * se era dopo quella tolta, e se era proprio lei passa alla vicina di
     * destra (o all'ultima): e' quel che fanno tutti i programmi a schede. */
    if (V->sel > i || (V->sel == i && V->sel >= V->n && V->sel > 0)) V->sel--;
    if (V->primo > 0 && V->primo >= V->n) V->primo = V->n - 1;
    return 1;
}

void ex_item_rename(ExWindow c, unsigned int i, const char *testo)
{
    Voci *V = voci_da_h(c);

    char *nuovo;

    if (!V || i >= V->n || !testo) return;
    nuovo = strdup(testo);
    if (!nuovo) return;
    free(V->testo[i]);
    V->testo[i] = nuovo;
}

/* La versione della libreria: vedi ex_version() in exwin.h. +0.001 a ogni
 * modifica di lib/exwin. 0.001 = le tendine laterali e questa funzione;
 * 0.002 = ex_enable() ed EX_DISABLED; 0.003 = 192 oggetti, e il ridisegno
 * dell'applicazione quando si apre una tendina. */
#define EXWIN_VERSIONE "0.049"   /* 0.049: la scheda sopra il cursore va a capo a ogni "\n" e sugli spazi quando e' piu' larga dell'area (la sintassi, sotto un esempio: HTML e CSS in excodice.so 0.002); 0.048: l'aiuto degli editor di codice (excodice.so, voce 185) - ex_textarea_set_key_hook, il gancio che vede ogni tasto prima e dopo l'area; ex_textarea_set_popup, il riquadro dei nomi sotto il cursore; ex_textarea_set_tip, la riga dei parametri sopra; ex_textarea_move_cursor; i ruoli EX_CODE_VARIABLE, OPERATOR, TAG, ATTRIBUTE, CONSTANT; una "textarea" che riceve un coloritore si prende la catena degli stati; 0.047: EXM_SCREEN, lo schermo ha cambiato modo con la scrivania accesa (wserver 0.032, voce 184); ex_create non butta piu' i messaggi che arrivano mentre aspetta la finestra (eventi, zone nuove, posizioni); 0.046: ex_textarea_set_line_numbers, i numeri di riga a sinistra delle aree (exide, voce 176); le voci di combo e linguette senza tetto di lunghezza (erano tagliate a 31 caratteri), il testo del combo chiuso e della tendina finisce con "..." dentro il controllo, la tendina mostra al piu' 16 righe e scorre - barra, rotella, PagSu/PagGiu', iniziali scritte - Invio ed Esc la chiudono (voce 175); il Terminale parla xterm - posizioni, colori a 256, cancellazioni, regione di scorrimento, secondo schermo, mouse ?1000/?1002/?1003/?1006, risposte a 6n e c, TERM=xterm-256color al figlio (voce 173: LOCATE, COLOR, CLS di FreeBASIC e ncurses); 0.045: ex_window_attention, la voce della barra delle applicazioni lampeggia finche' la finestra non prende la tastiera (exirc, voce 166; wserver 0.031); 0.044: ex_list_set_text ed ex_list_truncate, una lista aggiornata ogni secondo resta dov'era (Gestione risorse, voce 143); 0.043: il cursore delle caselle di testo largo 2 pixel, staccato dal bordo del fuoco (si vede anche nella casella vuota: l'accesso), lampeggia ogni 500 ms solo nella finestra che ha la tastiera (WIN_MSG_FUOCO, wserver 0.028); 0.042: ex_draw_children, i controlli nel buffer senza ex_update (accesso: niente lampo bianco); 0.041: EX_POINTER_NONE (lo salvaschermo senza puntatore); una sola riga accesa in un menu - quella del puntatore, o quella scelta coi tasti; 0.040: <root=1> nelle voci del menu Avvio (ExAppNode.root, in fondo alla struttura; voce 152); EXWIN_SERVER, il server della scrivania anche per un programma avviato da root; 0.039: le etichette restano nel loro rettangolo - una riga: taglio con "...", piu' righe: a capo sulle parole, EX_NOWRAP (voce 119); ex_pointer_size, il puntatore a 32 o 48 pixel (D14); la vista a icone delle liste, ex_list_set_view a 48 o 16 pixel, ex_list_item_at (voce 145); EXM_DROP_HOVER, le righe trascinate ferme un secondo su una riga di arrivo (D12); 0.038: le righe trascinate accendono la riga di arrivo di una lista che le accetta (ex_list_set_drop_target, voce 127); la selezione col rettangolo nelle liste a scelta multipla (voce 129), dal vuoto sotto le righe e da una colonna scelta con ex_list_set_rubber_column; 0.037: ex_terminal_create, un terminale che avvia un programma con i suoi argomenti (il file manager: Esegui nella shell, voce 146); 0.036: ridimensionare dai bordi (voce 142) - le finestre MDI figlie con EX_RESIZABLE si prendono da ogni lato e angolo con la freccia di cristallo, EXM_SIZE al rilascio; il bordo delle colonne della griglia mostra la freccia sinistra-destra; 0.035: l'albero, classe "tree" (ex_tree_*, albero.c, voce 140): voci con figli senza tetto, cartelle che si aprono, icone, tasti, rotella, spostamento trascinando se il programma lo permette; 0.034: la griglia, classe "grid" (ex_grid_*, griglia.c, voce 141): colonne coi tipi, intestazioni e numeri di riga come un foglio di calcolo, modifica nella cella, controllo del programma prima del cambio, Ctrl+C/X/V a righe e colonne, larghezza delle colonne trascinando; 0.033: ex_spawn_big, l'avviso "si sta caricando" e il registro anche per un programma piccolo con librerie grandi (Exilla, Exbird); 0.032: i puntatori di cristallo - le aree di testo dicono al server dove mostrare la I (WIN_MSG_PUNTATORE_ZONE), ex_window_pointer, ex_pointer_busy (voce 139); 0.031: il Terminale sceglie il testo col mouse e lo copia (Ctrl+Shift+C, Ctrl+Ins), doppio clic una parola; 0.030: gli appunti nel server a finestre, senza tetto, gli stessi di Exilla e Thunderbird (ex_clipboard_take); 0.029: il controllo "menuitem" (icona in un pulsante quadrato, nome accanto, triangolino con EX_SUBMENU; voce 122); 0.028: ex_window_frame, schermo intero e senza telaio (voce 121); 0.027: il foglio accanto al puntatore quando si trascinano righe di una lista, tre fogli per piu' righe (voce 114); 0.026: i temi (extema.c, debug/implementazione_TEMA001), il classico rifinito, ex_tema_colore e ex_tema_nome; 0.025: ex_update_rect (debug/bug_EXIDE001), gli appunti di misura sbagliata rifiutati (debug/bug_SHM001); 0.024: ex_open_file apre le cartelle col programma del tipo "/" (il file manager); 0.023: i programmi per tipo scelti in Impostazioni (ex_types, ex_type_set, ex_type_program, /boot/tipi.cfg); 0.022: tabulazioni nelle aree (ex_textarea_set_tab, ex_textarea_get_column), voci di menu spente (ex_menu_enable) */

const char *ex_version(void) { return EXWIN_VERSIONE; }

/* A "terminal" control that runs argv[0] with its arguments (0.037). The
 * title stays argv[0], as for ex_create("terminal", ...). spawn_ex copies
 * the strings, so argv only has to live for the call. */
ExWindow ex_terminal_create(char *const argv[], unsigned int stile,
                            int x, int y, int w, int h,
                            ExWindow padre, unsigned int id)
{
    ExWindow r;

    if (!argv || !argv[0] || !argv[0][0]) return 0;
    g_term_argv = argv;
    r = ex_create("terminal", argv[0], stile, x, y, w, h, padre, id, 0);
    g_term_argv = 0;
    return r;
}

/* =============================================================================
 * IL MENU — l'API. Il perche' sta accanto a #define MENU_INIZIO.
 * ============================================================================= */
ExWindow ex_menu_bar(ExWindow finestra)
{
    Oggetto *r = radice(finestra);
    Menu    *M;

    if (!r || r->classe != CL_FINESTRA) return 0;

    /* ! UNA SOLA BARRA PER FINESTRA, e chiederla due volte rende quella che
     * c'e' gia' invece di crearne un'altra: e' quello che serve a chi la
     * chiede in due punti del proprio codice per aggiungere voci, e due barre
     * sovrapposte sarebbero un difetto muto. */
    M = menu_della_finestra(finestra);
    if (M) return M->ogg;

    return ex_create("menu", "", EX_CHILD, 0, 0, r->w, MENU_BARRA_H,
                   (ExWindow)(r->maniglia), 0, 0);
}

int ex_menu_add_item(ExWindow menu, const char *titolo, const char *voce,
                 unsigned int id)
{
    Menu       *M = menu_di(ogg(menu));
    MenuTitolo *T = 0;
    unsigned int i;

    if (!M || !titolo || !titolo[0]) return 0;

    /* «Opzioni/Modalita»: la voce Modalita in Opzioni, e la sua tendina
     * laterale e' dove va la voce di questa chiamata. */
    {
        const char *barra = strchr(titolo, '/');

        if (barra && barra > titolo && barra[1]) {
            char         su[MENU_TESTO_MAX];
            unsigned int l = (unsigned int)(barra - titolo), k;
            MenuTitolo  *P;
            int          s = -1;

            if (l >= sizeof(su)) l = sizeof(su) - 1;
            memcpy(su, titolo, l);
            su[l] = '\0';
            if (!ex_menu_add_item(menu, su, 0, 0)) return 0;     /* il titolo */
            for (i = 0; i < M->n; i++)
                if (strcmp(M->titolo[i].nome, su) == 0) break;
            P = &M->titolo[i];
            for (k = 0; k < P->n; k++)
                if (P->voce[k].sub >= 0 &&
                    strcmp(P->voce[k].testo, barra + 1) == 0) { s = P->voce[k].sub; break; }
            if (s < 0) {
                MenuTitolo *S;

                if (!menu_voce_posto(P)) return 0;
                s = (int)M->nsub;
                S = menu_titolo_nuovo(&M->sub, &M->nsub, &M->sub_posti, MENU_SUB_INIZIO);
                if (!S) return 0;
                strncpy(S->nome, barra + 1, MENU_TESTO_MAX - 1);
                strncpy(P->voce[P->n].testo, barra + 1, MENU_TESTO_MAX - 1);
                P->voce[P->n].testo[MENU_TESTO_MAX - 1] = '\0';
                P->voce[P->n].id  = MENU_ID_SUB;
                P->voce[P->n].sub = s;
                P->voce[P->n].spunta = 0;
                P->n++;
            }
            T = &M->sub[s];
            if (!voce || !voce[0]) return 1;
            if (!menu_voce_posto(T)) return 0;
            if (voce[0] == '-' && voce[1] == '\0') {
                T->voce[T->n].testo[0] = '\0';
                T->voce[T->n].id = 0;
                T->voce[T->n].sub = -1;
                T->voce[T->n].spunta = 0;
                T->n++;
                return 1;
            }
            if (id == 0) return 0;
            strncpy(T->voce[T->n].testo, voce, MENU_TESTO_MAX - 1);
            T->voce[T->n].testo[MENU_TESTO_MAX - 1] = '\0';
            T->voce[T->n].id  = id;
            T->voce[T->n].sub = -1;
            T->voce[T->n].spunta = 0;
            T->n++;
            return 1;
        }
    }

    for (i = 0; i < M->n; i++)
        if (strcmp(M->titolo[i].nome, titolo) == 0) { T = &M->titolo[i]; break; }

    if (!T) {
        T = menu_titolo_nuovo(&M->titolo, &M->n, &M->titoli_posti, MENU_TITOLI_INIZIO);
        if (!T) return 0;
        strncpy(T->nome, titolo, MENU_TESTO_MAX - 1);
        T->nome[MENU_TESTO_MAX - 1] = '\0';
        menu_geometria(M);
    }

    /* Senza voce si e' solo creato il titolo: e' come si mette in barra un
     * menu che si riempira' dopo. */
    if (!voce || !voce[0]) return 1;

    if (!menu_voce_posto(T)) return 0;

    /* ! UN SEPARATORE E' UNA VOCE CON id ZERO, e si scrive "-". Zero non e' un
     * id valido comunque — EXM_COMMAND con wp a zero non direbbe niente a
     * nessuno — quindi non c'e' un secondo modo di dirlo da tenere in piedi. */
    if (voce[0] == '-' && voce[1] == '\0') {
        T->voce[T->n].testo[0] = '\0';
        T->voce[T->n].id = 0;
        T->voce[T->n].sub = -1;
        T->voce[T->n].spunta = 0;
        T->n++;
        return 1;
    }

    if (id == 0) return 0;              /* una voce senza id non si sceglie */

    strncpy(T->voce[T->n].testo, voce, MENU_TESTO_MAX - 1);
    T->voce[T->n].testo[MENU_TESTO_MAX - 1] = '\0';
    T->voce[T->n].id = id;
    T->voce[T->n].sub = -1;
    T->voce[T->n].spunta = 0;
    T->n++;
    return 1;
}


/* =============================================================================
 * L'API DELL'AREA DI TESTO
 *
 * ! IL TESTO SI CARICA E SI RILEGGE UNA RIGA PER VOLTA, e non c'e' una
 * funzione che prenda tutto il buffer: darebbe a chi chiama un puntatore
 * dentro la libreria, cioe' un modo di scriverci sopra senza che il controllo
 * se ne accorga — e allora il cursore e il numero di righe direbbero una cosa
 * e il testo un'altra.
 * ============================================================================= */
void ex_textarea_clear(ExWindow f)
{
    Area *A = area_da_h(f);
    if (!A) return;
    memset(A->testo, 0, A->righe_max * A->col_max);
    A->stati_validi = 0;
    A->n = 1;
    A->cx = A->cy = A->top = A->left = 0;
    A->modificato = 0;
}

/* Aggiunge una riga in fondo. Rende 1, o 0 se l'area e' piena — e chi carica
 * un file DEVE guardarlo: caricare mezzo file e salvarlo cancellerebbe il
 * resto senza averlo mai mostrato. */
int ex_textarea_add_line(ExWindow f, const char *riga)
{
    Area *A = area_da_h(f);

    if (!A || !riga) return 0;

    /* La prima riga di un'area vuota c'e' gia' ed e' vuota: si riempie quella
     * invece di aggiungerne una seconda. */
    if (!area_col_posto(A, (unsigned int)strlen(riga))) return 0;

    if (A->n == 1 && area_riga(A, 0)[0] == '\0') {
        strncpy(area_riga(A, 0), riga, A->col_max - 1);
        area_riga(A, 0)[A->col_max - 1] = '\0';
        return 1;
    }

    if (!area_righe_posto(A)) return 0;

    strncpy(area_riga(A, A->n), riga, A->col_max - 1);
    area_riga(A, A->n)[A->col_max - 1] = '\0';
    if (A->stati_validi > A->n) A->stati_validi = A->n;
    A->n++;
    return 1;
}

unsigned int ex_textarea_line_count(ExWindow f)
{
    Area *A = area_da_h(f);
    return A ? A->n : 0;
}

const char *ex_textarea_line(ExWindow f, unsigned int i)
{
    Area *A = area_da_h(f);

    if (!A || i >= A->n) return "";
    return area_riga(A, i);
}

/* 1 se il testo e' cambiato dall'ultimo ex_textarea_set_unmodified(). Serve a chiedere
 * «vuoi salvare?» solo quando ha senso chiederlo. */
int ex_textarea_is_modified(ExWindow f)
{
    Area *A = area_da_h(f);
    return A ? A->modificato : 0;
}

void ex_textarea_set_unmodified(ExWindow f)
{
    Area *A = area_da_h(f);
    if (A) A->modificato = 0;
}

/* Dove sta il cursore, contando da 1: e' quello che si scrive in una riga di
 * stato, e farlo contare da 0 e' l'errore che fa ogni editor scritto in
 * fretta. */
/* =============================================================================
 * SELEZIONE E APPUNTI — quello che il menu «Modifica» chiama
 *
 * ! GLI APPUNTI SONO DI TUTTA LA SCRIVANIA, non dell'applicazione: li tiene
 * il server a finestre (vedi ex_clipboard_set), gli stessi di Exilla e di
 * Thunderbird, lunghi quanto serve, e restano dopo la chiusura di chi ha
 * copiato.
 * ============================================================================= */
void ex_textarea_select_all(ExWindow f)
{
    Area *A = area_da_h(f);

    if (!A) return;
    A->sel = 1;
    A->ay = 0; A->ax = 0;
    A->cy = A->n ? A->n - 1 : 0;
    A->cx = area_lung(A, A->cy);
    area_segui(A);
}

int ex_textarea_copy(ExWindow f)
{
    Area *A = area_da_h(f);
    return A ? (int)area_sel_copia(A) : 0;
}

int ex_textarea_cut(ExWindow f)
{
    Area        *A = area_da_h(f);
    unsigned int n;

    if (!A) return 0;
    n = area_sel_copia(A);
    if (n) area_sel_via(A);
    area_segui(A);
    return (int)n;
}

int ex_textarea_delete(ExWindow f)
{
    Area        *A = area_da_h(f);
    unsigned int y1, x1, y2, x2;

    if (!A || !area_sel_ordina(A, &y1, &x1, &y2, &x2)) return 0;
    area_sel_via(A);
    area_segui(A);
    return 1;
}

int ex_textarea_paste(ExWindow f)
{
    Area *A = area_da_h(f);

    return A ? (int)area_incolla(A) : 0;
}

/* =============================================================================
 * ! IL CURSORE SI LEGGE E SI PORTA, e fino a oggi si poteva solo leggere.
 *
 * Una colonna che elenca le funzioni di un sorgente serve a UNA cosa: cliccarci
 * sopra e finire su quella riga. Senza questa funzione l'elenco si poteva
 * disegnare e non poteva fare niente — e la mancanza non si vedeva finche'
 * l'unico uso dell'area era un editor senza indice.
 *
 * ! E PORTARE IL CURSORE TOGLIE LA SELEZIONE, apposta: si arriva da un'altra
 * parte del documento, e trascinarsi dietro cio' che era scelto prima vorrebbe
 * dire che il tasto dopo — una lettera qualunque — cancella un pezzo di testo
 * lontano da dove si sta guardando.
 * ============================================================================= */
/* Tab stops every `n` columns (0/1 = a tab is one column, the default). */
void ex_textarea_set_tab(ExWindow f, unsigned int n)
{
    Area *A = area_da_h(f);

    if (!A) return;
    A->tab = n > 64 ? 64 : n;
    area_segui(A);
}

/* The screen column of the caret and the first one shown, from 0: what a
 * ruler over the area needs. */
unsigned int ex_textarea_get_column(ExWindow f, unsigned int *prima)
{
    Area *A = area_da_h(f);

    if (prima) *prima = A ? A->left : 0;
    return A ? area_colonna(A, A->cy, A->cx) : 0;
}

unsigned int ex_textarea_get_view(ExWindow f, unsigned int *visibili)
{
    Area *A = area_da_h(f);

    if (visibili) *visibili = A ? A->righe : 0;
    return A ? A->top : 0;
}

void ex_textarea_scroll_to(ExWindow f, unsigned int riga)
{
    Area *A = area_da_h(f);
    unsigned int massimo;

    if (!A) return;
    massimo = (A->n > A->righe) ? A->n - A->righe : 0;
    A->top = (riga > massimo) ? massimo : riga;
}

/* (voce 176) Line numbers on the left of a text or code area: 1 on, 0 off.
 * The strip grows with the digits of the last line; a click on it puts the
 * caret at the start of that line. */
void ex_textarea_set_line_numbers(ExWindow f, int si)
{
    Oggetto *o = ogg(f);
    Area    *A = area_di(o);

    if (!A) return;
    A->numeri = si ? 1u : 0u;
    area_colonne(A, o->w);
    area_segui(A);
}

void ex_textarea_select(ExWindow f, unsigned int riga, unsigned int da,
                       unsigned int a)
{
    Area *A = area_da_h(f);
    unsigned int l;

    if (!A || A->n == 0 || riga >= A->n) return;
    ex_textarea_set_cursor(f, riga, da);           /* the view, centred; selection off */
    l = area_lung(A, riga);
    if (a > l) a = l;
    if (da > a) da = a;
    A->sel = 1;
    A->ay  = riga;
    A->ax  = da;
    A->cy  = riga;
    A->cx  = a;
}

void ex_textarea_set_cursor(ExWindow f, unsigned int riga, unsigned int col)
{
    Area *A = area_da_h(f);
    unsigned int l;

    if (!A) return;
    if (A->n == 0) return;
    if (riga >= A->n) riga = A->n - 1;

    A->cy = riga;
    l = area_lung(A, riga);
    A->cx = (col > l) ? l : col;
    A->sel = 0;

    /* ! LA RIGA CERCATA VA A META' ALTEZZA, e non basta trascinarsi dietro la
     * vista: `area_segui` la porterebbe al primo bordo utile — in cima
     * saltando all'indietro, in fondo saltando in avanti — e una riga incollata
     * al bordo non mostra quello che le sta intorno, che e' meta' del motivo
     * per cui ci si e' saltati.
     *
     * ! IN FONDO AL DOCUMENTO SI SMETTE DI CENTRARE, o si vedrebbe mezzo
     * schermo di niente sotto l'ultima riga. */
    if (A->cy >= A->righe / 2) {
        A->top = A->cy - A->righe / 2;
        if (A->top + A->righe > A->n)
            A->top = (A->n > A->righe) ? A->n - A->righe : 0;
    } else {
        A->top = 0;
    }

    /* E la colonna, che il centraggio non tocca. */
    area_segui(A);
}

/* =============================================================================
 * ! UNA RIGA INTERA SI SOSTITUISCE IN UN COLPO, e non lettera per lettera.
 * Le uniche modifiche che l'API pubblica sapeva fare erano quelle di chi
 * scrive al tastierino — un carattere, un Invio, un Backspace — perche' fino
 * a oggi nessuno aveva bisogno d'altro. Un «cerca e sostituisci» ha bisogno
 * di cambiare un pezzo di riga senza passare da un tasto per volta, ed e'
 * quel che questa funzione fa: la stessa mancanza di ex_textarea_set_cursor, la stessa
 * ragione — un pezzo del toolkit che si scopre serve solo quando nasce chi
 * ne ha bisogno.
 *
 * ! LA RIGA SI TRONCA ALLA CAPIENZA DELL'AREA, come qualunque altra
 * scrittura — vedi area_inserisci() — e non e' un limite nuovo: e' lo stesso
 * di sempre, reso esplicito qui perche' chi sostituisce un pezzo di riga con
 * un testo piu' lungo dell'originale deve saperlo.
 *
 * ! E INVALIDA LA CATENA DEI COLORI DA QUESTA RIGA IN GIU', esattamente come
 * ogni altra modifica (area_tocca): un cambiamento fatto scavalcando la
 * tastiera non deve scavalcare anche quella regola, o un commento a blocco
 * che attraversa la riga sostituita colorerebbe ancora cio' che c'era prima.
 * ============================================================================= */
void ex_textarea_set_line(ExWindow f, unsigned int riga, const char *testo)
{
    Area *A = area_da_h(f);
    char *r;

    if (!A || riga >= A->n || !testo) return;
    if (!area_col_posto(A, (unsigned int)strlen(testo))) return;

    r = area_riga(A, riga);
    strncpy(r, testo, A->col_max - 1);
    r[A->col_max - 1] = '\0';

    area_tocca(A, riga);
}

void ex_textarea_set_highlighter(ExWindow f, ExHighlighter fn, void *dato)
{
    Area *A = area_da_h(f);

    if (!A) return;
    A->colora      = fn;
    A->colora_dato = dato;
    A->stati_validi = 0;        /* la catena di prima non vale piu' */
    /* (0.048) a "textarea" that becomes a code editor (exeditor opening a .c)
     * gets its chain now: without it a block comment would start again at
     * every visible line */
    if (fn && !A->stato) A->stato = (unsigned char *)malloc(A->righe_max);
}

/* =============================================================================
 * THE HELPER'S BOX AND TIP (0.048, voce 185)
 *
 * ! NOT A WINDOW: a popup window takes the keyboard, and the user is typing.
 * The area draws them over its own text, under the caret, only while it has
 * the focus; the keys stay the area's and its hook decides (excodice.so).
 *
 * ! THE ROWS ARE COPIED: they come from an index the program makes again a
 * second after the last key, while the box may still be open.
 * One box and one tip in the process - only the area with the focus shows
 * them - so a slot reused by another area (memset) leaks nothing.
 * ============================================================================= */
static struct {
    Area          *A;
    char          *testo;               /* the rows, each with its 0 */
    unsigned int   testo_posti;
    unsigned int  *da;                  /* where each row starts */
    unsigned char *ruoli;
    unsigned int   posti, n, scelta, col, primo;
    int            x, y, w, h;          /* where it was drawn; w 0 = nowhere */
} g_pop;

static struct {
    Area        *A;
    char        *testo;
    unsigned int posti, da, a, col;
} g_tip;

#define POP_RIGHE 10                    /* rows shown; the rest scroll */

void ex_textarea_set_key_hook(ExWindow f, ExAreaHook fn, void *dato)
{
    Area *A = area_da_h(f);

    if (!A) return;
    A->gancio = fn;
    A->gancio_dato = dato;
}

void ex_textarea_set_popup(ExWindow f, const char *const *voci, const unsigned char *ruoli,
                           unsigned int n, unsigned int scelta, unsigned int col)
{
    Area *A = area_da_h(f);
    unsigned int i, tot = 0, o = 0;

    if (!A) return;
    if (!voci || n == 0) {
        A->pop_su = 0;
        if (g_pop.A == A) { g_pop.A = 0; g_pop.n = 0; g_pop.w = 0; }
        return;
    }
    for (i = 0; i < n; i++) tot += (unsigned int)strlen(voci[i] ? voci[i] : "") + 1;
    if (!buf_cresci(&g_pop.testo, &g_pop.testo_posti, tot)) return;
    if (n > g_pop.posti) {
        unsigned int  *d = (unsigned int *)realloc(g_pop.da, n * sizeof(unsigned int));
        unsigned char *r;

        if (!d) return;
        g_pop.da = d;
        r = (unsigned char *)realloc(g_pop.ruoli, n);
        if (!r) return;
        g_pop.ruoli = r;
        g_pop.posti = n;
    }
    for (i = 0; i < n; i++) {
        unsigned int l = (unsigned int)strlen(voci[i] ? voci[i] : "");

        g_pop.da[i] = o;
        memcpy(g_pop.testo + o, voci[i] ? voci[i] : "", l + 1);
        o += l + 1;
        g_pop.ruoli[i] = ruoli ? ruoli[i] : EX_CODE_NORMAL;
    }
    if (g_pop.A && g_pop.A != A) g_pop.A->pop_su = 0;
    if (g_pop.A != A || col != g_pop.col) g_pop.primo = 0;
    g_pop.A = A;
    g_pop.n = n;
    g_pop.scelta = scelta < n ? scelta : 0;
    g_pop.col = col;
    /* the chosen row stays in view */
    if (g_pop.scelta < g_pop.primo) g_pop.primo = g_pop.scelta;
    if (g_pop.scelta >= g_pop.primo + POP_RIGHE) g_pop.primo = g_pop.scelta + 1 - POP_RIGHE;
    if (g_pop.primo + POP_RIGHE > n) g_pop.primo = n > POP_RIGHE ? n - POP_RIGHE : 0;
    A->pop_su = 1;
}

void ex_textarea_set_tip(ExWindow f, const char *testo, unsigned int da, unsigned int a,
                         unsigned int col)
{
    Area *A = area_da_h(f);

    if (!A) return;
    if (!testo) {
        A->tip_su = 0;
        if (g_tip.A == A) g_tip.A = 0;
        return;
    }
    if (!buf_cresci(&g_tip.testo, &g_tip.posti, (unsigned int)strlen(testo) + 1)) return;
    strcpy(g_tip.testo, testo);
    if (g_tip.A && g_tip.A != A) g_tip.A->tip_su = 0;
    g_tip.A = A;
    g_tip.da = da;
    g_tip.a = a > da ? a : da;
    g_tip.col = col;
    A->tip_su = 1;
}

/* The caret moves and the view follows it, as a typed key would: not centred
 * as ex_textarea_set_cursor, which is for jumping somewhere. */
void ex_textarea_move_cursor(ExWindow f, unsigned int riga, unsigned int col)
{
    Area *A = area_da_h(f);
    unsigned int l;

    if (!A || A->n == 0) return;
    if (riga >= A->n) riga = A->n - 1;
    l = area_lung(A, riga);
    A->cy = riga;
    A->cx = col > l ? l : col;
    A->sel = 0;
    area_segui(A);
}

static unsigned int u8_colonne(const char *t, unsigned int fino)
{
    unsigned int i, c = 0;

    for (i = 0; t[i] && i < fino; i++)
        if (((unsigned char)t[i] & 0xC0) != 0x80) c++;
    return c;
}

/* The bytes of the first `col` columns of t. */
static unsigned int u8_byte_di(const char *t, unsigned int col)
{
    unsigned int i = 0, c = 0;

    while (t[i]) {
        if (((unsigned char)t[i] & 0xC0) != 0x80) {
            if (c == col) break;
            c++;
        }
        i++;
    }
    return i;
}

/* Draws the tip and the box of area o (x, y its corner, gx the numbers'
 * strip): after the text and the caret, before the scroll bars. */
static void area_aiuto_disegna(const Oggetto *o, Area *A, int x, int y, int gx)
{
    static char *pezzo = 0;
    static unsigned int pezzo_posti = 0;
    const char  *rc;
    int          cy, sx0 = x + 2 + gx, sx1 = x + o->w - AREA_BARRA - 2;
    int          sy0 = y + 2, sy1 = y + o->h - AREA_BARRA - 2;
    int          tip_y = 0, tip_h = 0, sotto = 0;

    if (g_pop.A == A) g_pop.w = 0;
    if (!(A->pop_su && g_pop.A == A) && !(A->tip_su && g_tip.A == A)) return;
    if (A->cy < A->top || A->cy >= A->top + A->righe) return;
    rc = area_riga(A, A->cy);
    cy = y + 2 + (int)(A->cy - A->top) * AREA_RIGA_H;
    if (sx1 - sx0 < 8 * AREA_CAR_W) return;

    /* the tip: above the caret's line, below when there is no room. A '\n'
     * starts a line (a syntax, then its example), a line wider than the area
     * goes on under itself, broken at a space; the marked part [da, a) is in
     * bytes of the whole text */
    if (A->tip_su && g_tip.A == A) {
        unsigned int lt = (unsigned int)strlen(g_tip.testo), nr = 0, nc = 0, k;
        unsigned int maxc = (unsigned int)((sx1 - sx0 - 8) / AREA_CAR_W);
        unsigned int vcol = area_vcol(A, rc, g_tip.col <= area_lung(A, A->cy) ? g_tip.col : area_lung(A, A->cy));
        unsigned int maxr = (unsigned int)((sy1 - sy0 - 4) / AREA_RIGA_H);
        int w, tx;

        if (maxr < 1) maxr = 1;
        /* the pieces: counted first, drawn after with the same walk */
        for (k = 0; k < 2; k++) {
            unsigned int p = 0, riga_n = 0;

            if (k == 1) {
                if (nc > maxc) nc = maxc;
                w = (int)nc * AREA_CAR_W + 8;
                tx = sx0 + (vcol > A->left ? (int)(vcol - A->left) : 0) * AREA_CAR_W - 4;
                if (tx + w > sx1) tx = sx1 - w;
                if (tx < sx0) tx = sx0;
                tip_h = (int)nr * AREA_RIGA_H + 4;
                tip_y = cy - tip_h - 1;
                if (tip_y < sy0) { tip_y = cy + AREA_RIGA_H + 1; sotto = 1; }
                if (tip_y + tip_h > sy1 || !buf_cresci(&pezzo, &pezzo_posti, lt + 1)) { tip_h = 0; break; }
                ex_fill_rect(o->padre, tx, tip_y, w, tip_h, 0x00FFFFE1u);
                ex_draw_rect(o->padre, tx, tip_y, w, tip_h, 0x00505050u);
            }
            while (p <= lt && riga_n < maxr) {
                unsigned int fine_l = p, fine, cols, sp = 0;
                int ty = tip_y + 2 + (int)riga_n * AREA_RIGA_H;

                while (fine_l < lt && g_tip.testo[fine_l] != '\n') fine_l++;
                /* this piece: the rest of the line, or what fits up to a space */
                fine = p + u8_byte_di(g_tip.testo + p, maxc);
                if (fine >= fine_l) fine = fine_l;
                else {
                    unsigned int b;

                    for (b = fine; b > p + 1; b--)
                        if (g_tip.testo[b - 1] == ' ') { sp = b; break; }
                    if (sp) fine = sp;
                }
                cols = u8_colonne(g_tip.testo + p, fine - p);
                if (k == 0) { if (cols > nc) nc = cols; nr++; }
                else {
                    unsigned int da = g_tip.da, a = g_tip.a;
                    int px = tx + 4;

                    if (da < p) da = p;
                    if (a > fine) a = fine;
                    if (da > fine) da = fine;
                    if (a < da) a = da;
                    /* before, the current parameter on a tint, after */
                    memcpy(pezzo, g_tip.testo + p, da - p);
                    pezzo[da - p] = '\0';
                    ex_draw_text(o->padre, px, ty, pezzo, EX_BLACK);
                    px += (int)u8_colonne(pezzo, da - p) * AREA_CAR_W;
                    if (a > da) {
                        memcpy(pezzo, g_tip.testo + da, a - da);
                        pezzo[a - da] = '\0';
                        ex_fill_rect(o->padre, px, ty, (int)u8_colonne(pezzo, a - da) * AREA_CAR_W,
                                     AREA_RIGA_H, 0x00C8DCFFu);
                        ex_draw_text(o->padre, px, ty, pezzo, 0x00000090u);
                        ex_draw_text(o->padre, px + 1, ty, pezzo, 0x00000090u);   /* bold */
                        px += (int)u8_colonne(pezzo, a - da) * AREA_CAR_W;
                    }
                    memcpy(pezzo, g_tip.testo + a, fine - a);
                    pezzo[fine - a] = '\0';
                    ex_draw_text(o->padre, px, ty, pezzo, EX_BLACK);
                }
                riga_n++;
                p = fine == fine_l ? fine_l + 1 : fine;
            }
        }
    }

    /* the box: under the caret's line (and the tip, if that went below), or
     * above it when there is no room */
    if (A->pop_su && g_pop.A == A && g_pop.n) {
        unsigned int i, vis = g_pop.n < POP_RIGHE ? g_pop.n : POP_RIGHE, larga = 8;
        unsigned int vcol = area_vcol(A, rc, g_pop.col <= area_lung(A, A->cy) ? g_pop.col : area_lung(A, A->cy));
        unsigned int maxc = (unsigned int)((sx1 - sx0 - 12) / AREA_CAR_W);
        int w, h, bx, by;

        for (i = 0; i < g_pop.n; i++) {
            unsigned int c = u8_colonne(g_pop.testo + g_pop.da[i], ~0u);

            if (c > larga) larga = c;
        }
        if (larga > maxc) larga = maxc;
        if (larga > 48) larga = 48;
        w = (int)larga * AREA_CAR_W + 12;
        bx = sx0 + (vcol > A->left ? (int)(vcol - A->left) : 0) * AREA_CAR_W - 3;
        if (bx + w > sx1) bx = sx1 - w;
        if (bx < sx0) bx = sx0;
        /* fewer rows when the area is small */
        while (vis > 1 && (int)vis * AREA_RIGA_H + 4 > (sy1 - sy0) / 2) vis--;
        h = (int)vis * AREA_RIGA_H + 4;
        by = cy + AREA_RIGA_H + 1 + (sotto ? tip_h + 1 : 0);
        if (by + h > sy1) by = cy - h - 1 - (sotto ? 0 : tip_h ? tip_h + 1 : 0);
        if (by < sy0) by = sy0;
        if (g_pop.scelta < g_pop.primo) g_pop.primo = g_pop.scelta;
        if (g_pop.scelta >= g_pop.primo + vis) g_pop.primo = g_pop.scelta + 1 - vis;
        if (!buf_cresci(&pezzo, &pezzo_posti, 4 * larga + 1)) return;

        ex_fill_rect(o->padre, bx, by, w, h, EX_WHITE);
        ex_draw_rect(o->padre, bx, by, w, h, 0x00505050u);
        for (i = 0; i < vis && g_pop.primo + i < g_pop.n; i++) {
            unsigned int k = g_pop.primo + i;
            const char  *t = g_pop.testo + g_pop.da[k];
            unsigned int nb = u8_byte_di(t, larga);
            int          ry = by + 2 + (int)i * AREA_RIGA_H;

            memcpy(pezzo, t, nb);
            pezzo[nb] = '\0';
            if (k == g_pop.scelta) {
                ex_fill_rect(o->padre, bx + 2, ry, w - 4, AREA_RIGA_H, EX_BLUE);
                ex_draw_text(o->padre, bx + 4, ry, pezzo, EX_WHITE);
            } else {
                unsigned int c = ruolo_colore(g_pop.ruoli[k]);

                ex_draw_text(o->padre, bx + 4, ry, pezzo, c);
            }
        }
        /* more rows than shown: a thin bar on the right says where we are */
        if (g_pop.n > vis) {
            int bh = h - 4, th = bh * (int)vis / (int)g_pop.n;
            int ty = by + 2 + bh * (int)g_pop.primo / (int)g_pop.n;

            if (th < 4) th = 4;
            ex_fill_rect(o->padre, bx + w - 5, ty, 3, th, 0x00808080u);
        }
        g_pop.x = bx;
        g_pop.y = by;
        g_pop.w = w;
        g_pop.h = h;
    }
}

/* A press at (px, py): on a row of the box, its number; -1 elsewhere. */
static int area_aiuto_riga(Area *A, int px, int py)
{
    if (!A->pop_su || g_pop.A != A || g_pop.w == 0) return -1;
    if (px < g_pop.x || px >= g_pop.x + g_pop.w || py < g_pop.y + 2 || py >= g_pop.y + g_pop.h - 2) return -1;
    return (int)g_pop.primo + (py - g_pop.y - 2) / AREA_RIGA_H;
}

/* =============================================================================
 * IL COLORITORE DEL C
 *
 * ! STA NEL TOOLKIT E IL GANCIO RESTA GENERICO, ed e' una scelta e non una
 * scorciatoia. Il gancio esiste perche' il controllo non deve sapere nessuna
 * lingua — e infatti non la sa: questa funzione e' un cliente del gancio come
 * un altro, e chiunque puo' passarne una sua. Sta qui, e non in chi la usa,
 * perche' su questo sistema il testo colorato e' quasi sempre C e riscrivere
 * un lessico in ogni programma e' il difetto che le librerie condivise
 * esistono per togliere.
 *
 * ! E NON E' UN COMPILATORE: legge una riga per volta e non sa niente di cosa
 * significhi. Un nome seguito da parentesi lo chiama funzione anche quando e'
 * una macro, e una variabile resta un nome normale — distinguerla vorrebbe dire
 * sapere che cosa e' stato dichiarato, cioe' un'altra cosa. Colorare e'
 * riconoscere le FORME, non capire il programma.
 *
 * Lo stato che attraversa le righe e' uno solo: 1 = si e' dentro un commento
 * a blocco.
 * ============================================================================= */
static const char *const g_c_chiavi[] = {
    "if", "else", "for", "while", "do", "switch", "case", "default", "break",
    "continue", "return", "goto", "sizeof", "typedef", "struct", "union",
    "enum", "static", "extern", "const", "volatile", "register", "inline",
    "auto", "restrict", 0
};

static const char *const g_c_tipi[] = {
    "void", "char", "short", "int", "long", "float", "double", "signed",
    "unsigned", "size_t", "ptrdiff_t", "va_list", "FILE", 0
};

static int c_lettera(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static int c_cifra(char c) { return c >= '0' && c <= '9'; }

static int c_nella(const char *const *tab, const char *p, unsigned int n)
{
    int i;

    for (i = 0; tab[i]; i++)
        if (strlen(tab[i]) == n && strncmp(tab[i], p, n) == 0) return 1;
    return 0;
}

unsigned int ex_highlight_c(void *dato, const char *riga, unsigned char *ruoli,
                         unsigned int stato)
{
    unsigned int n = (unsigned int)strlen(riga);
    unsigned int i = 0;
    int blocco = (stato == 1u);
    int pp = 0;

    (void)dato;

    /* Il preprocessore si riconosce dal primo carattere che non e' uno spazio,
     * e vale per tutta la riga: e' l'unica regola del C che guarda la riga
     * intera invece del carattere. */
    {
        unsigned int k = 0;

        while (k < n && (riga[k] == ' ' || riga[k] == '\t')) k++;
        if (k < n && riga[k] == '#') pp = 1;
    }

    while (i < n) {
        unsigned int inizio = i;
        unsigned int ruolo  = EX_CODE_NORMAL;

        if (blocco) {
            while (i < n) {
                if (riga[i] == '*' && i + 1 < n && riga[i + 1] == '/') {
                    i += 2;
                    blocco = 0;
                    break;
                }
                i++;
            }
            ruolo = EX_CODE_COMMENT;
        } else if (riga[i] == '/' && i + 1 < n && riga[i + 1] == '*') {
            blocco = 1;
            i += 2;
            while (i < n) {
                if (riga[i] == '*' && i + 1 < n && riga[i + 1] == '/') {
                    i += 2;
                    blocco = 0;
                    break;
                }
                i++;
            }
            ruolo = EX_CODE_COMMENT;
        } else if (riga[i] == '/' && i + 1 < n && riga[i + 1] == '/') {
            i = n;
            ruolo = EX_CODE_COMMENT;
        } else if (riga[i] == '"' || riga[i] == '\'') {
            char chiusura = riga[i];

            i++;
            while (i < n) {
                if (riga[i] == '\\' && i + 1 < n) { i += 2; continue; }
                if (riga[i] == chiusura) { i++; break; }
                i++;
            }
            ruolo = EX_CODE_STRING;
        } else if (c_cifra(riga[i])) {
            /* Un numero comincia con una cifra e prosegue con quel che il C
             * ammette dentro: lettere (0x, la e dell'esponente, i suffissi
             * U e L) e il punto. */
            while (i < n && (c_cifra(riga[i]) || c_lettera(riga[i]) ||
                             riga[i] == '.')) i++;
            ruolo = EX_CODE_NUMBER;
        } else if (c_lettera(riga[i])) {
            unsigned int lung;

            while (i < n && (c_lettera(riga[i]) || c_cifra(riga[i]))) i++;
            lung = i - inizio;

            if (c_nella(g_c_chiavi, riga + inizio, lung)) {
                ruolo = EX_CODE_KEYWORD;
            } else if (c_nella(g_c_tipi, riga + inizio, lung)) {
                ruolo = EX_CODE_TYPE;
            } else {
                unsigned int k = i;

                while (k < n && (riga[k] == ' ' || riga[k] == '\t')) k++;
                ruolo = (k < n && riga[k] == '(') ? EX_CODE_FUNCTION
                                                  : EX_CODE_NORMAL;
            }
        } else if (riga[i] == ' ' || riga[i] == '\t') {
            while (i < n && (riga[i] == ' ' || riga[i] == '\t')) i++;
            ruolo = EX_CODE_NORMAL;
        } else {
            i++;
            ruolo = EX_CODE_SYMBOL;
        }

        /* ! DENTRO UNA RIGA DEL PREPROCESSORE VINCE IL PREPROCESSORE, tranne
         * che sulle stringhe e sui commenti: `#include "stdio.h"` deve mostrare
         * il nome del file come una stringa, che e' quello che e'. */
        if (pp && ruolo != EX_CODE_COMMENT && ruolo != EX_CODE_STRING)
            ruolo = EX_CODE_PREPROC;

        while (inizio < i && inizio < n) ruoli[inizio++] = (unsigned char)ruolo;
    }

    return blocco ? 1u : 0u;
}

void ex_textarea_get_cursor(ExWindow f, unsigned int *riga, unsigned int *col)
{
    Area *A = area_da_h(f);

    if (riga) *riga = A ? A->cy + 1 : 0;
    if (col)  *col  = A ? A->cx + 1 : 0;
}

void ex_screen_size(unsigned int *larghezza, unsigned int *altezza)
{
    VideoInfo v;

    if (video_info(&v) != 0) { v.larghezza = 0; v.altezza = 0; }
    if (larghezza) *larghezza = v.larghezza;
    if (altezza)   *altezza   = v.altezza;
}

/* (0.047, voce 184) the screen's mode while the desktop runs: wserver 0.032
 * asks the card's "video" service and lays the windows again. 0, or -errno:
 * -ENOENT no such service (the mode goes through kernel.cfg and a reboot),
 * -EINVAL a mode the card has not, -EBUSY a kernel before 0.392, -ENOSYS a
 * server before 0.032 (no answer). */
static int schermato_mio(const IpcMessage *m, void *dato)
{
    if (m->tipo == WIN_MSG_SCHERMATO && m->sender_pid == *(unsigned int *)dato) return IPC_MIO;
    return IPC_ALTRUI;
}

int ex_screen_set_mode(unsigned int larghezza, unsigned int altezza,
                       unsigned int bit, unsigned int hz)
{
    WinRegione   w;
    WinSchermo   a;
    IpcMessage   meta;
    unsigned int chi;

    if (!server_trova()) return -ENOENT;
    chi = (unsigned int)g_server;
    memset(&w, 0, sizeof(w));
    w.larghezza = larghezza; w.altezza = altezza; w.x = bit; w.y = hz;
    if (ipc_send(chi, WIN_MSG_SCHERMO_MODO, &w, sizeof(w)) < 0) return -errno;
    /* the card may take seconds (a modeset, the panel's link training) */
    memset(&a, 0, sizeof(a));
    if (ipc_scegli(schermato_mio, &chi, &meta, &a, sizeof(a), 20000) < 0) return -ENOSYS;
    return a.esito;
}

/* -----------------------------------------------------------------------------
 * Le immagini
 *
 * ! IL FORMATO SI RICONOSCE DAI PRIMI BYTE, NON DALL'ESTENSIONE. Un file
 * chiamato .jpg puo' essere un PNG, e succede: fidarsi del nome vuol dire
 * passare i byte al lettore sbagliato, che li interpreta e disegna
 * spazzatura invece di dire «non e' mio».
 *
 * ! LA TABELLA E' IL PUNTO. Aggiungere JPG, PNG o ICO vuol dire scrivere un
 * lettore e aggiungere una riga qui: non si tocca ne' questa funzione, ne'
 * exwin.h, ne' — soprattutto — il server.
 * --------------------------------------------------------------------------- */
typedef int (*ExLettore)(ExWindow f, const unsigned char *d, unsigned int n,
                         int x, int y);

/* BMP non compresso a 24 o 32 bit: e' il formato piu' semplice che esista, e
 * serve a far nascere la struttura contro qualcosa che si puo' verificare. */
static int leggi_bmp(ExWindow f, const unsigned char *d, unsigned int n,
                     int x, int y)
{
    unsigned int off, larg, alt, bit, riga, i, j;

    if (n < 54 || d[0] != 'B' || d[1] != 'M') return 0;

    off  = (unsigned int)d[10] | ((unsigned int)d[11] << 8) |
           ((unsigned int)d[12] << 16) | ((unsigned int)d[13] << 24);
    larg = (unsigned int)d[18] | ((unsigned int)d[19] << 8) |
           ((unsigned int)d[20] << 16) | ((unsigned int)d[21] << 24);
    alt  = (unsigned int)d[22] | ((unsigned int)d[23] << 8) |
           ((unsigned int)d[24] << 16) | ((unsigned int)d[25] << 24);
    bit  = (unsigned int)d[28] | ((unsigned int)d[29] << 8);

    if (bit != 24 && bit != 32) return 0;
    if (larg == 0 || alt == 0 || larg > 4096 || alt > 4096) return 0;

    /* ! LE RIGHE SONO ALLINEATE A QUATTRO BYTE, e saltarlo da' un'immagine
     * che si inclina progressivamente verso il basso — un difetto che si
     * riconosce a colpo d'occhio, ma solo se si sa che esiste. */
    riga = ((larg * (bit / 8)) + 3u) & ~3u;
    if (off + riga * alt > n) return 0;

    for (j = 0; j < alt; j++) {
        /* ! E LE RIGHE STANNO SOTTOSOPRA: un BMP parte dal fondo. */
        const unsigned char *r = d + off + (alt - 1 - j) * riga;

        for (i = 0; i < larg; i++) {
            const unsigned char *p = r + i * (bit / 8);
            unsigned int c = ((unsigned int)p[2] << 16) |
                             ((unsigned int)p[1] << 8) | p[0];
            ex_fill_rect(f, x + (int)i, y + (int)j, 1, 1, c);
        }
    }
    return 1;
}

/* I formati che costano — PNG oggi, JPG e ICO domani — stanno in eximg.so, e
 * questa e' la riga che li porta dentro.
 *
 * ! SI APRE ALLA PRIMA IMMAGINE CHE NESSUNO HA RICONOSCIUTO, non all'avvio. Un
 * pannello, un orologio, una barra delle applicazioni non disegnano un PNG
 * mai: se il toolkit si collegasse alla libreria, la pagherebbero anche loro
 * — ed e' esattamente la ragione per cui eximg e' una libreria a parte invece
 * che due funzioni in piu' qui dentro. Aperta una volta, l'indirizzo resta.
 *
 * ! E SE eximg.so NON C'E', NON SI MUORE: si rende 0, cioe' «questo formato
 * non lo so leggere». Gli stub di exwin e exdlg gridano e muoiono, e li' e'
 * giusto — un programma che chiama ex_finestra() senza toolkit non puo' fare
 * niente. Qui invece il programma sa disegnare, sa leggere i BMP, e gli manca
 * un formato: farlo morire vorrebbe dire che installare mezza libreria grafica
 * spegne applicazioni che funzionerebbero.
 *
 * ! IL PERCORSO E' DOPPIO PER LA STESSA RAGIONE DEGLI STUB: su un sistema
 * installato le librerie stanno in /exwin/lib, avviando dal CD sotto /cdrom. */
/* ! LE DUE FUNZIONI DI eximg SI CERCANO UNA VOLTA SOLA E LE USANO IN DUE:
 * leggi_eximg() per disegnare un'immagine, e le icone per tenersela. Prima
 * questo blocco stava dentro leggi_eximg con le sue variabili statiche; averlo
 * qui evita che la seconda strada apra una SECONDA volta la stessa libreria. */
static int eximg_funzioni(int (**carica)(const unsigned char *, unsigned int,
                                         EximgBitmap *),
                          void (**libera)(EximgBitmap *))
{
    static const char *const dove[] = {
        "/exwin/lib/eximg.so",
        "/cdrom/exwin/lib/eximg.so"
    };
    static int (*f_carica)(const unsigned char *, unsigned int, EximgBitmap *);
    static void (*f_libera)(EximgBitmap *);
    static int cercata = 0;

    if (!cercata) {
        const ExLibTesta *t;

        cercata = 1;    /* ! PRIMA DEL TENTATIVO: se la libreria non c'e', non
                         * si torna a cercarla a ogni immagine. */
        t = exlib_apri_fra(dove, (int)(sizeof dove / sizeof dove[0]));
        if (t) {
            f_carica = (int (*)(const unsigned char *, unsigned int,
                                EximgBitmap *))exlib_simbolo(t, "eximg_carica");
            f_libera = (void (*)(EximgBitmap *))exlib_simbolo(t, "eximg_libera");
        }
    }

    /* Uno dei due senza l'altro vuol dire una eximg.so piu' vecchia di questo
     * toolkit: si rinuncia al formato invece di chiamare un indirizzo nullo. */
    if (!f_carica || !f_libera) return 0;

    *carica = f_carica;
    *libera = f_libera;
    return 1;
}

static int leggi_eximg(ExWindow f, const unsigned char *d, unsigned int n,
                       int x, int y)
{
    int (*carica)(const unsigned char *, unsigned int, EximgBitmap *);
    void (*libera)(EximgBitmap *);
    EximgBitmap bm;

    if (!eximg_funzioni(&carica, &libera)) return 0;

    if (!carica(d, n, &bm)) return 0;

    ex_pixmap(f, x, y, (int)bm.larghezza, (int)bm.altezza, bm.px, bm.larghezza);
    libera(&bm);
    return 1;
}

/* ! L'ORDINE CONTA: PRIMA CIO' CHE SI SA FARE IN CASA. leggi_eximg e' l'ultimo
 * perche' aprire una libreria costa, e non ha senso pagarlo per un BMP. */
static const ExLettore g_lettori[] = { leggi_bmp, leggi_eximg, 0 };

/* =============================================================================
 * LE ICONE
 *
 * ! UN'ICONA SI APRE UNA VOLTA E SI DISEGNA MILLE, che e' tutta la differenza
 * con ex_draw_image(). Un menu di dieci voci si ridisegna a ogni apertura: con
 * la strada delle immagini sarebbero dieci letture di file e dieci
 * decodifiche ogni volta che si preme "Avvio".
 *
 * ! LA MISURA RICHIESTA SI TIENE ACCANTO A QUELLA VERA. Chi disegna chiede un
 * lato, e quasi sempre chiede sempre lo stesso: si conserva l'ultima resa
 * fatta, e finche' lato e sfondo non cambiano non si riduce piu' niente. Un
 * menu paga UNA riduzione per icona, alla prima apertura.
 * ============================================================================= */
#define ICONE_INIZIO 32         /* the first slots, then doubling (exwin.so 0.020) */

typedef struct {
    unsigned int  usata;
    unsigned int *px;           /* ARGB, com'e' nel file */
    unsigned int  w, h;

    unsigned int *resa;         /* l'ultima resa, gia' fusa sullo sfondo */
    unsigned int  resa_lato;
    unsigned int  resa_sfondo;
} Icona;

static Icona      **g_icone = 0;      /* icona_di() hands out pointers */
static unsigned int g_icone_posti = 0;

/* Decodifica in un buffer NOSTRO: BMP in casa, il resto a eximg.
 *
 * ! SI COPIA INVECE DI TENERE IL BUFFER DI eximg, e costa sedici kilobyte per
 * un'icona da 64. In cambio la memoria dell'icona e' allocata e liberata da
 * una parte sola: tenere quella di eximg vorrebbe dire ricordarsi per sempre
 * quale funzione la libera, e chiamarla anche il giorno che eximg.so non
 * c'e' piu'. */
static int icona_decodifica(const unsigned char *d, unsigned int n,
                            unsigned int **px, unsigned int *w, unsigned int *h)
{
    int (*carica)(const unsigned char *, unsigned int, EximgBitmap *);
    void (*libera)(EximgBitmap *);
    EximgBitmap bm;
    unsigned int quanti;

    /* Il BMP lo sa leggere il toolkit, e un .bmp non deve aprire eximg.so. */
    if (n >= 54 && d[0] == 'B' && d[1] == 'M') {
        unsigned int off, larg, alt, bit, riga, i, j;
        unsigned int *out;

        off  = (unsigned int)d[10] | ((unsigned int)d[11] << 8) |
               ((unsigned int)d[12] << 16) | ((unsigned int)d[13] << 24);
        larg = (unsigned int)d[18] | ((unsigned int)d[19] << 8) |
               ((unsigned int)d[20] << 16) | ((unsigned int)d[21] << 24);
        alt  = (unsigned int)d[22] | ((unsigned int)d[23] << 8) |
               ((unsigned int)d[24] << 16) | ((unsigned int)d[25] << 24);
        bit  = (unsigned int)d[28] | ((unsigned int)d[29] << 8);

        if (bit != 24 && bit != 32) return 0;
        /* Erano 512: il tetto delle icone. Qui passano anche gli sfondi. */
        if (larg == 0 || alt == 0 || larg > 4096 || alt > 4096) return 0;

        riga = ((larg * (bit / 8)) + 3u) & ~3u;
        if (off + riga * alt > n) return 0;

        out = (unsigned int *)malloc(larg * alt * sizeof(unsigned int));
        if (!out) return 0;

        for (j = 0; j < alt; j++) {
            /* Le righe di un BMP stanno sottosopra. */
            const unsigned char *r = d + off + (alt - 1 - j) * riga;

            for (i = 0; i < larg; i++) {
                const unsigned char *p = r + i * (bit / 8);

                /* ! UN BMP A 24 BIT E' OPACO, e l'alfa va messa a 255 a mano:
                 * lasciarla a zero darebbe un'icona che la fusione qui sotto
                 * rende invisibile - un difetto che sembra "l'icona non si
                 * carica" mentre si sta disegnando benissimo, tutta
                 * trasparente. */
                out[j * larg + i] =
                    ((bit == 32 ? (unsigned int)p[3] : 255u) << 24) |
                    ((unsigned int)p[2] << 16) |
                    ((unsigned int)p[1] << 8) | (unsigned int)p[0];
            }
        }

        *px = out; *w = larg; *h = alt;
        return 1;
    }

    if (!eximg_funzioni(&carica, &libera)) return 0;
    if (!carica(d, n, &bm)) return 0;

    quanti = bm.larghezza * bm.altezza;
    *px = (unsigned int *)malloc(quanti * sizeof(unsigned int));
    if (!*px) { libera(&bm); return 0; }

    memcpy(*px, bm.px, quanti * sizeof(unsigned int));
    *w = bm.larghezza;
    *h = bm.altezza;
    libera(&bm);
    return 1;
}

/* ! UN'IMMAGINE SI LEGGE TUTTA, QUANTO E' LUNGA (9 ottobre 2026). Fino a ieri
 * ex_draw_image e ex_draw_image_mode ne leggevano i primi 256 KB con una
 * read sola: bastava alle icone e alle figure dei programmi, e una fotografia
 * messa come sfondo - due, tre megabyte - arrivava al decodificatore monca.
 * «Non si legge come immagine», diceva la scrivania, dello stesso file che
 * Immagini apriva. Il tetto resta, ma e' quello di Immagini diviso due: 32 MB.
 * Rende i byte (da liberare con free) e quanti sono; 0 se non si legge. */
#define IMMAGINE_FILE_MAX (32u * 1024u * 1024u)
static unsigned char *immagine_file(const char *percorso, unsigned int *quanti)
{
    unsigned char *d;
    unsigned int   letti = 0;
    long           lungo;
    int            fd, n;

    if (!percorso || !percorso[0]) return 0;
    fd = open(percorso, O_RDONLY);
    if (fd < 0) return 0;
    lungo = lseek(fd, 0, SEEK_END);
    lseek(fd, 0, SEEK_SET);
    if (lungo <= 0 || (unsigned long)lungo > IMMAGINE_FILE_MAX) { close(fd); return 0; }
    d = (unsigned char *)malloc((unsigned int)lungo);
    if (!d) { close(fd); return 0; }
    while (letti < (unsigned int)lungo &&
           (n = (int)read(fd, d + letti, (unsigned int)lungo - letti)) > 0)
        letti += (unsigned int)n;
    close(fd);
    if (letti == 0) { free(d); return 0; }
    *quanti = letti;
    return d;
}

/* ex_draw_image_mode: il perche' sta in exwin.h. */
int ex_draw_image_mode(ExWindow f, const char *percorso, int x, int y,
                        int w, int h, int modo, unsigned int sfondo)
{
    unsigned char *d;
    unsigned int   n = 0;
    unsigned int  *px = 0, *out, iw = 0, ih = 0;
    int            i, j, ox = 0, oy = 0;

    if (!percorso || w <= 0 || h <= 0) return 0;
    if (modo == EX_IMAGE_TOPLEFT) {
        ex_fill_rect(f, x, y, w, h, sfondo);
        return ex_draw_image(f, percorso, x, y);
    }

    d = immagine_file(percorso, &n);
    if (!d) return 0;
    if (!icona_decodifica(d, n, &px, &iw, &ih) || iw == 0 || ih == 0) {
        free(d);
        if (px) free(px);
        return 0;
    }
    free(d);

    out = (unsigned int *)malloc((unsigned int)w * (unsigned int)h *
                                 sizeof(unsigned int));
    if (!out) { free(px); return 0; }

    /* Il centro: di quanto l'immagine sta a destra e in basso dell'angolo
     * del riquadro. Negativo quando e' piu' grande: si prende il suo mezzo. */
    if (modo == EX_IMAGE_CENTER) {
        ox = (w - (int)iw) / 2;
        oy = (h - (int)ih) / 2;
    }

    for (j = 0; j < h; j++) {
        for (i = 0; i < w; i++) {
            int sx, sy;

            if (modo == EX_IMAGE_STRETCH) {
                sx = (int)((unsigned int)i * iw / (unsigned int)w);
                sy = (int)((unsigned int)j * ih / (unsigned int)h);
            } else if (modo == EX_IMAGE_TILE) {
                sx = i % (int)iw;
                sy = j % (int)ih;
            } else {
                sx = i - ox;
                sy = j - oy;
                if (sx < 0 || sy < 0 || sx >= (int)iw || sy >= (int)ih) {
                    out[j * w + i] = sfondo;
                    continue;
                }
            }
            /* ! OPACA, COME IN ex_draw_image: i lettori di PNG e JPG lasciano
             * l'alfa a zero ("alfa ignorata" in eximg/png.c), e fonderla
             * darebbe uno sfondo tinta unita al posto della foto. */
            out[j * w + i] = px[(unsigned int)sy * iw + (unsigned int)sx] & 0xFFFFFF;
        }
    }

    ex_pixmap(f, x, y, w, h, out, (unsigned int)w);
    free(out);
    free(px);
    return 1;
}

ExIcon ex_icon_open(const char *percorso)
{
    unsigned char *d;
    unsigned int   cap = 256u * 1024u;
    unsigned int   i;
    int            fd, n;
    unsigned int  *px = 0, w = 0, h = 0;

    if (!percorso || !percorso[0]) return 0;

    for (i = 0; i < (int)g_icone_posti; i++) if (!g_icone[i]->usata) break;
    if (i == (int)g_icone_posti &&
        ptab_cresci((void ***)&g_icone, &g_icone_posti, ICONE_INIZIO, sizeof(Icona)) != 0)
        return 0;                       /* no memory */

    fd = open(percorso, O_RDONLY);
    if (fd < 0) return 0;

    d = (unsigned char *)malloc(cap);
    if (!d) { close(fd); return 0; }

    n = (int)read(fd, d, cap);
    close(fd);

    if (n <= 0 || !icona_decodifica(d, (unsigned int)n, &px, &w, &h)) {
        free(d);
        return 0;
    }
    free(d);

    memset(g_icone[i], 0, sizeof(Icona));
    g_icone[i]->usata = 1;
    g_icone[i]->px = px;
    g_icone[i]->w  = w;
    g_icone[i]->h  = h;

    return (ExIcon)(i + 1);            /* 0 resta "nessuna icona" */
}

static Icona *icona_di(ExIcon ic)
{
    if (ic == 0 || ic > g_icone_posti) return 0;
    if (!g_icone[ic - 1]->usata) return 0;
    return g_icone[ic - 1];
}

unsigned int ex_icon_size(ExIcon ic)
{
    Icona *I = icona_di(ic);

    if (!I) return 0;
    return I->w < I->h ? I->w : I->h;
}

/* La riduzione: la MEDIA dei pixel che finiscono in uno solo, alfa compresa.
 *
 * ! SI MEDIA ANCHE L'ALFA, E PRIMA DI FONDERE. Un bordo dove meta' dei pixel
 * sono trasparenti deve uscire mezzo trasparente; mediando i colori e
 * prendendo l'alfa di uno solo si ottiene un alone del colore dei pixel
 * invisibili - che nei file veri e' il nero, e si vede benissimo.
 *
 * ! E IL COLORE SI MEDIA PESATO SULL'ALFA. Un pixel trasparente ha un colore
 * qualunque sotto - spesso nero - e contarlo come gli altri sporca il bordo.
 * Contano per quanto si vedono. */
static void riduci(const unsigned int *src, unsigned int sw, unsigned int sh,
                   unsigned int *dst, unsigned int lato, unsigned int sfondo)
{
    unsigned int x, y;
    unsigned int sr = (sfondo >> 16) & 0xFF;
    unsigned int sg = (sfondo >> 8) & 0xFF;
    unsigned int sb = sfondo & 0xFF;

    for (y = 0; y < lato; y++) {
        unsigned int y0 = y * sh / lato;
        unsigned int y1 = (y + 1) * sh / lato;

        if (y1 <= y0) y1 = y0 + 1;

        for (x = 0; x < lato; x++) {
            unsigned int x0 = x * sw / lato;
            unsigned int x1 = (x + 1) * sw / lato;
            unsigned int i, j, quanti = 0;
            unsigned long a = 0, r = 0, g = 0, b = 0;
            unsigned int am, rm, gm, bm;

            if (x1 <= x0) x1 = x0 + 1;

            for (j = y0; j < y1 && j < sh; j++)
                for (i = x0; i < x1 && i < sw; i++) {
                    unsigned int c  = src[j * sw + i];
                    unsigned int ca = (c >> 24) & 0xFF;

                    a += ca;
                    r += ((c >> 16) & 0xFF) * ca;
                    g += ((c >> 8) & 0xFF) * ca;
                    b += (c & 0xFF) * ca;
                    quanti++;
                }

            if (!quanti) { dst[y * lato + x] = sfondo; continue; }

            am = (unsigned int)(a / quanti);
            if (a == 0) {
                /* Tutto trasparente: e' sfondo, e i colori non contano. */
                dst[y * lato + x] = sfondo;
                continue;
            }
            rm = (unsigned int)(r / a);
            gm = (unsigned int)(g / a);
            bm = (unsigned int)(b / a);

            /* La fusione sullo sfondo, che ex_pixmap non sa fare. */
            dst[y * lato + x] =
                (((rm * am + sr * (255 - am)) / 255) << 16) |
                (((gm * am + sg * (255 - am)) / 255) << 8) |
                 ((bm * am + sb * (255 - am)) / 255);
        }
    }
}

int ex_icon_draw(ExWindow f, ExIcon ic, int x, int y,
                     unsigned int lato, unsigned int sfondo)
{
    Icona *I = icona_di(ic);

    if (!I || lato == 0 || lato > 512) return 0;

    if (!I->resa || I->resa_lato != lato || I->resa_sfondo != sfondo) {
        unsigned int *nuova = (unsigned int *)malloc(lato * lato *
                                                     sizeof(unsigned int));

        if (!nuova) return 0;
        riduci(I->px, I->w, I->h, nuova, lato, sfondo);

        if (I->resa) free(I->resa);
        I->resa        = nuova;
        I->resa_lato   = lato;
        I->resa_sfondo = sfondo;
    }

    ex_pixmap(f, x, y, (int)lato, (int)lato, I->resa, lato);
    return 1;
}

/* ! L'ICONA SI ATTACCA AL CONTROLLO, e da quel momento la disegna LUI. E'
 * l'unico modo perche' un pulsante con l'icona resti un pulsante: disegnarla
 * sopra da fuori vorrebbe dire rifarlo a ogni ridisegno del padre, ricordarsi
 * di spostarla quando il controllo si sposta, e scoprire che sotto il testo
 * era centrato sul pulsante intero.
 *
 * Serve al menu della scrivania oggi, e servira' a chi genera finestre con
 * exide: un pulsante con un'icona e' un pulsante con un campo in piu', non un
 * controllo nuovo.
 *
 * `lato` a 0 sceglie da se': l'altezza del controllo meno un po' d'aria. */
void ex_set_icon(ExWindow c, ExIcon ic, unsigned int lato)
{
    Oggetto *o = ogg(c);

    if (!o) return;

    o->icona = ic;

    if (lato == 0) {
        int l = (int)o->h - 6;

        if (l < 8)  l = 8;
        if (l > 64) l = 64;
        lato = (unsigned int)l;
    }
    o->icona_lato = lato;
}

void ex_icon_close(ExIcon ic)
{
    Icona *I = icona_di(ic);

    if (!I) return;
    if (I->px)   free(I->px);
    if (I->resa) free(I->resa);
    memset(I, 0, sizeof(Icona));
}

int ex_draw_image(ExWindow f, const char *percorso, int x, int y)
{
    int k;
    unsigned char *d;
    unsigned int n = 0;

    d = immagine_file(percorso, &n);
    if (!d) return 0;

    /* ! UN BMP GRANDE VA IN UN COLPO SOLO. leggi_bmp lo disegna un punto per
     * volta: va bene per una figura piccola, e per uno sfondo da 1024x768
     * sono ottocentomila richieste al server. Sopra i 256 KB si decodifica in
     * memoria e si manda una pixmap, come fa eximg con PNG e JPG. */
    if (n > 256u * 1024u && d[0] == 'B' && d[1] == 'M') {
        unsigned int *px = 0, w = 0, h = 0, i;

        if (icona_decodifica(d, n, &px, &w, &h)) {
            for (i = 0; i < w * h; i++) px[i] &= 0xFFFFFF;
            ex_pixmap(f, x, y, (int)w, (int)h, px, w);
            free(px);
            free(d);
            return 1;
        }
    }

    for (k = 0; g_lettori[k]; k++)
        if (g_lettori[k](f, d, n, x, y)) { free(d); return 1; }

    free(d);
    return 0;
}

/* The grid (0.034, voce 141): on the statics above. */
#include "griglia.c"
#include "albero.c"
#include "appmenu.c"
