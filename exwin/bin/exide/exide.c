/* =============================================================================
 * exwin/bin/exide/exide.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * EX-IDE — l'ambiente di sviluppo visuale: si disegna una finestra, esce del C
 *
 * Tre aree, come in Visual Basic: a sinistra gli strumenti, in mezzo la
 * maschera su cui si dispongono, a destra le proprieta' di quello scelto.
 * Doppio clic su un controllo e si apre l'editor, dentro la funzione che
 * l'evento chiamera'.
 *
 * =============================================================================
 * ! LA GIUNTURA FRA IL DISEGNO E IL CODICE E' L'ID, e c'era gia'.
 *
 * `ex_create("button", ..., padre, ID, 0)` da' a ogni controllo un numero, e
 * l'evento torna come EXM_COMMAND con quel numero dentro. Nel disegno il
 * pulsante E' `ID_PULSANTE1`, nel sorgente c'e' `case ID_PULSANTE1:`. Questo
 * programma e' fattibile qui piu' che altrove perche' ExWin era gia' fatto a
 * forma di VB6: non c'e' niente da inventare, c'e' da SCRIVERE quel che il
 * disegno dice.
 *
 * =============================================================================
 * ! TRE FILE, E LA REGOLA CHE DECIDE SE IL PROGETTO SOPRAVVIVE
 *
 *     finestra.dis      lo scrive e lo legge SOLO exide
 *     finestra.h        lo scrive SOLO exide: gli id, i puntatori, i prototipi
 *     finestra_gen.c    lo scrive SOLO exide: crea i controlli e smista
 *     finestra.c        lo scrivi SOLO tu; exide ci AGGIUNGE gli handler che
 *                       mancano, in fondo, e non riscrive mai quel che c'e'
 *
 * E' il punto in cui VB6 si rompeva: un file solo, scritto a meta' dal
 * generatore e a meta' a mano, e ogni rigenerazione era una scommessa. Qui il
 * generato e lo scritto non si toccano mai — e' il modello di Qt
 * (`.ui` -> `ui_form.h`), l'unico che regge dopo mesi di modifiche a mano.
 *
 * ! E IL DOPPIO CLIC AGGIUNGE SOLO SE NON C'E'. Su un controllo che ha gia' la
 * sua funzione, il doppio clic porta il cursore su quella riga e basta.
 * ============================================================================= */

#include "libc.h"
#include "kbd_proto.h"
#include "exwin.h"
#include "exdlg.h"
#include "exinfo.h"
#include "excodice.h"

/* +0.001 a ogni modifica, aggiunta o prova: `exide -version` la stampa.
 * Vedi EX_VERSIONE in libc.h; la stessa stringa la mostra «Informazioni su». */
#define VERSIONE_APP "0.033"   /* 0.033: the code editors with excodice.so - the names in a tree, colours by language, the box of names and the parameters while typing (voce 185); 0.032: line numbers and "Riga N, Col M" in both editors (voce 176) */
EX_VERSIONE("exide", VERSIONE_APP);

/* -----------------------------------------------------------------------------
 * Gli id dei comandi. Sopra 900 quelli del menu, sotto i controlli veri.
 * --------------------------------------------------------------------------- */
#define ID_STRUMENTI   10   /* la lista degli strumenti, a sinistra */
#define ID_PROPRIETA   11   /* la lista delle proprieta', a destra */
#define ID_VALORE      12   /* la casella in cui si scrive il valore */
#define ID_APPLICA     13
#define ID_ELIMINA     14
#define ID_FORM        15   /* l'elenco a discesa delle maschere */
#define ID_FORM_NUOVA  16
#define ID_FORM_TOGLI  17

#define ID_NUOVO      901
#define ID_APRI       902
#define ID_SALVA      903
#define ID_SALVA_COME 904
#define ID_CHIUDI     905
#define ID_ESCI       906

#define ID_COPIA      911
#define ID_INCOLLA    912
#define ID_TAGLIA     913
#define ID_CANCELLA   914
#define ID_CERCA      915
#define ID_SOSTIT     916
#define ID_ANNULLA    917
#define ID_RIFAI      918

#define ID_SORGENTE   921
#define ID_SHELL      922
#define ID_COMPILA    923
#define ID_LIBRERIE   924
#define ID_FILES      925
#define ID_DIRECTORY  926
#define ID_PROGETTO   927
#define ID_ICONA      928   /* scegliere l'icona del controllo scelto */
#define ID_AUTOAGG    989   /* Strumenti > Autoaggiorna Proprieta (30 settembre 2026) */

#define ID_MANUALE    931
#define ID_INFO       932

/* La finestra del compilatore e quella delle librerie. */
#define ID_CC_RADICE  951
#define ID_CC_OPZ     952
#define ID_CC_NOME    953
#define ID_CC_SCRIVI  954
#define ID_CC_COMPILA 955
#define ID_CC_CHIUDI  956
#define ID_CC_USCITA  957
#define ID_LIB_ELENCO 961
#define ID_LIB_AGG    962
#define ID_LIB_CHIUDI 963
#define ID_PR_AUTORE  971
#define ID_PR_VERS    972
#define ID_PR_DESCR   973
#define ID_PR_NOTA    974
#define ID_PR_SALVA   975
#define ID_PR_CHIUDI  976
#define ID_FL_ELENCO  981
#define ID_FL_CHIUDI  982
#define ID_FE_SALVA   983
#define ID_FE_CERCA   984
#define ID_FE_CHIUDI  985
#define ID_FE_SOSTIT  986
#define ID_FE_TAB     987
#define ID_FE_APRI    988
#define ID_FE_NOMI    989       /* the file editor's names (voce 185) */

/* La finestra dell'editor: il suo menu e i suoi controlli. */
#define ID_ED_SALVA   941
#define ID_ED_CHIUDI  942
#define ID_ED_FUNZ    943
#define ID_ED_CODICE  944
#define ID_ED_TAB     945

#define PERC_MAX      320

/* =============================================================================
 * GLI STRUMENTI — la tavola che dice tutto quello che exide sa di un controllo
 *
 * ! UNA RIGA PER CONTROLLO, E NIENTE ALTROVE. Aggiungere uno strumento e' una
 * riga qui: il pannello di sinistra, il disegno sulla maschera, il nome
 * predefinito, l'evento e il codice generato leggono tutti da questa tavola.
 * Sparpagliare le stesse informazioni in cinque `switch` vorrebbe dire cinque
 * posti da tenere d'accordo, e il quinto che se ne dimentica genera codice che
 * non compila.
 *
 * ! L'EVENTO PREDEFINITO E' IL PRIMO DELLA LISTA, e gli altri si scelgono dalle
 * proprieta'. Un pulsante nasce con «Clic» perche' e' quel che fa un pulsante;
 * chi vuole «SulMouse» lo dice, e non deve dirlo per avere il caso normale.
 * ============================================================================= */
#define EVENTI_MAX  3

typedef struct {
    const char *classe;             /* la classe di ExWin */
    const char *etichetta;          /* come si chiama nel pannello */
    const char *prefisso;           /* Pulsante1, Casella2... */
    int         w, h;               /* la misura con cui nasce */
    const char *evento[EVENTI_MAX]; /* [0] e' quello predefinito, 0 = fine */
    /* I nomi italiani degli stessi eventi, di prima del 3 ottobre 2026: un
     * progetto vecchio ha in finestra.c gli handler con quei nomi, e
     * handler_assicura() li rinomina invece di aggiungerne di vuoti. */
    const char *evento_it[EVENTI_MAX];
} Strumento;

static const Strumento g_strum[] = {
    /* classe ExWin, nome nel pannello, prefisso del nome, misura,
     * eventi (inglese), eventi di prima (italiano) */
    { "button",    "Pulsante",      "Button",    90, 26, { "Click", "MouseOver", 0 },   { "Clic", "SulMouse", 0 } },
    { "label",     "Etichetta",     "Label",     90, 16, { "MouseOver", "Click", 0 },   { "SulMouse", "Clic", 0 } },
    { "textbox",   "Casella testo", "TextBox",  140, 22, { "Changed", "Enter", 0 },     { "Cambiato", "Invio", 0 } },
    { "checkbox",  "Checkbox",      "CheckBox", 140, 20, { "Changed", 0, 0 },           { "Cambiato", 0, 0 } },
    { "radio",     "Radio",         "Radio",    140, 20, { "Changed", 0, 0 },           { "Cambiato", 0, 0 } },
    { "frame",     "Riquadro",      "Frame",    160, 90, { 0, 0, 0 },                   { 0, 0, 0 } },
    { "separator", "Separatore",    "Line",     160,  2, { 0, 0, 0 },                   { 0, 0, 0 } },
    { "header",    "Intestazione",  "Heading",  200, 22, { 0, 0, 0 },                   { 0, 0, 0 } },
    { "list",      "Lista",         "List",     160,110, { "Selected", "Opened", 0 },   { "Scelta", "Apertura", 0 } },
    { "textarea",  "Area testo",    "TextArea", 200,120, { "Changed", 0, 0 },           { "Cambiato", 0, 0 } },
    { "codearea",  "Area codice",   "CodeArea", 240,140, { "Changed", 0, 0 },           { "Cambiato", 0, 0 } },
    { "combo",     "Elenco",        "ComboBox", 140, 22, { "Selected", 0, 0 },          { "Scelta", 0, 0 } },
    { "tab",       "Linguette",     "Tabs",     200, 24, { "Selected", 0, 0 },          { "Scelta", 0, 0 } },
    { "scrollbar", "Scorrimento",   "ScrollBar", 16,120, { "Scrolled", 0, 0 },          { "Scorso", 0, 0 } },
    { "image",     "Immagine",      "Image",     64, 64, { 0, 0, 0 },                   { 0, 0, 0 } },
    /* (0.031, voce 141) Changed is a check: int, 0 accepts (see ARRIVA_GRIGLIA) */
    { "grid",      "Griglia",       "Grid",     320,160, { "Changed", "Selected", "HeaderClick" }, { 0, 0, 0 } },
};

#define STRUM_N ((int)(sizeof(g_strum) / sizeof(g_strum[0])))

/* Che cos'e' ogni strumento, in una frase: sta sotto l'elenco, per quello
 * scelto o per quello sotto il mouse. Nello stesso ordine di g_strum. */
static const char *const g_strum_dice[] = {
    "Un bottone da premere: l'evento Click.",
    "Una scritta fissa; puo' avere un'icona.",
    "Una riga dove si scrive: Changed, Enter.",
    "Una casella da spuntare, si' o no.",
    "Una scelta fra piu' cerchi dello stesso riquadro.",
    "Una cornice col titolo che raggruppa altri controlli.",
    "Una riga che divide due zone.",
    "Una fascia blu con un titolo.",
    "Un elenco di righe da scegliere.",
    "Testo su piu' righe.",
    "Testo su piu' righe, colorato come il C.",
    "Una casella con l'elenco a discesa.",
    "Le linguette per cambiare pagina.",
    "Una barra di scorrimento.",
    "Un'immagine o un'icona.",
    "Righe e colonne come un foglio di calcolo; le colonne nella proprieta' colonne.",
};
#define DICE_PUNTATORE "Sceglie e sposta gli oggetti gia' sulla maschera."

/* Il pannello degli strumenti, a sinistra: una riga per strumento con la sua
 * miniatura, la prima e' il puntatore. Vedi disegna_strumenti(). */
#define STR_X     6
#define STR_Y     46
#define STR_W     152
#define STR_RIGA  21
static int g_str_h = 396;
static int g_str_sopra = -2;        /* la riga sotto il mouse: -1 puntatore, -2 nessuna */

/* =============================================================================
 * IL DISEGNO — i controlli messi sulla maschera
 * ============================================================================= */
#define CTRL_MAX   64
#define NOME_MAX   24
#define TESTO_MAX  48

#define ICONA_MAX  96

typedef struct {
    int          usato;
    int          tipo;              /* quale riga di g_strum */
    int          form;              /* di quale maschera fa parte */
    char         nome[NOME_MAX];
    char         testo[TESTO_MAX];
    int          x, y, w, h;        /* dentro la maschera */
    unsigned int id;
    int          evento;            /* quale voce di g_strum[tipo].evento */

    /* ! AL CONTRARIO, APPOSTA: «nascosto» e «spento» valgono 0 nel caso
     * normale, cosi' un controllo appena azzerato (memset, un progetto di
     * prima) nasce visibile e attivo senza che nessuno debba ricordarsene.
     * Nel pannello si leggono come «visibile» e «attivo», si' o no. */
    int          nascosto;          /* nasce con ex_set_visible(c, 0) */
    int          spento;            /* nasce con ex_set_enabled(c, 0) */
    /* Un secondo handler, <nome>_MouseOver(), accanto a quello dell'evento:
     * chiamato quando il puntatore arriva sul controllo (EXM_MOUSE_OVER). */
    int          sulmouse;

    /* ! L'ICONA E' UN PERCORSO, NON UN'IMMAGINE. Qui dentro sta la riga che
     * finira' nel codice generato; l'icona vera la apre il programma generato
     * quando parte, e la apre exide solo per FARLA VEDERE nel disegnatore.
     * Tenere il bitmap dentro il progetto vorrebbe dire copiarlo nel .dis, e
     * un file di disegno che si porta dentro le immagini non si legge piu' con
     * un editore di testo. */
    char         icona[ICONA_MAX];
    ExIcon      ic;                /* solo per il disegnatore, non si salva */

    /* (0.031, voce 141) a grid's columns, "Name:type:width, ...", as an
     * index into g_colonne (0 = none), and how many empty rows it is born
     * with. ! AN INDEX AND NOT A POINTER: the undo and the designer's
     * clipboard copy Ctrl whole, and two copies of one malloc'd string would
     * be freed twice. The strings in g_colonne are never freed: a few bytes
     * per edit. No fixed length. */
    unsigned int colonne;
    int          righe;
} Ctrl;

static char       **g_colonne = 0;
static unsigned int g_colonne_n = 0, g_colonne_posti = 0;

static const char *colonne_di(const Ctrl *c)
{
    return (c->colonne && c->colonne <= g_colonne_n) ? g_colonne[c->colonne - 1] : "";
}

static int colonne_metti(Ctrl *c, const char *s)
{
    char  *n;
    size_t l = strlen(s);

    if (l == 0) { c->colonne = 0; return 1; }
    if (g_colonne_n == g_colonne_posti) {
        unsigned int posti = g_colonne_posti ? g_colonne_posti * 2 : 16;
        char **v = (char **)realloc(g_colonne, posti * sizeof(char *));

        if (!v) return 0;
        g_colonne = v;
        g_colonne_posti = posti;
    }
    n = (char *)malloc(l + 1);
    if (!n) return 0;
    memcpy(n, s, l + 1);
    g_colonne[g_colonne_n++] = n;
    c->colonne = g_colonne_n;
    return 1;
}

/* One column out of the spec: "Nome:testo:120". Returns where the next one
 * starts, 0 at the end. tipo is an EX_GRID_* value, larg 0 = the default. */
static const char *colonna_leggi(const char *s, char *titolo, unsigned int max, int *tipo, int *larg)
{
    char         t[16];
    unsigned int n = 0, k;

    while (*s == ' ' || *s == ',') s++;
    if (!*s) return 0;
    while (*s && *s != ':' && *s != ',' && n + 1 < max) titolo[n++] = *s++;
    while (n > 0 && titolo[n - 1] == ' ') n--;
    titolo[n] = '\0';
    *tipo = EX_GRID_TEXT;
    *larg = 0;
    if (*s == ':') {
        s++;
        for (k = 0; *s && *s != ':' && *s != ',' && k + 1 < sizeof(t); s++)
            if (*s != ' ') t[k++] = (char)((*s >= 'A' && *s <= 'Z') ? *s + 32 : *s);
        t[k] = '\0';
        if (!strcmp(t, "intero") || !strcmp(t, "int"))           *tipo = EX_GRID_INT;
        else if (!strcmp(t, "decimale") || !strcmp(t, "double")) *tipo = EX_GRID_DOUBLE;
        else if (!strcmp(t, "data") || !strcmp(t, "date"))       *tipo = EX_GRID_DATE;
        else if (!strcmp(t, "sino") || !strcmp(t, "bool"))       *tipo = EX_GRID_BOOL;
        if (*s == ':') { s++; *larg = atoi(s); while (*s && *s != ',') s++; }
    }
    while (*s && *s != ',') s++;
    return s;
}

static const char *const g_tipo_colonna[5] = { "testo", "intero", "decimale", "data", "sino" };
static const char *const g_tipo_colonna_c[5] = {
    "EX_GRID_TEXT", "EX_GRID_INT", "EX_GRID_DOUBLE", "EX_GRID_DATE", "EX_GRID_BOOL"
};

static Ctrl g_ctrl[CTRL_MAX];
static int  g_sel = -1;             /* il controllo scelto, -1 = nessuno */
static int  g_strum_sel = -1;       /* lo strumento armato, -1 = nessuno */
static int  g_ridim = -1;           /* quale maniglia si sta tirando, -1 = nessuna */

/* (debug/implementazione_EXIDE002, passo 2) THE CHOSEN SET, "working on more
 * parts at once". g_sel stays the FIRST - the reference, with full handles,
 * whose properties the panel shows; the others carry hollow handles. Every
 * place that sets g_sel alone still means "only him": scelti_norm() rebuilds
 * the set from g_sel before anything reads it, so the forty old places did
 * not have to change. One bit per control: CTRL_MAX is 64. */
static unsigned long long g_scelti = 0;
#define BIT(k)     (1ull << (k))
#define SCELTO(k)  ((g_scelti >> (k)) & 1ull)
typedef char ctrl_max_sta_in_64_bit[(CTRL_MAX <= 64) ? 1 : -1];

/* ! UNA FOTOGRAFIA PER TRASCINAMENTO, E SOLO SE QUALCOSA CAMBIA. Un
 * trascinamento manda decine di EXM_MOUSE_MOVE: fotografando a ognuno, i
 * sedici passi indietro se li mangerebbe tutti un movimento solo, e si
 * tornerebbe a mezzo pixel per volta. Fotografando invece all'inizio del
 * trascinamento, un clic che sceglie e basta lascerebbe un passo indietro che
 * non fa niente — e un Annulla che non fa niente e' peggio di non averlo.
 * Percio' si fotografa al PRIMO cambiamento vero, e questa bandiera se lo
 * ricorda per il resto del trascinamento. */
static int  g_tras_segnato = 0;

/* =============================================================================
 * LE MASCHERE — piu' di una, dal 3 settembre 2026
 *
 * ! I CONTROLLI RESTANO IN UN ELENCO SOLO, con dentro il numero della maschera
 * a cui appartengono. L'altra strada — un elenco di controlli dentro ogni
 * maschera — sembra piu' ordinata e costa di piu' in ogni punto che oggi
 * funziona: il nome libero, l'id libero e il giro che assicura gli handler
 * guardano TUTTI i controlli del programma, non quelli di una maschera, e con
 * gli elenchi annidati diventerebbero due cicli invece di uno. Un campo in
 * piu' e un `continue` dove si disegna: e' tutta la differenza.
 *
 * ! I NOMI RESTANO UNICI IN TUTTO IL PROGRAMMA, non dentro la maschera. Il
 * nome di un controllo diventa un `#define ID_...`, una variabile `h_...` e
 * un nome di funzione in finestra.h, che e' un file solo: due «Pulsante1» in
 * due maschere diverse sarebbero due definizioni con lo stesso nome. Non
 * serve controllarlo da nessuna parte proprio perche' id_libero() e il
 * generatore di nomi guardano gia' tutto l'elenco.
 *
 * ! LA MASCHERA 0 E' QUELLA PRINCIPALE E NON SI TOGLIE. E' l'unica che il
 * programma generato apre da solo (finestra_crea, che sta scritto dentro il
 * main di finestra.c da quando exide esiste): togliere quella vorrebbe dire
 * un programma senza finestre.
 * ============================================================================= */
#define FORM_MAX   8

typedef struct {
    int  usato;
    char nome[NOME_MAX];            /* diventa un nome di funzione: unico */
    char titolo[TESTO_MAX];         /* quel che si legge nella barra */
    int  w, h;
} Form;

static Form g_form[FORM_MAX];
static int  g_form_sel = 0;         /* quale si sta disegnando */

/* ! LA PRIMA TIENE I NOMI DI SEMPRE — `g_form`, `finestra_crea()`,
 * `finestra_proc()` — e le altre no. Non e' un'incoerenza: il finestra.c di
 * ogni progetto gia' scritto chiama `finestra_crea()` dal suo main, e quel
 * file exide non lo riscrive MAI. Cambiare quei tre nomi per simmetria
 * vorrebbe dire che ogni progetto fatto prima di oggi non compila piu'. */
static int form_e_principale(int f) { return f == 0; }

/* La maschera che si sta disegnando adesso. */
static Form *forma(void) { return &g_form[g_form_sel]; }

/* Il valore di partenza, uguale per la prima e per quelle aggiunte dopo. */
static void form_azzera(Form *F, const char *nome, const char *titolo)
{
    memset(F, 0, sizeof(*F));
    F->usato = 1;
    strncpy(F->nome, nome, NOME_MAX - 1);
    strncpy(F->titolo, titolo, TESTO_MAX - 1);
    F->w = 400;
    F->h = 260;
}

/* =============================================================================
 * ANNULLA — una fotografia del disegno prima di ogni modifica
 *
 * ! SI FOTOGRAFA TUTTO, non si registra COSA e' cambiato, ed e' una scelta
 * fatta guardando quante cose sono «una modifica»: mettere un controllo,
 * cancellarlo, spostarlo, ridimensionarlo, cambiargli una qualunque delle otto
 * proprieta', cambiare le quattro della maschera, aggiungere una maschera,
 * toglierne una che si porta via i suoi controlli. Un registro di comandi
 * vorrebbe dire scrivere l'operazione INVERSA di ognuna di quelle, e ognuna
 * puo' essere sbagliata in un modo suo — mentre «rimetti tutto com'era» non
 * puo' sbagliare: e' una copia.
 *
 * ! E IL DISEGNO E' PICCOLO ABBASTANZA PERCHE' SIA SENSATO. Un istante pesa
 * quanto l'elenco dei controlli piu' quello delle maschere, sedici istanti
 * stanno in un centinaio di kilobyte di memoria azzerata, e non finiscono nel
 * binario. Se un giorno i controlli diventassero migliaia questa scelta si
 * riguarderebbe; con sessantaquattro non c'e' niente da bilanciare.
 *
 * ! LA STORIA E' UN ANELLO, e cosi' il sedicesimo passo indietro non costa una
 * copia di tutto l'elenco per far posto: costa quanto il primo.
 *
 * ! E RIFAI E' LA STESSA COSA GUARDATA DALL'ALTRA PARTE, dal 4 settembre 2026.
 * Due pile invece di una: quel che si annulla non si butta, si mette
 * DALL'ALTRA PARTE. Annulla sposta un istante da «indietro» ad «avanti», Rifai
 * lo riporta di la': sono la stessa riga di codice con i due nomi scambiati, e
 * per questo la cattura e il ripristino stanno in due funzioni sole invece che
 * copiate in tre posti.
 *
 * ! UNA MODIFICA NUOVA BUTTA IL RAMO RIFATTO, e non e' una perdita: se dopo
 * tre passi indietro si disegna qualcosa, quel «avanti» e' un futuro che non
 * c'e' piu' — tenerlo vorrebbe dire un Rifai che riporta a un disegno nato da
 * un passato diverso da quello di adesso. Tutti i programmi fanno cosi', e la
 * ragione e' questa.
 * ============================================================================= */
#define ANNULLA_MAX  16

typedef struct {
    Ctrl ctrl[CTRL_MAX];
    Form form[FORM_MAX];
    int  form_sel;
    int  sel;
    unsigned long long scelti;      /* (EXIDE002) the chosen set */
} Istante;

static Istante g_indietro[ANNULLA_MAX];     /* si torna qui con Annulla */
static int     g_indietro_n = 0;
static Istante g_avanti[ANNULLA_MAX];       /* e si riparte da qui con Rifai */
static int     g_avanti_n = 0;

/* ! LA STORIA NON ATTRAVERSA I PROGETTI. Aprirne un altro e poi premere
 * Annulla rimetterebbe sulla maschera i controlli di quello di prima, con i
 * loro nomi e i loro id: un disegno che non e' mai esistito, salvato sopra
 * quello vero. Si azzera aprendo, creando e copiando — e vale per tutt'e due
 * le pile: anche un Rifai preso da un altro progetto sarebbe lo stesso danno. */
static void storia_azzera(void)
{
    g_indietro_n = 0;
    g_avanti_n   = 0;
}

/* Il disegno di adesso, dentro un istante; e un istante, di nuovo sul disegno.
 * Sono due funzioni perche' i posti che le usano sono tre — segna, annulla e
 * rifai — e tre copie della stessa memcpy sono tre copie da tenere d'accordo. */
static void istante_prendi(Istante *s)
{
    memcpy(s->ctrl, g_ctrl, sizeof(g_ctrl));
    memcpy(s->form, g_form, sizeof(g_form));
    s->form_sel = g_form_sel;
    s->sel      = g_sel;
    s->scelti   = g_scelti;
}

static void istante_rimetti(const Istante *s)
{
    memcpy(g_ctrl, s->ctrl, sizeof(g_ctrl));
    memcpy(g_form, s->form, sizeof(g_form));
    g_form_sel = s->form_sel;
    g_sel      = s->sel;
    g_scelti   = s->scelti;
}

/* ! LA PILA SCORRE QUANDO E' PIENA, invece di rifiutare l'istante nuovo: il
 * passo piu' vecchio e' quello che serve meno, e perdere il piu' RECENTE
 * vorrebbe dire un Annulla che non annulla l'ultima cosa fatta. Sedici
 * istanti da settemila byte sono centoventi kilobyte per pila: si scorre a
 * memoria, e a sedici passi indietro nessuno ci arriva per sbaglio. */
static void pila_metti(Istante *pila, int *n, const Istante *s)
{
    if (*n == ANNULLA_MAX) {
        memmove(&pila[0], &pila[1], (ANNULLA_MAX - 1) * sizeof(Istante));
        (*n)--;
    }
    pila[(*n)++] = *s;
}

/* Prima di ogni modifica: il presente va nella pila di dietro, e il ramo
 * rifatto — se c'era — smette di esistere. */
static void istante_segna(void)
{
    Istante s;

    istante_prendi(&s);
    pila_metti(g_indietro, &g_indietro_n, &s);
    g_avanti_n = 0;
}

/* Il progetto. */
static char g_prog_dir[PERC_MAX]  = "";     /* la directory del progetto */
static char g_prog_nome[NOME_MAX] = "";
static int  g_sporco = 0;                   /* c'e' qualcosa da salvare */

/* Le finestre e i controlli di exide. */
static ExWindow g_f, g_lst_prop, g_val, g_stato, g_menu;
static ExIcon   g_str_ic[32];        /* le icone degli strumenti, se ci sono */
static ExFont   g_font_nota;         /* la descrizione sotto gli strumenti */
static ExWindow g_cmb_form;       /* l'elenco a discesa delle maschere */

/* L'area della maschera dentro la finestra di exide. */
#define TELA_X   164
#define TELA_Y    46
/* ! THE CANVAS FOLLOWS THE WINDOW (30 September 2026): the windows of exide
 * can be resized, and the canvas takes what the tools on the left and the
 * properties on the right leave. 436x396 is its size at the start. */
static int g_tela_w = 436, g_tela_h = 396;
#define TELA_W   g_tela_w
#define TELA_H   g_tela_h

/* ! LA GRIGLIA E' DI QUATTRO PIXEL, e serve a una cosa sola: due controlli
 * messi «alla stessa altezza» ci stanno davvero. A mano si sbaglia di un
 * pixel, e un pixel di disallineamento si vede su una fila di pulsanti. */
#define GRIGLIA   4

/* La misura minima di un controllo, tirandolo col mouse o scrivendola nelle
 * proprieta': un numero solo, o le due strade si fermerebbero in due posti
 * diversi e chi scrive 4 nella casella otterrebbe quel che tirando non puo'. */
#define MISURA_MIN 8

static void dico(const char *s) { ex_set_text(g_stato, s); }

/* =============================================================================
 * LE LIBRERIE — quel che si collega insieme al progetto
 *
 * ! UNA LIBRERIA CONDIVISA SI COLLEGA COME .so, DAL 19 NOVEMBRE 2026 (voce
 * 105): exwin.so, exdlg.so, exhttp.so, exhtml.so ed exdom.so sono oggetti
 * condivisi ELF veri, e il programma li nomina (DT_NEEDED) accanto alla libc
 * /lib/ld-exos.so. Si prendono da /exwin/lib, o da /cdrom/exwin/lib partendo
 * dal CD. Prima si collegava lo «stub» di ognuna, poche righe che aprivano la
 * libreria alla prima chiamata; restano gli stub delle FACOLTATIVE (excss,
 * exjs), che la aprono con dlopen e sanno farne a meno.
 *
 * ! exwin C'E' SEMPRE E NON SI TOGLIE. Un programma disegnato con questo
 * ambiente e' fatto di finestre: senza il toolkit non si collega, e offrire di
 * levarlo sarebbe offrire di rompere il progetto.
 *
 * ! E GLI STUB STANNO SUL CD DEGLI STRUMENTI dal 3 settembre 2026: prima non
 * c'erano, e chi compilava dentro EX-OS poteva solo tirarsi dentro exwin.c
 * intero. Il percorso e' <radice degli strumenti>/include/<nome>_stub.c; dal
 * 19 novembre 2026 ci sono solo quelli di excss ed exjs.
 * ============================================================================= */
#define LIB_MAX      12
#define LIB_NOME_MAX 40

static struct {
    char nome[LIB_NOME_MAX];    /* come si legge nel pannello */
    char stub[PERC_MAX];        /* un .so di /exwin/lib, o lo stub da compilare */
    int  base;                  /* 1 = c'e' sempre */
    int  scelta;
} g_lib[LIB_MAX] = {
    { "exwin   finestre e controlli", "exwin.so",              1, 1 },
    { "exdlg   dialoghi (apri, salva)", "exdlg.so",              0, 0 },
    { "exhttp  rete e http",          "exhttp.so",             0, 0 },
    { "exhtml  albero HTML",          "exhtml.so",             0, 0 },
    { "excss   fogli di stile",       "include/excss_stub.c",  0, 0 },
    { "exjs    JavaScript",           "include/exjs_stub.c",   0, 0 },
    { "exdom   il ponte JS-pagina",   "exdom.so",              0, 0 },
};

static int g_lib_n = 7;

/* La radice dell'albero degli strumenti: da qui si ricava tutto il resto —
 * il compilatore, gli header, lo start.S, l'avvio della libc
 * (libexos_avvio.a). Un campo solo invece di sei, e i due casi veri sono due
 * valori. */
static char g_cc_radice[PERC_MAX] = "/cdrom/exos";

/* ! LE OPZIONI OBBLIGATORIE NON STANNO NELLA CASELLA, e c'e' un motivo preciso.
 * La casella e' un controllo "testo", e "testo" tiene al massimo 63 caratteri
 * (TESTO_LEN in exwin.c) — non i 160 del campo che la legge. La prima versione
 * ci aveva scritto settantadue caratteri: alla creazione ex_set_text li ha
 * TRONCATI a 63, tagliando "-fno-pie" a un "-" solitario in fondo alla riga.
 * Per gcc, un "-" da solo vuol dire «leggi da stdin» — ed e' la ragione vera
 * dietro «-E o -x richiesto quando l'ingresso e' lo standard input»: non
 * un'opzione sbagliata, un'opzione TAGLIATA A META'.
 *
 * ! E NON E' SOLO UN LIMITE DA RISPETTARE: e' anche giusto che siano fisse.
 * -ffreestanding, -fno-builtin, -nostdlib, -fno-pic, -fno-pie non sono un
 * gusto di chi compila — sono il patto con il caricatore ELF (vedi il perche'
 * in lib/programma.ld, il codice non scrivibile) e con l'assenza di una libc
 * ospite. Lasciarle in una casella modificabile vorrebbe dire poterle spegnere
 * per sbaglio scrivendoci sopra, e il sintomo sarebbe un binario che il
 * caricatore rifiuta — o peggio, uno col codice scrivibile.
 *
 * La casella resta per quel che e' davvero facoltativo: ottimizzazione,
 * avvisi, definizioni. Vuota va benissimo. */
/* ! THE CPU OF THE exide THAT RUNS (20 November 2026): a 64-bit exide wrote
 * -m32 too, and the 64-bit gcc of the tools CD built nothing */
#if defined(__x86_64__)
#define CC_CPU "-m64"
#else
#define CC_CPU "-m32"
#endif
#define CC_OBBLIGATORIE \
    CC_CPU " -ffreestanding -fno-builtin -nostdlib -fno-pic -fno-pie"
static char g_cc_opzioni[100] = "-O2 -Wall";
static char g_cc_nome[NOME_MAX] = "";

static int arrotonda(int v) { return (v + GRIGLIA / 2) / GRIGLIA * GRIGLIA; }

/* =============================================================================
 * DISEGNARE LA MASCHERA
 *
 * ! I CONTROLLI SI DISEGNANO, NON SI CREANO VIVI, ed e' la differenza fra un
 * disegnatore e un programma che si guarda. Un pulsante vero dentro la tela
 * risponderebbe al clic invece di farsi scegliere e trascinare, e un'area di
 * testo si mangerebbe i tasti. Qui sono rettangoli: somigliano a quel che
 * saranno, e ubbidiscono al disegnatore.
 *
 * ! E SOMIGLIANO, NON SONO IDENTICI. Un'anteprima fedele al pixel vorrebbe dire
 * riscrivere il disegno di ogni controllo una seconda volta, dentro exide, e
 * tenerla d'accordo con quella del toolkit per sempre. Quel che conta e' che si
 * riconoscano a colpo d'occhio e che la MISURA sia quella vera.
 * ============================================================================= */
/* L'icona di un controllo, aperta la prima volta che serve al DISEGNATORE.
 *
 * ! SI APRE UNA VOLTA SOLA ANCHE QUANDO NON C'E'. Un percorso sbagliato rende
 * 0, e senza questa memoria il disegnatore riproverebbe ad aprire quel file a
 * ogni ridisegno della maschera - cioe' a ogni movimento del mouse. */
static int icona_ctrl(const Ctrl *c)
{
    Ctrl *m = (Ctrl *)c;        /* la cache e' del controllo, non del disegno */

    if (!m->icona[0]) return 0;
    if (m->ic == 0) {
        m->ic = ex_icon_open(m->icona);
        if (m->ic == 0) return 0;   /* il percorso resta: si corregge a mano */
    }
    return 1;
}

/* A filled disc, one row at a time: the toolkit's own disco() is not
 * exported, and a radio needs nothing more. */
static void cerchio(int cx, int cy, int r, unsigned int col)
{
    int dy;

    for (dy = -r; dy <= r; dy++) {
        int dx = 0;
        while ((dx + 1) * (dx + 1) + dy * dy <= r * r) dx++;
        ex_fill_rect(g_f, cx - dx, cy + dy, 2 * dx + 1, 1, col);
    }
}

/* =============================================================================
 * IL PANNELLO DEGLI STRUMENTI (4 ottobre 2026, chiesto dall'utente)
 *
 * Era una lista di nomi. Adesso ogni riga ha la MINIATURA del controllo —
 * disegnata qui, com'e' fatto lui — e sotto l'elenco c'e' una frase che dice
 * che cos'e' quello scelto, o quello sotto il mouse. La prima riga e' il
 * PUNTATORE: e' lo stato in cui il mouse sceglie e sposta, e ci si torna da
 * soli dopo aver posato un controllo (vedi tela_clic).
 *
 * ! UN FILE /exwin/icon/strumenti/<classe>.ico VINCE SULLA MINIATURA, come
 * prima: chi ha messo le sue icone le ritrova.
 * ============================================================================= */
static void miniatura(int tipo, int x, int y)
{
    /* Un riquadro di 28 x 15, con (x, y) in alto a sinistra. */
    int i;

    switch (tipo) {
    case -1:                                    /* il puntatore: una freccia */
        for (i = 0; i < 10; i++) ex_fill_rect(g_f, x + 9, y + 1 + i, i * 7 / 10 + 1, 1, EX_BLACK);
        ex_fill_rect(g_f, x + 12, y + 10, 2, 4, EX_BLACK);
        break;
    case 0:                                     /* button */
        ex_fill_rect(g_f, x, y + 1, 28, 13, ex_tema_colore(EX_TC_FONDO));
        ex_draw_rect(g_f, x, y + 1, 28, 13, EX_BLACK);
        ex_draw_raised(g_f, x + 1, y + 2, 26, 11);
        ex_fill_rect(g_f, x + 8, y + 7, 12, 2, EX_BLACK);
        break;
    case 1:                                     /* label */
        ex_fill_rect(g_f, x + 2, y + 4, 10, 2, EX_BLACK);
        ex_fill_rect(g_f, x + 6, y + 4, 2, 9, EX_BLACK);
        ex_fill_rect(g_f, x + 15, y + 8, 8, 2, EX_BLACK);
        ex_fill_rect(g_f, x + 15, y + 11, 8, 2, EX_BLACK);
        break;
    case 2:                                     /* textbox */
        ex_fill_rect(g_f, x, y + 2, 28, 12, EX_WHITE);
        ex_draw_sunken(g_f, x, y + 2, 28, 12);
        ex_fill_rect(g_f, x + 4, y + 7, 8, 2, EX_BLACK);
        ex_fill_rect(g_f, x + 14, y + 4, 1, 8, EX_BLACK);
        break;
    case 3:                                     /* checkbox */
        ex_fill_rect(g_f, x + 2, y + 2, 11, 11, EX_WHITE);
        ex_draw_sunken(g_f, x + 2, y + 2, 11, 11);
        for (i = 0; i < 3; i++) ex_fill_rect(g_f, x + 4 + i, y + 7 + i, 1, 2, EX_BLACK);
        for (i = 0; i < 4; i++) ex_fill_rect(g_f, x + 7 + i, y + 8 - i, 1, 2, EX_BLACK);
        ex_fill_rect(g_f, x + 16, y + 7, 10, 2, EX_DARK_GRAY);
        break;
    case 4:                                     /* radio */
        cerchio(x + 7, y + 7, 5, EX_DARK_GRAY);
        cerchio(x + 7, y + 7, 4, EX_WHITE);
        cerchio(x + 7, y + 7, 2, EX_BLACK);
        ex_fill_rect(g_f, x + 16, y + 7, 10, 2, EX_DARK_GRAY);
        break;
    case 5:                                     /* frame */
        ex_draw_rect(g_f, x, y + 4, 28, 11, EX_DARK_GRAY);
        ex_fill_rect(g_f, x + 4, y + 3, 10, 3, ex_tema_colore(EX_TC_FONDO));
        ex_fill_rect(g_f, x + 5, y + 4, 8, 2, EX_BLACK);
        break;
    case 6:                                     /* separator */
        ex_fill_rect(g_f, x, y + 7, 28, 1, EX_DARK_GRAY);
        ex_fill_rect(g_f, x, y + 8, 28, 1, EX_WHITE);
        break;
    case 7:                                     /* header */
        ex_fill_rect(g_f, x, y + 2, 28, 11, EX_BLUE);
        ex_fill_rect(g_f, x + 3, y + 7, 12, 2, EX_WHITE);
        break;
    case 8:                                     /* list */
        ex_fill_rect(g_f, x, y, 28, 15, EX_WHITE);
        ex_draw_sunken(g_f, x, y, 28, 15);
        ex_fill_rect(g_f, x + 2, y + 2, 24, 4, EX_BLUE);
        ex_fill_rect(g_f, x + 3, y + 8, 14, 1, EX_BLACK);
        ex_fill_rect(g_f, x + 3, y + 11, 18, 1, EX_BLACK);
        break;
    case 9:                                     /* textarea */
    case 10:                                    /* codearea */
        ex_fill_rect(g_f, x, y, 28, 15, EX_WHITE);
        ex_draw_sunken(g_f, x, y, 28, 15);
        ex_fill_rect(g_f, x + 3, y + 3, 16, 1, tipo == 10 ? 0x002040C0 : EX_BLACK);
        ex_fill_rect(g_f, x + 3, y + 6, 20, 1, tipo == 10 ? 0x00208020 : EX_BLACK);
        ex_fill_rect(g_f, x + (tipo == 10 ? 6 : 3), y + 9, 12, 1, EX_BLACK);
        ex_fill_rect(g_f, x + 3, y + 12, 18, 1, tipo == 10 ? 0x00C04040 : EX_BLACK);
        break;
    case 11:                                    /* combo */
        ex_fill_rect(g_f, x, y + 2, 28, 12, EX_WHITE);
        ex_draw_sunken(g_f, x, y + 2, 28, 12);
        ex_fill_rect(g_f, x + 17, y + 3, 10, 10, ex_tema_colore(EX_TC_FONDO));
        ex_draw_raised(g_f, x + 17, y + 3, 10, 10);
        for (i = 0; i < 3; i++) ex_fill_rect(g_f, x + 20 + i, y + 7 + i, 5 - 2 * i, 1, EX_BLACK);
        break;
    case 12:                                    /* tab */
        ex_fill_rect(g_f, x, y + 12, 28, 1, EX_DARK_GRAY);
        ex_fill_rect(g_f, x + 1, y + 3, 12, 9, ex_tema_colore(EX_TC_FONDO));
        ex_draw_raised(g_f, x + 1, y + 3, 12, 10);
        ex_draw_rect(g_f, x + 14, y + 5, 11, 8, EX_DARK_GRAY);
        break;
    case 13:                                    /* scrollbar */
        ex_fill_rect(g_f, x + 10, y, 9, 15, EX_DARK_GRAY);
        ex_fill_rect(g_f, x + 10, y, 9, 4, ex_tema_colore(EX_TC_FONDO));
        ex_fill_rect(g_f, x + 10, y + 11, 9, 4, ex_tema_colore(EX_TC_FONDO));
        ex_fill_rect(g_f, x + 11, y + 6, 7, 3, ex_tema_colore(EX_TC_FONDO));
        break;
    case 15:                                    /* grid */
        ex_fill_rect(g_f, x, y, 28, 15, EX_WHITE);
        ex_draw_sunken(g_f, x, y, 28, 15);
        ex_fill_rect(g_f, x + 2, y + 2, 24, 3, ex_tema_colore(EX_TC_FONDO));
        ex_fill_rect(g_f, x + 2, y + 2, 4, 11, ex_tema_colore(EX_TC_FONDO));
        for (i = 0; i < 3; i++) ex_fill_rect(g_f, x + 2, y + 5 + i * 3, 24, 1, EX_DARK_GRAY);
        for (i = 0; i < 3; i++) ex_fill_rect(g_f, x + 6 + i * 7, y + 2, 1, 11, EX_DARK_GRAY);
        break;
    default:                                    /* image */
        ex_fill_rect(g_f, x + 2, y, 24, 15, 0x0090B8E0);
        ex_draw_rect(g_f, x + 2, y, 24, 15, EX_DARK_GRAY);
        cerchio(x + 20, y + 4, 2, 0x00F0D040);
        for (i = 0; i < 7; i++) ex_fill_rect(g_f, x + 10 - i, y + 7 + i, 2 * i + 1, 1, 0x00308040);
        break;
    }
}

static void disegna_strumenti(void)
{
    int r, y, n = STRUM_N + 1;
    int quale = g_str_sopra > -2 ? g_str_sopra : g_strum_sel;
    const char *dice = quale < 0 ? DICE_PUNTATORE : g_strum_dice[quale];
    int dy = STR_Y + 2 + n * STR_RIGA + 3;

    ex_fill_rect(g_f, STR_X, STR_Y, STR_W, g_str_h, EX_WHITE);
    ex_draw_sunken(g_f, STR_X, STR_Y, STR_W, g_str_h);
    ex_set_clip(g_f, STR_X + 2, STR_Y + 2, STR_W - 4, g_str_h - 4);

    for (r = 0; r < n; r++) {
        int tipo = r - 1, scelto = tipo == g_strum_sel;

        y = STR_Y + 2 + r * STR_RIGA;
        if (scelto) ex_fill_rect(g_f, STR_X + 2, y, STR_W - 4, STR_RIGA, EX_BLUE);
        else if (tipo == g_str_sopra)
            ex_fill_rect(g_f, STR_X + 2, y, STR_W - 4, STR_RIGA, 0x00DCE6F2);
        /* La miniatura sta su un quadratino grigio, come il controllo sulla
         * maschera: su una riga blu si leggerebbe male. */
        ex_fill_rect(g_f, STR_X + 4, y + 2, 32, STR_RIGA - 4, ex_tema_colore(EX_TC_FONDO));
        if (tipo >= 0 && g_str_ic[tipo])
            ex_icon_draw(g_f, g_str_ic[tipo], STR_X + 12, y + 2, 16, ex_tema_colore(EX_TC_FONDO));
        else
            miniatura(tipo, STR_X + 6, y + 3);
        ex_draw_text(g_f, STR_X + 41, y + 2, tipo < 0 ? "Puntatore" : g_strum[tipo].etichetta,
                     scelto ? EX_WHITE : EX_BLACK);
    }

    /* La frase, a capo sulle parole, in tre righe al massimo. */
    ex_fill_rect(g_f, STR_X + 4, dy - 2, STR_W - 8, 1, EX_DARK_GRAY);
    {
        char riga[64];
        const char *p = dice;
        int k;

        for (k = 0; k < 3 && *p; k++) {
            unsigned int l = 0, taglio = 0;

            while (p[l] && l + 1 < sizeof(riga)) {
                riga[l] = p[l]; riga[l + 1] = '\0';
                if (ex_text_width(g_font_nota, riga) > STR_W - 12) break;
                l++;
                if (p[l] == ' ' || p[l] == '\0') taglio = l;
            }
            if (!taglio) taglio = l;
            riga[taglio] = '\0';
            ex_draw_text_font(g_f, g_font_nota, STR_X + 6, dy + k * 13, riga, EX_BLACK);
            p += taglio;
            while (*p == ' ') p++;
        }
    }
    ex_set_clip(g_f, 0, 0, 0, 0);
}

/* La riga del pannello sotto (x, y): -1 il puntatore, 0.. uno strumento,
 * -2 se il punto e' fuori dall'elenco. */
static int strumento_a(int x, int y)
{
    int r;

    if (x < STR_X || x >= STR_X + STR_W || y < STR_Y + 2) return -2;
    r = (y - STR_Y - 2) / STR_RIGA;
    return r <= STRUM_N ? r - 1 : -2;
}

/* =============================================================================
 * NEL DISEGNATORE UN CONTROLLO NASCOSTO SI VEDE, o non lo si potrebbe piu'
 * scegliere per rimetterlo visibile. Porta un tratteggio: righe verticali per
 * «spento» (il velo che avra' nel programma), una griglia per «nascosto»
 * (nel programma non ci sara' proprio). Un colpo d'occhio alla maschera dice
 * chi nasce come.
 * ============================================================================= */
static void disegna_controllo_nudo(const Ctrl *c, int ox, int oy);

static void disegna_controllo(const Ctrl *c, int ox, int oy)
{
    int x = ox + c->x, y = oy + c->y, i;

    disegna_controllo_nudo(c, ox, oy);
    if (!c->nascosto && !c->spento) return;

    for (i = 2; i < c->w - 1; i += 4)
        ex_fill_rect(g_f, x + i, y + 1, 1, c->h - 2, ex_tema_colore(EX_TC_FONDO));
    if (c->nascosto) {
        for (i = 2; i < c->h - 1; i += 4)
            ex_fill_rect(g_f, x + 1, y + i, c->w - 2, 1, ex_tema_colore(EX_TC_FONDO));
        ex_draw_rect(g_f, x, y, c->w, c->h, EX_DARK_GRAY);
    }
}

static void disegna_controllo_nudo(const Ctrl *c, int ox, int oy)
{
    int x = ox + c->x, y = oy + c->y;
    const char *cl = g_strum[c->tipo].classe;

    if (strcmp(cl, "button") == 0) {
        int tx = x + 6;

        ex_fill_rect(g_f, x, y, c->w, c->h, ex_tema_colore(EX_TC_FONDO));
        ex_draw_rect(g_f, x, y, c->w, c->h, EX_BLACK);
        ex_draw_raised(g_f, x + 1, y + 1, c->w - 2, c->h - 2);

        /* ! L'ICONA SI VEDE NEL DISEGNATORE, o non si sta disegnando la
         * finestra che uscira'. E' il senso di un disegnatore visuale:
         * sceglierla e non vederla vorrebbe dire compilare per sapere com'e'
         * venuta. */
        if (icona_ctrl(c)) {
            int lato = c->h - 6 < 8 ? 8 : (c->h - 6 > 32 ? 32 : c->h - 6);

            ex_icon_draw(g_f, c->ic, x + 4, y + (c->h - lato) / 2,
                             (unsigned int)lato, ex_tema_colore(EX_TC_FONDO));
            tx = x + 4 + lato + 6;
        }

        ex_draw_text(g_f, tx, y + (c->h - 16) / 2, c->testo, EX_BLACK);
    } else if (strcmp(cl, "label") == 0) {
        if (icona_ctrl(c)) {
            int lato = c->h < 8 ? 8 : (c->h > 32 ? 32 : c->h);

            ex_icon_draw(g_f, c->ic, x, y, (unsigned int)lato, ex_tema_colore(EX_TC_FONDO));
            ex_draw_text(g_f, x + lato + 6, y, c->testo, EX_BLACK);
        } else {
            ex_draw_text(g_f, x, y, c->testo, EX_BLACK);
        }
    } else if (strcmp(cl, "image") == 0) {
        /* ! QUADRATA E CENTRATA, come la disegnera' il toolkit: un disegnatore
         * che la mostrasse allargata al riquadro mentirebbe sul risultato. E
         * senza icona si vede il riquadro tratteggiato — un'immagine vuota
         * sarebbe un buco invisibile, impossibile da scegliere col mouse. */
        int lato = c->w < c->h ? c->w : c->h;

        if (icona_ctrl(c) && lato > 0)
            ex_icon_draw(g_f, c->ic, x + (c->w - lato) / 2,
                             y + (c->h - lato) / 2,
                             (unsigned int)lato, ex_tema_colore(EX_TC_FONDO));
        else
            ex_draw_rect(g_f, x, y, c->w, c->h, EX_DARK_GRAY);
    } else if (strcmp(cl, "textbox") == 0 || strcmp(cl, "combo") == 0) {
        ex_fill_rect(g_f, x, y, c->w, c->h, EX_WHITE);
        ex_draw_sunken(g_f, x, y, c->w, c->h);
        ex_draw_text(g_f, x + 3, y + (c->h - 16) / 2, c->testo, EX_BLACK);
        if (strcmp(cl, "combo") == 0) {
            ex_fill_rect(g_f, x + c->w - 19, y + 2, 17, c->h - 4, ex_tema_colore(EX_TC_FONDO));
            ex_draw_raised(g_f, x + c->w - 19, y + 2, 17, c->h - 4);
        }
    } else if (strcmp(cl, "checkbox") == 0) {
        ex_fill_rect(g_f, x, y + (c->h - 13) / 2, 13, 13, EX_WHITE);
        ex_draw_sunken(g_f, x, y + (c->h - 13) / 2, 13, 13);
        ex_draw_text(g_f, x + 18, y + (c->h - 16) / 2, c->testo, EX_BLACK);
    } else if (strcmp(cl, "radio") == 0) {
        /* ! ROUND, as the toolkit draws it (@EXIDE-NOMI): the designer drew
         * the radio as a square, the same as the checkbox, so the two could
         * not be told apart on the form — and in the program they are not the
         * same thing. A dark disc, and a white one inside. */
        cerchio(x + 6, y + c->h / 2, 6, EX_DARK_GRAY);
        cerchio(x + 6, y + c->h / 2, 5, EX_WHITE);
        ex_draw_text(g_f, x + 18, y + (c->h - 16) / 2, c->testo, EX_BLACK);
    } else if (strcmp(cl, "frame") == 0) {
        ex_draw_sunken(g_f, x, y + 8, c->w, c->h - 8);
        ex_draw_raised(g_f, x + 1, y + 9, c->w - 2, c->h - 10);
        ex_fill_rect(g_f, x + 6, y + 8, (int)strlen(c->testo) * 8 + 6, 2, ex_tema_colore(EX_TC_FONDO));
        ex_draw_text(g_f, x + 9, y, c->testo, EX_BLACK);
    } else if (strcmp(cl, "separator") == 0) {
        ex_fill_rect(g_f, x, y, c->w, 1, EX_SHADOW);
        ex_fill_rect(g_f, x, y + 1, c->w, 1, EX_HIGHLIGHT);
    } else if (strcmp(cl, "header") == 0) {
        ex_fill_rect(g_f, x, y, c->w, c->h, EX_BLUE);
        ex_draw_raised(g_f, x, y, c->w, c->h);
        ex_draw_text(g_f, x + 6, y + (c->h - 16) / 2, c->testo, EX_WHITE);
    } else if (strcmp(cl, "scrollbar") == 0) {
        ex_fill_rect(g_f, x, y, c->w, c->h, EX_DARK_GRAY);
        ex_fill_rect(g_f, x, y, c->w, 16, ex_tema_colore(EX_TC_FONDO));
        ex_draw_raised(g_f, x, y, c->w, 16);
        ex_fill_rect(g_f, x, y + c->h - 16, c->w, 16, ex_tema_colore(EX_TC_FONDO));
        ex_draw_raised(g_f, x, y + c->h - 16, c->w, 16);
    } else if (strcmp(cl, "tab") == 0) {
        ex_fill_rect(g_f, x, y, c->w, c->h, ex_tema_colore(EX_TC_FONDO));
        ex_fill_rect(g_f, x, y + c->h - 1, c->w, 1, EX_SHADOW);
        ex_draw_raised(g_f, x, y, (int)strlen(c->testo) * 8 + 16, c->h);
        ex_draw_text(g_f, x + 8, y + 3, c->testo, EX_BLACK);
    } else if (strcmp(cl, "grid") == 0) {
        /* (0.031) the name above if there is one, headers with the column
         * titles, row numbers, and the lines: what the program will show */
        const char *sp = colonne_di(c);
        char        tit[48];
        int         tipo, larg, cx, ty = y, k, nr;
        unsigned int col = 0;

        ex_fill_rect(g_f, x, y, c->w, c->h, EX_WHITE);
        if (c->testo[0]) {
            ex_fill_rect(g_f, x, y, c->w, 20, ex_tema_colore(EX_TC_FONDO));
            ex_draw_text(g_f, x, y + 1, c->testo, EX_BLACK);
            ty += 20;
        }
        ex_draw_sunken(g_f, x, ty, c->w, y + c->h - ty);
        /* ! NO ex_set_clip HERE: the canvas has its own, and taking it away
         * would let the next controls spill out of the canvas. Cut by hand. */
        ex_fill_rect(g_f, x + 1, ty + 1, 26, 18, ex_tema_colore(EX_TC_FONDO));
        ex_draw_raised(g_f, x + 1, ty + 1, 26, 18);
        cx = x + 27;
        for (;;) {
            if (sp[0]) {
                sp = colonna_leggi(sp, tit, sizeof(tit), &tipo, &larg);
                if (!sp) break;
            } else {
                /* no columns yet: the letters, as the toolkit draws them */
                if (col > 25) break;
                tit[0] = (char)('A' + col); tit[1] = '\0';
                larg = 0;
            }
            if (cx >= x + c->w - 1) break;
            if (larg <= 0) larg = 80;
            {
                int vis = x + c->w - 1 - cx < larg ? x + c->w - 1 - cx : larg;

                ex_fill_rect(g_f, cx, ty + 1, vis, 18, ex_tema_colore(EX_TC_FONDO));
                ex_draw_raised(g_f, cx, ty + 1, vis, 18);
                if ((int)strlen(tit) * 8 <= vis - 2)
                    ex_draw_text(g_f, cx + (vis - (int)strlen(tit) * 8) / 2, ty + 2, tit, EX_BLACK);
                if (vis == larg)
                    ex_fill_rect(g_f, cx + larg - 1, ty + 19, 1, y + c->h - ty - 20, 0x00C8C8C8);
            }
            cx += larg;
            col++;
        }
        nr = c->righe > 0 ? c->righe : 3;
        for (k = 0; k < nr && ty + 19 + (k + 1) * 18 <= y + c->h - 1; k++) {
            char num[12];
            int  ry = ty + 19 + k * 18;

            ex_fill_rect(g_f, x + 1, ry, 26, 18, ex_tema_colore(EX_TC_FONDO));
            ex_draw_raised(g_f, x + 1, ry, 26, 18);
            sprintf(num, "%d", k + 1);
            ex_draw_text(g_f, x + 24 - (int)strlen(num) * 8, ry + 1, num, EX_BLACK);
            ex_fill_rect(g_f, x + 27, ry + 17, c->w - 28, 1, 0x00C8C8C8);
        }
    } else {
        /* lista, areatesto, areacodice: un buco bianco con dentro la prima riga */
        ex_fill_rect(g_f, x, y, c->w, c->h, EX_WHITE);
        ex_draw_sunken(g_f, x, y, c->w, c->h);
        ex_draw_text(g_f, x + 3, y + 2, c->testo, EX_BLACK);
    }
}

/* ! LE MANIGLIE DICONO «QUESTO E' SCELTO», e non un bordo colorato: un bordo si
 * confonde con quello del controllo, otto quadratini neri agli angoli e a meta'
 * lato no. E' la convenzione di ogni disegnatore mai scritto, e chi la vede sa
 * gia' cosa vuol dire. */
/* =============================================================================
 * LE OTTO MANIGLIE
 *
 * ! DOVE SONO LO DICE UNA FUNZIONE SOLA, e la usano sia il disegno che il
 * clic. Erano otto coppie di numeri scritte a mano in un posto solo finche'
 * servivano solo a disegnarle; adesso che si possono anche PRENDERE, tenerne
 * due copie vorrebbe dire che il giorno in cui una si sposta le maniglie si
 * disegnano dove non si possono afferrare — e il sintomo sarebbe «il mouse non
 * le prende», che non somiglia affatto a «i due elenchi non sono piu' uguali».
 *
 * ! IL LATO CHE SI DISEGNA E QUELLO CHE SI PRENDE NON SONO LO STESSO. Cinque
 * pixel sono giusti da vedere — piu' grandi coprirebbero il controllo — e sono
 * pochi da colpire col mouse. La presa e' 11, cioe' tre pixel di margine per
 * lato: si mira al quadratino e si prende comunque.
 * ============================================================================= */
#define MAN_LATO   5        /* il quadratino che si vede */
#define MAN_PRESA 11        /* quanto e' largo il bersaglio del mouse */

/* Per ogni maniglia: quale bordo muove, in orizzontale e in verticale.
 * -1 = quello di sinistra/sopra, 0 = nessuno (sta in mezzo), 1 = destra/sotto. */
static const int g_man_x[8] = { -1,  0,  1, -1,  1, -1,  0,  1 };
static const int g_man_y[8] = { -1, -1, -1,  0,  0,  1,  1,  1 };

/* Il centro della maniglia i, in coordinate della finestra di exide. */
static void maniglia_centro(const Ctrl *c, int i, int ox, int oy,
                            int *cx, int *cy)
{
    *cx = ox + c->x + (g_man_x[i] < 0 ? 0 : g_man_x[i] > 0 ? c->w : c->w / 2);
    *cy = oy + c->y + (g_man_y[i] < 0 ? 0 : g_man_y[i] > 0 ? c->h : c->h / 2);
}

/* The set follows g_sel and the form on the canvas; see g_scelti. */
static void scelti_norm(void)
{
    int i;

    if (g_sel < 0 || g_sel >= CTRL_MAX || !g_ctrl[g_sel].usato ||
        g_ctrl[g_sel].form != g_form_sel) {
        g_scelti = 0;
        return;
    }
    if (!SCELTO(g_sel)) g_scelti = BIT(g_sel);
    for (i = 0; i < CTRL_MAX; i++)
        if (SCELTO(i) && (!g_ctrl[i].usato || g_ctrl[i].form != g_form_sel))
            g_scelti &= ~BIT(i);
}

static int quanti_scelti(void)
{
    unsigned long long t;
    int n = 0;

    scelti_norm();
    for (t = g_scelti; t; t &= t - 1) n++;
    return n;
}

/* Full black on the first, hollow on the others of the set (as VB). */
static void disegna_maniglie(const Ctrl *c, int ox, int oy, int piena)
{
    int i, cx, cy;

    for (i = 0; i < 8; i++) {
        maniglia_centro(c, i, ox, oy, &cx, &cy);
        ex_fill_rect(g_f, cx - MAN_LATO / 2, cy - MAN_LATO / 2,
                  MAN_LATO, MAN_LATO, EX_BLACK);
        if (!piena)
            ex_fill_rect(g_f, cx - MAN_LATO / 2 + 1, cy - MAN_LATO / 2 + 1,
                         MAN_LATO - 2, MAN_LATO - 2, EX_WHITE);
    }
}

/* The rubber band, while it is pulled: corners in form coordinates. */
static int g_elastico = 0;
static int g_el_x1, g_el_y1, g_el_x2, g_el_y2;
static unsigned int g_el_mods;      /* Shift/Alt of the press that started it */

/* The canvas alone, without the tool panel: what a drag changes. */
static void disegna_tela_solo(void)
{
    int ox = TELA_X + 8, oy = TELA_Y + 8 + 20;      /* dentro il telaio finto */
    int i;

    /* Il ripiano su cui sta la maschera. */
    ex_fill_rect(g_f, TELA_X, TELA_Y, TELA_W, TELA_H, 0x00505050);
    ex_draw_sunken(g_f, TELA_X, TELA_Y, TELA_W, TELA_H);

    /* ! THE FORM STAYS ON THE CANVAS (30 September 2026): a form wider or
     * taller than the canvas - 500 wide on a canvas made narrow by resizing
     * the window - was drawn over the property list next to it. */
    ex_set_clip(g_f, TELA_X + 2, TELA_Y + 2, TELA_W - 4, TELA_H - 4);

    /* La maschera: telaio, barra del titolo, area del client. */
    ex_fill_rect(g_f, TELA_X + 6, TELA_Y + 6, forma()->w + 4, forma()->h + 24,
              ex_tema_colore(EX_TC_FONDO));
    ex_draw_raised(g_f, TELA_X + 6, TELA_Y + 6, forma()->w + 4, forma()->h + 24);
    ex_fill_rect(g_f, TELA_X + 8, TELA_Y + 8, forma()->w, 20, EX_BLUE);
    ex_draw_text(g_f, TELA_X + 13, TELA_Y + 10, forma()->titolo, EX_WHITE);
    ex_fill_rect(g_f, ox, oy, forma()->w, forma()->h, ex_tema_colore(EX_TC_FONDO));

    /* ! SI DISEGNA UNA MASCHERA PER VOLTA, e non e' un ripiego rispetto a
     * mostrarle tutte insieme dentro un contenitore MDI. Il ripiano e' 436x396
     * e una maschera nasce 400x260: due finestre di quella misura, li' dentro,
     * si coprirebbero quasi per intero e si passerebbe il tempo a spostarle per
     * vedere quella sotto. E si disegna una cosa sola per volta anche perche'
     * i controlli qui sono DISEGNATI, non vivi (vedi disegna_controllo): due
     * maschere insieme vorrebbero dire decidere a ogni clic in quale delle due
     * e' caduto, che e' lavoro in piu' per una cosa che non serve a chi
     * disegna — si lavora su una finestra per volta comunque. */
    for (i = 0; i < CTRL_MAX; i++)
        if (g_ctrl[i].usato && g_ctrl[i].form == g_form_sel)
            disegna_controllo(&g_ctrl[i], ox, oy);

    scelti_norm();
    for (i = 0; i < CTRL_MAX; i++)
        if (SCELTO(i) && i != g_sel) disegna_maniglie(&g_ctrl[i], ox, oy, 0);
    if (g_sel >= 0 && g_ctrl[g_sel].usato)
        disegna_maniglie(&g_ctrl[g_sel], ox, oy, 1);
    if (g_elastico) {
        int x1 = g_el_x1 < g_el_x2 ? g_el_x1 : g_el_x2;
        int y1 = g_el_y1 < g_el_y2 ? g_el_y1 : g_el_y2;
        int w  = (g_el_x1 < g_el_x2 ? g_el_x2 - g_el_x1 : g_el_x1 - g_el_x2) + 1;
        int h  = (g_el_y1 < g_el_y2 ? g_el_y2 - g_el_y1 : g_el_y1 - g_el_y2) + 1;

        ex_draw_rect(g_f, ox + x1, oy + y1, w, h, EX_BLACK);
        if (w > 2 && h > 2) ex_draw_rect(g_f, ox + x1 + 1, oy + y1 + 1, w - 2, h - 2, EX_WHITE);
    }
    ex_set_clip(g_f, 0, 0, 0, 0);
}

static void disegna_tela(void)
{
    disegna_strumenti();
    disegna_tela_solo();
}

static long proc(ExWindow f, unsigned int msg, unsigned int wp, long lp);

/* ! (debug/bug_EXIDE001) THE WHOLE MAIN WINDOW, THROUGH ITS PROC: background,
 * controls, tools, canvas, one ex_update. Every secondary window called
 * ex_default_proc(g_f, EXM_PAINT) on closing, which paints the grey over the
 * canvas and the tools and redraws only the controls: the designer stayed grey
 * until the mouse passed over it, sometimes forever. */
static void principale_ridisegna(void)
{
    if (g_f) proc(g_f, EXM_PAINT, 0, 0);
}

/* =============================================================================
 * LE PROPRIETA'
 *
 * ! SONO UNA LISTA E UNA CASELLA, e non una griglia: una griglia con le celle
 * modificabili sul posto e' un controllo che nel toolkit non c'e', e farlo
 * dentro exide vorrebbe dire un controllo che vive in un programma solo — lo
 * stesso difetto che ha tenuto il navigatore senza caselle di spunta per un
 * mese. Si sceglie la riga, si scrive nella casella, si preme Applica.
 * ============================================================================= */
/* ! «icona» E' L'OTTAVA PROPRIETA' E STA IN FONDO, dopo «evento»: le prime
 * sette le ha ogni controllo, questa la usano in due (pulsante ed etichetta).
 * Metterla in mezzo avrebbe spostato di una riga tutte le altre, e chi usa
 * exide le trova dove le ha sempre trovate. */
/* ! «visibile» E «attivo» (7 ottobre 2026, chiesti dall'utente) STANNO DOPO
 * L'ICONA, per la stessa ragione: le righe che c'erano restano dove sono. Le
 * hanno tutti i controlli, e valgono «si» finche' non si scrive «no». */
/* (0.031) «colonne» and «righe» at the end, for the grid only. */
#define PROP_N  14

static const char *const g_prop_nome[PROP_N] = {
    "nome", "testo", "x", "y", "larghezza", "altezza", "id", "evento", "icona",
    "visibile", "attivo", "sulmouse", "colonne", "righe"
};

static int e_griglia(int tipo) { return strcmp(g_strum[tipo].classe, "grid") == 0; }

/* «si», «no» e i loro parenti: 1, 0, o -1 se non e' nessuno dei due. */
static int si_o_no(const char *v)
{
    if (!strcmp(v, "si") || !strcmp(v, "SI") || !strcmp(v, "Si") || !strcmp(v, "1") ||
        !strcmp(v, "true") || !strcmp(v, "yes") || !strcmp(v, "vero")) return 1;
    if (!strcmp(v, "no") || !strcmp(v, "NO") || !strcmp(v, "No") || !strcmp(v, "0") ||
        !strcmp(v, "false") || !strcmp(v, "falso")) return 0;
    return -1;
}

/* Chi puo' avere un'icona. E' la stessa risposta del toolkit: la disegnano il
 * pulsante e l'etichetta (vedi CL_PULSANTE e CL_ETICHETTA in lib/exwin). */
static int prende_icona(int tipo)
{
    const char *cl = g_strum[tipo].classe;

    return strcmp(cl, "button") == 0 || strcmp(cl, "label") == 0 ||
           strcmp(cl, "image") == 0;
}

static void prop_valore(int k, char *out, unsigned int max)
{
    const Ctrl *c;

    out[0] = '\0';
    if (g_sel < 0 || !g_ctrl[g_sel].usato) return;
    c = &g_ctrl[g_sel];

    switch (k) {
    case 0: strncpy(out, c->nome, max - 1);  out[max - 1] = '\0'; break;
    case 1: strncpy(out, c->testo, max - 1); out[max - 1] = '\0'; break;
    case 2: sprintf(out, "%d", c->x); break;
    case 3: sprintf(out, "%d", c->y); break;
    case 4: sprintf(out, "%d", c->w); break;
    case 5: sprintf(out, "%d", c->h); break;
    case 6: sprintf(out, "%u", c->id); break;
    case 7: {
        const char *e = g_strum[c->tipo].evento[c->evento];

        strncpy(out, e ? e : "(nessuno)", max - 1);
        out[max - 1] = '\0';
        break;
    }
    case 8:
        if (!prende_icona(c->tipo)) {
            strncpy(out, "(non ne ha)", max - 1);
            out[max - 1] = '\0';
        } else if (c->icona[0]) {
            /* ! SI MOSTRA LA CODA DEL PERCORSO, non la testa: in una riga di
             * elenco ci stanno una quarantina di caratteri, e quel che
             * distingue due icone e' il NOME, che sta in fondo. */
            unsigned int l = (unsigned int)strlen(c->icona);
            const char  *t = c->icona;

            if (l > max - 1) t += l - (max - 1);
            strncpy(out, t, max - 1);
            out[max - 1] = '\0';
        } else {
            strncpy(out, "(nessuna)", max - 1);
            out[max - 1] = '\0';
        }
        break;
    case 9:  strcpy(out, c->nascosto ? "no" : "si"); break;
    case 10: strcpy(out, c->spento   ? "no" : "si"); break;
    case 11: strcpy(out, c->sulmouse ? "si" : "no"); break;
    case 12:
        if (!e_griglia(c->tipo)) strncpy(out, "(non ne ha)", max - 1);
        else if (c->colonne)     strncpy(out, colonne_di(c), max - 1);
        else                     strncpy(out, "(A, B, C...)", max - 1);
        out[max - 1] = '\0';
        break;
    case 13:
        if (!e_griglia(c->tipo)) { strncpy(out, "(non ne ha)", max - 1); out[max - 1] = '\0'; }
        else sprintf(out, "%d", c->righe);
        break;
    default: break;
    }
}

/* What goes into the value box: the whole of it. The list shows the start of
 * a long column spec; the box must hold all of it, or Applica would cut it. */
static const char *prop_valore_casella(int k)
{
    static char v[64];

    if (k == 12 && g_sel >= 0 && g_ctrl[g_sel].usato && e_griglia(g_ctrl[g_sel].tipo) &&
        g_ctrl[g_sel].colonne)
        return colonne_di(&g_ctrl[g_sel]);
    prop_valore(k, v, sizeof(v));
    return v;
}

/* Le proprieta' della MASCHERA, che si vedono quando non c'e' nessun controllo
 * scelto. Il nome c'e' da quando le maschere sono piu' d'una: e' quello che
 * diventa `opzioni_crea()` nel codice generato, quindi si deve poter cambiare. */
#define FPROP_N  4

static const char *const g_fprop_nome[FPROP_N] = {
    "nome", "titolo", "larghezza", "altezza"
};

static void fprop_valore(int k, char *out, unsigned int max)
{
    out[0] = '\0';
    switch (k) {
    case 0: strncpy(out, forma()->nome, max - 1);   out[max - 1] = '\0'; break;
    case 1: strncpy(out, forma()->titolo, max - 1); out[max - 1] = '\0'; break;
    case 2: sprintf(out, "%d", forma()->w); break;
    case 3: sprintf(out, "%d", forma()->h); break;
    default: break;
    }
}

static void val_segna(int k);                   /* Autoaggiorna: see below */
static int  profilo_perc(char *dst, unsigned int dim, const char *nome);

static void prop_mostra(void)
{
    int k;
    char riga[80], val[64];

    ex_list_clear(g_lst_prop);

    if (g_sel < 0 || !g_ctrl[g_sel].usato) {
        /* ! CON IL VALORE ACCANTO, come per i controlli. Prima qui c'erano i
         * soli nomi: si vedeva «larghezza» e bisognava sceglierla per sapere
         * quanto fosse, mentre due righe piu' in la' le proprieta' di un
         * pulsante si leggevano tutte insieme. */
        for (k = 0; k < FPROP_N; k++) {
            fprop_valore(k, val, sizeof(val));
            sprintf(riga, "%-10s %s", g_fprop_nome[k], val);
            ex_list_add(g_lst_prop, riga);
        }
        fprop_valore((int)ex_list_get_selected(g_lst_prop), val, sizeof(val));
        ex_set_text(g_val, val);
        val_segna((int)ex_list_get_selected(g_lst_prop));
        return;
    }

    for (k = 0; k < PROP_N; k++) {
        prop_valore(k, val, sizeof(val));
        sprintf(riga, "%-10s %s", g_prop_nome[k], val);
        ex_list_add(g_lst_prop, riga);
    }
    ex_set_text(g_val, prop_valore_casella((int)ex_list_get_selected(g_lst_prop)));
    val_segna((int)ex_list_get_selected(g_lst_prop));
}

/* ! IL NOME DI UN CONTROLLO DIVENTA UN NOME DI FUNZIONE, quindi non puo'
 * contenere quel che il C non ammette. Si ripulisce qui, una volta, invece di
 * scoprirlo al primo `Pulsante 1_Clic()` che non compila. */
static void nome_pulito(char *s)
{
    unsigned int i;

    for (i = 0; s[i]; i++) {
        char c = s[i];

        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_'))
            s[i] = '_';
    }
    if (s[0] >= '0' && s[0] <= '9') s[0] = '_';
}

/* Definita piu' avanti, con le altre operazioni sulle maschere: qui serve
 * perche' cambiare il nome dalla scheda deve aggiornare anche l'elenco. */
static void form_mostra(void);

/* ! IL NOME DI UN CONTROLLO E' UNA VARIABILE C (dal 3 ottobre 2026: prima
 * era h_<nome>, che lo teneva lontano da tutto). Una parola chiave o una
 * funzione della libreria come nome darebbe un programma che non compila, con
 * un errore che non dice perche'. Si rifiuta qui, dove si sceglie. */
/* La classe con cui un progetto di prima del 3 ottobre 2026 ha salvato il
 * controllo: il file .exi la scrive per nome, e allora era in italiano. */
static const char *classe_di_prima(int t)
{
    static const char *const ita[] = {
        "pulsante", "etichetta", "testo", "spunta", "radio", "riquadro",
        "separatore", "intestazione", "lista", "areatesto", "areacodice",
        "combo", "tab", "scorrimento", "immagine", "griglia"
    };
    return (t >= 0 && t < (int)(sizeof(ita) / sizeof(ita[0]))) ? ita[t] : "";
}

static int nome_riservato(const char *n)
{
    static const char *const riservati[] = {
        "auto", "break", "case", "char", "const", "continue", "default", "do",
        "double", "else", "enum", "extern", "float", "for", "goto", "if",
        "inline", "int", "long", "register", "restrict", "return", "short",
        "signed", "sizeof", "static", "struct", "switch", "typedef", "union",
        "unsigned", "void", "volatile", "while", "main", "exit", "free",
        "malloc", "calloc", "realloc", "printf", "sprintf", "open", "close",
        "read", "write", "time", "index", "abs", "strlen", "strcpy", "memcpy",
        "window", "m", "f", "msg", "wp", "lp", 0
    };
    int i;

    if (n[0] == '\0') return 1;
    if (strncmp(n, "ex_", 3) == 0 || strncmp(n, "EX", 2) == 0 ||
        strncmp(n, "ID_", 3) == 0) return 1;
    for (i = 0; riservati[i]; i++)
        if (strcmp(n, riservati[i]) == 0) return 1;
    return 0;
}

static void prop_applica_k(int k)
{
    Ctrl *c;
    const char *v = ex_get_text(g_val);
    int   n;

    if (g_sel < 0 || !g_ctrl[g_sel].usato) {
        /* Senza controllo scelto le proprieta' sono quelle della maschera. */
        switch (k) {
        case 0:
            /* ! IL NOME DELLA MASCHERA DIVENTA UN NOME DI FUNZIONE, come
             * quello di un controllo: stessa ripulitura, per la stessa
             * ragione. E due maschere non possono chiamarsi uguale, o il
             * generatore scriverebbe due volte la stessa funzione. */
            if (v[0] == '\0') { dico("il nome non puo' essere vuoto"); return; }
            {
                char nuovo[NOME_MAX];
                int  i;

                strncpy(nuovo, v, NOME_MAX - 1);
                nuovo[NOME_MAX - 1] = '\0';
                nome_pulito(nuovo);

                /* ! «window» (e «finestra», il nome di prima) SONO PRENOTATI
                 * DALLA PRINCIPALE. I suoi nomi generati sono window_create()
                 * e window_proc() (vedi form_crea_fn), con finestra_crea()
                 * come alias: una maschera secondaria chiamata cosi'
                 * genererebbe le stesse funzioni una seconda volta, e a
                 * fermarsi sarebbe il compilatore su un file che nessuno ha
                 * scritto a mano. */
                if (!form_e_principale(g_form_sel) &&
                    (strcmp(nuovo, "window") == 0 || strcmp(nuovo, "finestra") == 0)) {
                    dico("\"window\" e \"finestra\" sono della maschera principale");
                    return;
                }
                for (i = 0; i < FORM_MAX; i++)
                    if (i != g_form_sel && g_form[i].usato &&
                        strcmp(g_form[i].nome, nuovo) == 0) {
                        dico("c'e' gia' una maschera con questo nome");
                        return;
                    }
                istante_segna();    /* dopo i controlli: si cambia da qui */
                strcpy(forma()->nome, nuovo);
            }
            break;
        case 1:
            istante_segna();
            strncpy(forma()->titolo, v, TESTO_MAX - 1);
            forma()->titolo[TESTO_MAX - 1] = '\0';
            break;
        default:
            istante_segna();
            n = atoi(v);
            if (n < 80)   n = 80;
            if (n > 1000) n = 1000;
            if (k == 2) forma()->w = n; else forma()->h = n;
            break;
        }
        g_sporco = 1;
        form_mostra();
        prop_mostra();
        dico("maschera aggiornata");
        return;
    }

    c = &g_ctrl[g_sel];

    /* ! L'EVENTO SI GUARDA PRIMA DI TOCCARE QUALUNQUE COSA. Scriverne uno che
     * il controllo non ha non cambia niente, e prima di oggi diceva lo stesso
     * «proprieta' applicata» e segnava il disegno da salvare — adesso lo dice
     * e si ferma, cosi' non lascia nemmeno un passo indietro che non fa
     * niente. */
    if (k == 7) {
        int e;

        for (e = 0; e < EVENTI_MAX; e++)
            if ((g_strum[c->tipo].evento[e] &&
                 strcmp(g_strum[c->tipo].evento[e], v) == 0) ||
                (g_strum[c->tipo].evento_it[e] &&
                 strcmp(g_strum[c->tipo].evento_it[e], v) == 0))
                break;
        if (e == EVENTI_MAX) {
            dico("evento sconosciuto per questo controllo");
            return;
        }
        istante_segna();
        c->evento = e;
        g_sporco = 1;
        prop_mostra();
        dico("proprieta' applicata");
        return;
    }

    istante_segna();

    switch (k) {
    case 0: {
        char prova[NOME_MAX];

        strncpy(prova, v, NOME_MAX - 1);
        prova[NOME_MAX - 1] = '\0';
        nome_pulito(prova);
        if (nome_riservato(prova)) {
            dico("nome riservato (parola del C o funzione di libreria): scegline un altro");
            return;
        }
        strcpy(c->nome, prova);
        break;
    }
    case 1:
        strncpy(c->testo, v, TESTO_MAX - 1);
        c->testo[TESTO_MAX - 1] = '\0';
        break;
    case 2: c->x = atoi(v); break;
    case 3: c->y = atoi(v); break;
    case 4: c->w = atoi(v) < MISURA_MIN ? MISURA_MIN : atoi(v); break;
    case 5: c->h = atoi(v) < MISURA_MIN ? MISURA_MIN : atoi(v); break;
    case 6: c->id = (unsigned int)atoi(v); break;
    case 8:
        /* ! L'ICONA SI PUO' ANCHE BATTERE A MANO, e non solo scegliere col
         * dialogo (Strumenti > Icona del controllo...): un percorso si copia
         * da un'altra voce, e chi sa gia' dove sta il file non deve aprire una
         * finestra per dirlo. Vuoto = nessuna icona, che e' come si toglie. */
        if (!prende_icona(c->tipo)) { dico("questo controllo non ha un'icona"); break; }
        strncpy(c->icona, v, ICONA_MAX - 1);
        c->icona[ICONA_MAX - 1] = '\0';
        if (c->icona[0] == '(') c->icona[0] = '\0';   /* «(nessuna)» riapplicato */
        c->ic = 0;                  /* si riapre al prossimo disegno */
        break;
    case 9: case 10: case 11:
        n = si_o_no(v);
        if (n < 0) { dico("si scrive  si  oppure  no"); return; }
        if (k == 9) c->nascosto = !n;
        else if (k == 10) c->spento = !n;
        else c->sulmouse = n;
        break;
    case 12: {
        /* every column must read: a title, then testo, intero, decimale,
         * data or sino, then a width; "(A, B, C...)" applied again = none */
        const char *q = v;
        char        tit[64];
        int         tipo, larg, quante = 0;

        if (!e_griglia(c->tipo)) { dico("questo controllo non ha colonne"); return; }
        if (v[0] == '(') { c->colonne = 0; break; }
        while ((q = colonna_leggi(q, tit, sizeof(tit), &tipo, &larg)) != 0) {
            if (!tit[0]) { dico("ogni colonna vuole un titolo: Nome:testo:120, Pezzi:intero"); return; }
            quante++;
        }
        if (!colonne_metti(c, quante ? v : "")) { dico("memoria finita"); return; }
        break;
    }
    case 13:
        if (!e_griglia(c->tipo)) { dico("questo controllo non ha righe"); return; }
        c->righe = atoi(v) < 0 ? 0 : atoi(v);
        break;
    default: break;                 /* l'evento, k == 7, e' gia' passato sopra */
    }

    g_sporco = 1;
    prop_mostra();
    dico("proprieta' applicata");
}

static void prop_applica(void)
{
    prop_applica_k((int)ex_list_get_selected(g_lst_prop));
}

/* =============================================================================
 * AUTOAGGIORNA PROPRIETA (30 September 2026, asked by the user)
 *
 * With the setting on, leaving the value box applies what was written there,
 * without Applica: the Tab key, a click on the canvas, on another property.
 *
 * ! THE ROW IS THE ONE THE BOX WAS FILLED FOR, not the one chosen now. A click
 * on another property moves the list's choice BEFORE the program hears about
 * it — the toolkit does that when the button goes down — and applying to "the
 * chosen row" would write the value into the property just clicked. So the
 * row, the control, the form and the text are remembered when the box is
 * filled (val_segna), and only a text that changed is applied.
 *
 * The setting lives in $HOME/.app/exide/impostazioni.txt, next to ultima.txt.
 * ============================================================================= */
static int  g_auto_prop = 0;
static int  g_val_k = -1, g_val_sel = -1, g_val_form = -1;
static char g_val_testo[TESTO_MAX];

static void val_segna(int k)
{
    const char *t = ex_get_text(g_val);

    g_val_k = k;
    g_val_sel = g_sel;
    g_val_form = g_form_sel;
    strncpy(g_val_testo, t ? t : "", sizeof(g_val_testo) - 1);
    g_val_testo[sizeof(g_val_testo) - 1] = '\0';
}

/* Called for every message, BEFORE it is handled: see above. */
static void auto_controlla(void)
{
    static ExWindow prima = 0;
    ExWindow ora = ex_get_focus(g_f);

    if (g_auto_prop && prima == g_val && ora != g_val && g_val_k >= 0 &&
        g_sel == g_val_sel && g_form_sel == g_val_form) {
        const char *t = ex_get_text(g_val);

        if (t && strcmp(t, g_val_testo) != 0) {
            unsigned int scelta = ex_list_get_selected(g_lst_prop);

            prop_applica_k(g_val_k);            /* redraws the list at row 0 */
            ex_list_select(g_lst_prop, scelta);
        }
    }
    prima = ora;
}

static void impostazioni_leggi(void)
{
    char p[PERC_MAX], buf[128];
    int  fd, n;

    if (!profilo_perc(p, sizeof(p), "impostazioni.txt")) return;
    fd = open(p, O_RDONLY, 0);
    if (fd < 0) return;
    n = (int)read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0) return;
    buf[n] = '\0';
    if (strstr(buf, "autoaggiorna = 1")) g_auto_prop = 1;
}

static void impostazioni_scrivi(void)
{
    char p[PERC_MAX];
    const char *t = g_auto_prop ? "autoaggiorna = 1\n" : "autoaggiorna = 0\n";
    int  fd;

    if (!profilo_perc(p, sizeof(p), "impostazioni.txt")) return;
    fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    (void)write(fd, t, strlen(t));
    close(fd);
}

/* =============================================================================
 * LE ICONE DEL PANNELLO DEGLI STRUMENTI
 *
 * ! IL NOME DEL FILE E' LA CLASSE, e non una tabella scritta qui dentro:
 * /exwin/icon/strumenti/button.ico (o pulsante.ico) sta davanti alla voce «Pulsante»,
 * lista.ico davanti a «Lista». Cosi' aggiungere l'icona di uno strumento e'
 * mettere un file con il nome giusto — non ricompilare exide — ed e' la stessa
 * regola per cui applicazioni.txt nomina le icone per percorso invece di
 * portarsele dentro.
 *
 * ! E SE IL FILE NON C'E' NON SUCCEDE NIENTE: la voce resta testo, com'e'
 * sempre stata. Le icone degli strumenti le disegna chi disegna le icone, e il
 * pannello deve funzionare anche il giorno prima che esistano.
 *
 * ! SI GUARDA UNA VOLTA SOLA, all'avvio. Quindici strumenti vogliono quindici
 * tentativi di apertura: farli a ogni ridisegno della lista vorrebbe dire
 * quindici file aperti ogni volta che si sceglie una voce.
 * ============================================================================= */
static ExIcon icona_strumento(int tipo)
{
    static const char *const dove[] = {
        "/exwin/icon/strumenti/",
        "/cdrom/exwin/icon/strumenti/"
    };
    /* Il nome della classe in inglese, poi quello di prima del 3 ottobre
     * 2026: le icone gia' messe come pulsante.ico continuano a valere. */
    const char *nomi[2];
    char p[PERC_MAX];
    int  d, k;

    nomi[0] = g_strum[tipo].classe;
    nomi[1] = classe_di_prima(tipo);
    for (k = 0; k < 2; k++)
        for (d = 0; d < 2; d++) {
            ExIcon ic;

            if (snprintf(p, sizeof(p), "%s%s.ico", dove[d], nomi[k]) >= (int)sizeof(p))
                continue;
            ic = ex_icon_open(p);
            if (ic) return ic;
        }
    return 0;
}

/* =============================================================================
 * L'ICONA DI UN CONTROLLO
 *
 * ! SI SCEGLIE COL DIALOGO DEI FILE, che e' quello che sa gia' sfogliare — e
 * dal 22 settembre 2026 ha anche «Nuova cartella». Chiedere il percorso a mano
 * in una casella vorrebbe dire ricordarselo, e le icone stanno in una
 * directory che nessuno visita mai (/exwin/icon).
 *
 * ! E SI PARTE DA DOVE STANNO LE ICONE DI SISTEMA. Un dialogo che si apre
 * sulla radice fa fare tre clic prima di vedere un file utile; e se quella
 * directory non c'e' (avviando da un supporto senza il componente /exwin) si
 * parte dalla radice, invece di aprire un dialogo su un posto che non esiste.
 * ============================================================================= */
static void icona_scegli(void)
{
    char p[PERC_MAX];
    Ctrl *c;
    int   fd;

    if (g_sel < 0 || !g_ctrl[g_sel].usato) { dico("scegli prima un controllo"); return; }
    c = &g_ctrl[g_sel];

    if (!prende_icona(c->tipo)) {
        dico("l'icona la mostrano il pulsante e l'etichetta");
        return;
    }

    if (c->icona[0]) {
        strncpy(p, c->icona, PERC_MAX - 1);
        p[PERC_MAX - 1] = '\0';
    } else {
        strcpy(p, "/exwin/icon/baseapp/");
        fd = open("/exwin/icon/baseapp", O_RDONLY, 0);
        if (fd < 0) strcpy(p, "/");
        else        close(fd);
    }

    if (!ex_dlg_apri(p, sizeof(p))) return;

    if (strlen(p) >= ICONA_MAX) {
        dico("il percorso dell'icona e' troppo lungo");
        return;
    }

    istante_segna();
    strcpy(c->icona, p);
    c->ic = 0;                      /* si riapre al prossimo disegno */
    g_sporco = 1;

    /* ! SI GUARDA SUBITO SE SI APRE, e lo si dice. Un'icona che il
     * decodificatore non capisce resterebbe un buco nel disegnatore, e chi la
     * ha scelta penserebbe di aver sbagliato percorso. */
    if (!icona_ctrl(c)) dico("scelta, ma non riesco ad aprirla: e' un'icona?");
    else                dico("icona scelta");

    prop_mostra();
    form_mostra();
}

/* =============================================================================
 * METTERE, SCEGLIERE, SPOSTARE
 * ============================================================================= */
static int ctrl_in(int x, int y)
{
    int ox = TELA_X + 8, oy = TELA_Y + 28;
    int i;

    /* All'indietro: chi e' stato messo dopo sta sopra, come nel toolkit. */
    for (i = CTRL_MAX - 1; i >= 0; i--) {
        Ctrl *c = &g_ctrl[i];

        if (!c->usato || c->form != g_form_sel) continue;
        if (x >= ox + c->x && x < ox + c->x + c->w &&
            y >= oy + c->y && y < oy + c->y + c->h)
            return i;
    }
    return -1;
}

/* Quale maniglia del controllo SCELTO sta sotto (x,y), o -1. */
static int maniglia_in(int x, int y)
{
    int ox = TELA_X + 8, oy = TELA_Y + 28;
    int i, cx, cy;

    if (g_sel < 0 || !g_ctrl[g_sel].usato) return -1;

    for (i = 0; i < 8; i++) {
        maniglia_centro(&g_ctrl[g_sel], i, ox, oy, &cx, &cy);
        if (x >= cx - MAN_PRESA / 2 && x <= cx + MAN_PRESA / 2 &&
            y >= cy - MAN_PRESA / 2 && y <= cy + MAN_PRESA / 2)
            return i;
    }
    return -1;
}

/* -----------------------------------------------------------------------------
 * ! SI TIRA IL BORDO CHE LA MANIGLIA RAPPRESENTA, E GLI ALTRI RESTANO DOVE
 * SONO. E' tutta la differenza fra ridimensionare e spostare: tirando la
 * maniglia di sinistra cambiano `x` E `larghezza` insieme, perche' il bordo
 * DESTRO non si deve muovere. Cambiando la sola larghezza il controllo
 * scivolerebbe a destra mentre lo si tira a sinistra.
 *
 * ! E I LIMITI SI APPLICANO AL BORDO CHE SI MUOVE, non alla misura. Se la
 * misura minima si facesse rispettare accorciando «da destra» mentre si tira
 * il bordo sinistro, il controllo si metterebbe a scappare appena arrivato al
 * minimo. Qui il bordo tirato si ferma e l'altro non si muove mai.
 * --------------------------------------------------------------------------- */
static void ridimensiona(int mx, int my)
{
    int   ox = TELA_X + 8, oy = TELA_Y + 28;
    Ctrl *c = &g_ctrl[g_sel];
    int   sx = c->x, sy = c->y;                 /* i bordi: sinistro e alto */
    int   dx = c->x + c->w, dy = c->y + c->h;   /* destro e basso */
    int   px = arrotonda(mx - ox), py = arrotonda(my - oy);

    if (g_man_x[g_ridim] < 0) sx = px;
    if (g_man_x[g_ridim] > 0) dx = px;
    if (g_man_y[g_ridim] < 0) sy = py;
    if (g_man_y[g_ridim] > 0) dy = py;

    /* Dentro la maschera. */
    if (sx < 0) sx = 0;
    if (sy < 0) sy = 0;
    if (dx > forma()->w) dx = forma()->w;
    if (dy > forma()->h) dy = forma()->h;

    /* E mai piu' piccolo del minimo: si ferma il bordo che si sta tirando. */
    if (dx - sx < MISURA_MIN) {
        if (g_man_x[g_ridim] < 0) sx = dx - MISURA_MIN;
        else                      dx = sx + MISURA_MIN;
    }
    if (dy - sy < MISURA_MIN) {
        if (g_man_y[g_ridim] < 0) sy = dy - MISURA_MIN;
        else                      dy = sy + MISURA_MIN;
    }

    if (sx == c->x && sy == c->y && dx == c->x + c->w && dy == c->y + c->h)
        return;                                 /* niente e' cambiato */

    if (!g_tras_segnato) { istante_segna(); g_tras_segnato = 1; }

    c->x = sx;
    c->y = sy;
    c->w = dx - sx;
    c->h = dy - sy;
    g_sporco = 1;

    {
        char t[64];

        sprintf(t, "%s: %d x %d", c->nome, c->w, c->h);
        dico(t);
    }
    prop_mostra();
    disegna_tela();
    ex_update(g_f);
}

static unsigned int id_libero(void)
{
    unsigned int id = 1001;
    int i, scontro = 1;

    while (scontro) {
        scontro = 0;
        for (i = 0; i < CTRL_MAX; i++)
            if (g_ctrl[i].usato && g_ctrl[i].id == id) { id++; scontro = 1; break; }
    }
    return id;
}

/* Il primo nome libero per quel tipo: prefisso piu' il primo numero non preso.
 * `escluso` e' il posto che si sta riempiendo, che non deve confrontarsi con
 * se stesso.
 *
 * ! I NOMI SI GUARDANO IN TUTTO IL PROGETTO, non nella maschera: finiscono in
 * finestra.h, che e' un file solo. E' anche la ragione per cui incollare non
 * puo' tenere il nome dell'originale. */
static void nome_libero(int tipo, int escluso, char *out)
{
    int n = 1;

    for (;;) {
        int k, preso = 0;

        sprintf(out, "%s%d", g_strum[tipo].prefisso, n);
        for (k = 0; k < CTRL_MAX; k++)
            if (k != escluso && g_ctrl[k].usato &&
                strcmp(g_ctrl[k].nome, out) == 0) { preso = 1; break; }
        if (!preso) return;
        n++;
    }
}

static int aggiungi(int tipo, int x, int y)
{
    int i;
    Ctrl *c;

    for (i = 0; i < CTRL_MAX; i++) if (!g_ctrl[i].usato) break;
    if (i == CTRL_MAX) { dico("non c'e' posto per un altro controllo"); return -1; }

    /* Dopo il controllo del posto: se non se ne aggiunge nessuno non c'e'
     * niente da annullare, e un passo indietro che non fa niente e' peggio di
     * non averlo. */
    istante_segna();

    c = &g_ctrl[i];
    memset(c, 0, sizeof(*c));
    c->usato = 1;
    c->tipo  = tipo;
    c->form  = g_form_sel;          /* nasce nella maschera che si sta disegnando */
    c->x = arrotonda(x);
    c->y = arrotonda(y);
    c->w = g_strum[tipo].w;
    c->h = g_strum[tipo].h;
    c->id = id_libero();
    c->evento = 0;

    nome_libero(tipo, i, c->nome);
    strncpy(c->testo, c->nome, TESTO_MAX - 1);
    c->testo[TESTO_MAX - 1] = '\0';

    g_sporco = 1;
    return i;
}

/* =============================================================================
 * GLI APPUNTI DEL DISEGNO — un controllo, non del testo
 *
 * ! NON SONO GLI APPUNTI DI SISTEMA, e non e' una svista. Quelli
 * (`ex_clipboard_set`) portano TESTO, e sono gia' usati dagli editor per
 * copiare pezzi di sorgente fra una finestra e l'altra. Qui si copia un
 * controllo: tipo, misura, testo, evento. Infilarlo negli appunti di sistema
 * vorrebbe dire inventarsi un formato testuale per un rettangolo, e farlo
 * leggere a chiunque altro ci scriva dentro nel frattempo.
 *
 * ! IL NOME E L'ID NON SI COPIANO, SI RIFANNO. Sono unici in tutto il
 * progetto perche' diventano `ID_...`, `h_...` e un nome di funzione dentro
 * finestra.h, che e' un file solo: due «Pulsante1» sarebbero due definizioni
 * con lo stesso nome. Incollare da' quindi il primo nome libero, come se il
 * controllo fosse appena nato.
 *
 * ! E IL CODICE NON SI COPIA AFFATTO. L'handler dell'originale —
 * `Pulsante1_Clic()` in finestra.c — resta dell'originale; la copia si chiama
 * altrimenti e avra' il suo, vuoto, al primo doppio clic. Copiare anche il
 * corpo vorrebbe dire che exide scrive dentro finestra.c cose che non ha
 * scritto nessuno, ed e' l'unica regola che questo programma non rompe mai.
 *
 * ! GLI APPUNTI ATTRAVERSANO I PROGETTI, al contrario della storia di Annulla.
 * La differenza e' che qui non si rimette in piedi un passato: si crea un
 * controllo NUOVO, col suo nome e il suo id, in un disegno che lo accetta
 * com'e' — copiare un pulsante da un progetto all'altro e' utile e non
 * ricostruisce niente che non sia mai esistito.
 * ============================================================================= */
/* (EXIDE002) the clipboard holds the whole set, the first one first */
static Ctrl g_app[CTRL_MAX];        /* i controlli copiati */
static int  g_app_pieno = 0;        /* quanti */
static int  g_app_form  = -1;       /* da quale maschera venivano */

static void ctrl_copia(void)
{
    int i;

    if (g_sel < 0 || !g_ctrl[g_sel].usato) { dico("non c'e' niente di scelto"); return; }

    scelti_norm();
    g_app[0]    = g_ctrl[g_sel];
    g_app_pieno = 1;
    for (i = 0; i < CTRL_MAX; i++)
        if (SCELTO(i) && i != g_sel) g_app[g_app_pieno++] = g_ctrl[i];
    g_app_form  = g_form_sel;
    if (g_app_pieno > 1) {
        char t[80];

        sprintf(t, "copiati %d controlli: Incolla li mette nella maschera che si sta disegnando",
                g_app_pieno);
        dico(t);
    } else
        dico("copiato: Incolla lo mette nella maschera che si sta disegnando");
}

static void ctrl_incolla(void)
{
    int   i, k, liberi = 0, primo = -1;
    Ctrl *c = 0;

    if (!g_app_pieno) { dico("gli appunti del disegno sono vuoti"); return; }

    for (i = 0; i < CTRL_MAX; i++) if (!g_ctrl[i].usato) liberi++;
    if (liberi < g_app_pieno) { dico("non c'e' posto per altri controlli"); return; }

    istante_segna();
    g_scelti = 0;

    for (k = 0; k < g_app_pieno; k++) {
    for (i = 0; i < CTRL_MAX; i++) if (!g_ctrl[i].usato) break;

    c = &g_ctrl[i];
    *c = g_app[k];
    c->form = g_form_sel;           /* si incolla SEMPRE dove si sta disegnando */
    c->id   = id_libero();
    nome_libero(c->tipo, i, c->nome);

    /* ! NELLA STESSA MASCHERA SI SCOSTA, IN UN'ALTRA NO. Incollando dove il
     * controllo era gia', metterlo esattamente sopra l'originale lo
     * nasconderebbe: si vedrebbe un controllo e ce ne sarebbero due, e il
     * clic prenderebbe sempre quello di sopra. Incollando in un'ALTRA
     * maschera si tiene la posizione, perche' li' quel posto e' libero ed e'
     * esattamente cio' che serve per spostare un controllo da una finestra
     * all'altra: taglia, cambia maschera, incolla. */
    if (g_app_form == g_form_sel) {
        c->x += GRIGLIA * 2;
        c->y += GRIGLIA * 2;
    }
    if (c->x + c->w > forma()->w) c->x = forma()->w - c->w;
    if (c->y + c->h > forma()->h) c->y = forma()->h - c->h;
    if (c->x < 0) c->x = 0;
    if (c->y < 0) c->y = 0;

    g_scelti |= BIT(i);
    if (primo < 0) primo = i;
    }

    g_sel    = primo;
    g_sporco = 1;
    prop_mostra();
    disegna_tela();
    ex_update(g_f);

    {
        char t[80];

        if (g_app_pieno > 1)
            sprintf(t, "incollati %d controlli (gli handler sono loro, e nascono vuoti)", g_app_pieno);
        else
            sprintf(t, "incollato come %s (l'handler e' suo, e nasce vuoto)", c->nome);
        dico(t);
    }
}

/* =============================================================================
 * LE MASCHERE — aggiungerne una, sceglierla, toglierla
 * ============================================================================= */
static void form_mostra(void)
{
    char riga[NOME_MAX + TESTO_MAX + 8];
    int  i, quale = 0, n = 0;

    if (g_cmb_form == 0) return;    /* si chiama anche prima che esista */

    ex_items_clear(g_cmb_form);
    for (i = 0; i < FORM_MAX; i++) {
        if (!g_form[i].usato) continue;
        /* Il nome e' quello che conta nel codice generato; il titolo e' quello
         * che si legge a schermo. Qui servono tutti e due: si sceglie col
         * primo e ci si riconosce col secondo. */
        sprintf(riga, "%s - %s", g_form[i].nome, g_form[i].titolo);
        ex_item_add(g_cmb_form, riga);
        if (i == g_form_sel) quale = n;
        n++;
    }
    ex_item_select(g_cmb_form, (unsigned int)quale);
}

/* Dalla riga scelta nell'elenco alla maschera: non coincidono appena se ne
 * toglie una di mezzo, perche' l'elenco salta i buchi e l'indice no. */
static int form_da_riga(int riga)
{
    int i, n = 0;

    for (i = 0; i < FORM_MAX; i++) {
        if (!g_form[i].usato) continue;
        if (n == riga) return i;
        n++;
    }
    return 0;
}

static void form_scegli(int quale)
{
    if (quale < 0 || quale >= FORM_MAX || !g_form[quale].usato) return;

    g_form_sel = quale;
    g_sel = -1;                     /* la scelta non attraversa le maschere */
    form_mostra();
    prop_mostra();
    disegna_tela();
    ex_update(g_f);
    dico(g_form[quale].titolo);
}

static void form_nuova(void)
{
    char nome[NOME_MAX], titolo[TESTO_MAX];
    int  i, k, n;

    for (i = 0; i < FORM_MAX; i++) if (!g_form[i].usato) break;
    if (i == FORM_MAX) { dico("non c'e' posto per un'altra maschera"); return; }

    istante_segna();

    /* Il nome: «finestra2», «finestra3»... il primo numero libero. */
    for (n = 2; ; n++) {
        int preso = 0;

        sprintf(nome, "finestra%d", n);
        for (k = 0; k < FORM_MAX; k++)
            if (g_form[k].usato && strcmp(g_form[k].nome, nome) == 0)
                { preso = 1; break; }
        if (!preso) break;
    }
    sprintf(titolo, "Finestra %d", n);

    form_azzera(&g_form[i], nome, titolo);
    g_sporco = 1;
    form_scegli(i);
    dico("maschera nuova: si apre dal codice con <nome>_create()");
}

static void form_togli(void)
{
    int i, quanti = 0;

    /* ! LA PRINCIPALE NON SI TOGLIE: e' quella che il programma apre da solo. */
    if (form_e_principale(g_form_sel)) {
        dico("la maschera principale non si toglie");
        return;
    }

    for (i = 0; i < CTRL_MAX; i++)
        if (g_ctrl[i].usato && g_ctrl[i].form == g_form_sel) quanti++;

    /* ! SI CHIEDE, PERCHE' PORTA VIA ANCHE I CONTROLLI. Cancellare un
     * controllo per sbaglio costa un controllo; cancellare una maschera ne
     * costa dieci, e finche' non c'e' Annulla non si torna indietro. Il
     * codice scritto a mano nei suoi handler resta comunque in finestra.c —
     * exide non cancella mai quello. */
    {
        char avviso[160];

        sprintf(avviso, "Togliere la maschera \"%s\" e i %d controlli che ci "
                        "stanno dentro?\n\nGli handler gia' scritti in "
                        "finestra.c restano dove sono.",
                g_form[g_form_sel].titolo, quanti);
        if (!ex_dlg_conferma("Togliere la maschera", avviso, "Togli", "Lascia"))
            return;
    }

    istante_segna();                /* dopo il «si'»: annullare un no non serve */

    for (i = 0; i < CTRL_MAX; i++)
        if (g_ctrl[i].usato && g_ctrl[i].form == g_form_sel)
            g_ctrl[i].usato = 0;

    g_form[g_form_sel].usato = 0;
    g_sporco = 1;
    form_scegli(0);
    dico("maschera tolta");
}

/* ! ANNULLA E RIFAI SONO LA STESSA FUNZIONE CON LE DUE PILE SCAMBIATE, e
 * tenerle davvero cosi' — una che chiama l'altra con i parametri girati —
 * costa meno di due funzioni gemelle: il giorno che si aggiunge un campo al
 * disegno, il posto in cui ricordarsene e' uno.
 *
 * `da` e' la pila da cui si prende il passo, `verso` quella in cui va a finire
 * il presente. Rende 0 se quella pila e' vuota. */
static int passo(Istante *da, int *da_n, Istante *verso, int *verso_n)
{
    Istante ora;

    if (*da_n == 0) return 0;

    istante_prendi(&ora);                       /* il presente diventa il futuro */
    pila_metti(verso, verso_n, &ora);

    istante_rimetti(&da[--(*da_n)]);

    /* ! RESTA SPORCO ANCHE TORNANDO INDIETRO, e non e' una dimenticanza:
     * l'unica cosa che si sa e' che il disegno in memoria non e' piu' quello
     * scritto su disco. Contare i passi per accorgersi di essere tornati
     * esattamente al punto salvato vorrebbe dire tenere anche il numero del
     * salvataggio, per risparmiare a chi esce una domanda a cui puo'
     * rispondere «no». */
    g_sporco = 1;

    /* ! IL RITORNO PUO' RIPORTARE UNA MASCHERA CHE NON C'E' PIU'. Se si e'
     * annullato mentre si guardava una maschera tolta e poi rimessa, l'indice
     * torna valido da solo perche' arriva dalla fotografia; se pero' punta a
     * un posto vuoto — non dovrebbe mai, ma il disegno viene anche da un file
     * scritto da qualcun altro — si torna sulla principale invece di
     * disegnare una maschera che non esiste. */
    if (g_form_sel < 0 || g_form_sel >= FORM_MAX || !g_form[g_form_sel].usato)
        g_form_sel = 0;

    form_mostra();
    prop_mostra();
    disegna_tela();
    ex_update(g_f);
    return 1;
}

static void annulla(void)
{
    char t[80];

    if (!passo(g_indietro, &g_indietro_n, g_avanti, &g_avanti_n)) {
        dico("non c'e' niente da annullare");
        return;
    }
    sprintf(t, "annullato (indietro %d, avanti %d)", g_indietro_n, g_avanti_n);
    dico(t);
}

static void rifai(void)
{
    char t[80];

    if (!passo(g_avanti, &g_avanti_n, g_indietro, &g_indietro_n)) {
        dico("non c'e' niente da rifare");
        return;
    }
    sprintf(t, "rifatto (indietro %d, avanti %d)", g_indietro_n, g_avanti_n);
    dico(t);
}

/* =============================================================================
 * IL PROGETTO — una directory con dentro cinque, e il file che le descrive
 *
 *     <progetto>/src   i sorgenti: finestra.dis, .h, _gen.c e il tuo .c
 *     <progetto>/inc   le intestazioni tue
 *     <progetto>/lib   le librerie tue
 *     <progetto>/bin   il programma che esce
 *     <progetto>/obj   gli oggetti intermedi
 *
 * ! LE DIRECTORY SI FANNO TUTTE SUBITO, anche quelle che restano vuote per
 * settimane: una struttura che nasce a pezzi e' una struttura in cui ognuno
 * mette le cose in un posto diverso, e il compilatore poi non le trova.
 * ============================================================================= */
static void percorso(char *out, const char *file)
{
    sprintf(out, "%s/src/%s", g_prog_dir, file);
}

/* =============================================================================
 * ! «MKDIR E' FALLITO» NON VUOL DIRE «C'ERA GIA'», e per un giorno intero
 * questo programma ha creduto di si'. Avviando EX-OS dal CD non si puo'
 * scrivere DA NESSUNA PARTE: la creazione del progetto falliva a ogni passo, e
 * poiche' nessun passo si lamentava, exide arrivava fino ad aprire l'editor —
 * VUOTO, perche' il file da leggere non era mai stato scritto. Il sintomo era
 * «l'IDE si apre vuoto», che non somiglia affatto a «il disco e' in sola
 * lettura».
 *
 * ! LA PROVA CHE CONTA E' SCRIVERE, non chiedere. Un filesystem puo' rifiutare
 * per mille ragioni — sola lettura, permessi, spazio finito — e distinguerle
 * costerebbe piu' di quanto serva: quel che conta e' se il file c'e' dopo che
 * si e' provato a farlo. Percio' si prova, e se non riesce si dice E SI FERMA.
 * ============================================================================= */
static int progetto_crea(const char *dir)
{
    char p[PERC_MAX], avviso[PERC_MAX + 120];
    static const char *const sotto[] = { "src", "inc", "lib", "bin", "obj", 0 };
    int i, fd;
    RtcTime ora;

    mkdir(dir, 0755);                   /* se c'era gia', si riusa */
    for (i = 0; sotto[i]; i++) {
        sprintf(p, "%s/%s", dir, sotto[i]);
        mkdir(p, 0755);
    }

    /* La prova: se questo file non si scrive, li' dentro non si scrive niente. */
    sprintf(p, "%s/src/finestra.dis", dir);
    fd = open(p, O_WRONLY | O_CREAT, 0644);
    if (fd < 0) {
        sprintf(avviso,
                "Non riesco a scrivere in %s.\n\n"
                "Avviando EX-OS dal CD non si puo' scrivere da nessuna "
                "parte: serve un disco montato in lettura e scrittura, per "
                "esempio  mount hd0p1 /disk  e poi un progetto in /disk.", dir);
        ex_dlg_avviso("Non si puo' scrivere", avviso);
        dico("il progetto non e' stato creato: non si puo' scrivere li'");
        return 0;
    }
    close(fd);

    /* ! LA SCHEDA SI SCRIVE SOLO SE NON C'ERA GIA', e non e' la stessa regola
     * di finestra.dis qui sopra: quella si apre senza O_TRUNC e non scrive
     * niente, quindi un file gia' presente resta byte per byte quello che
     * era. progetto.txt aveva l'O_TRUNC — «Nuovo progetto» puntato su una
     * directory gia' esistente RISCRIVEVA la scheda ogni volta, cancellando
     * l'autore, la versione, la descrizione e la nota che si erano appena
     * salvate dalla finestra «Progetto». Il disegno restava intatto, la
     * scheda no: la stessa azione trattava due file dello stesso progetto
     * in due modi diversi, e chi riapriva un progetto per sbagliarci sopra
     * un «Nuovo progetto» invece che un «Apri» si ritrovava la nota persa
     * senza nessun avviso.
     *
     * Si guarda prima se il file esiste — con una lettura, che non lo tocca
     * — e si scrive SOLO se manca. */
    sprintf(p, "%s/progetto.txt", dir);
    fd = open(p, O_RDONLY, 0);
    if (fd >= 0) { close(fd); return 1; }       /* c'era gia': non si tocca */

    fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) {
        char riga[256];
        const char *n = strrchr(dir, '/');

        n = n ? n + 1 : dir;
        memset(&ora, 0, sizeof(ora));
        time_now(&ora);
        /* ! LO STESSO FORMATO CHE SCRIVE progetto_scheda_salva(), campo per
         * campo — compreso il marcatore [nota] con la nota vuota dopo. Un
         * file appena nato e uno appena salvato dalla finestra «Progetto»
         * devono essere indistinguibili: due formati per lo stesso file
         * sarebbero due posti da tenere d'accordo. */
        sprintf(riga, "nome = %s\nautore = %s\nversione = 0.001\n"
                      "creato = %04u-%02u-%02u\ndescrizione = \n\n[nota]\n",
                n, EXINFO_AUTORE,
                (unsigned int)ora.anno, (unsigned int)ora.mese,
                (unsigned int)ora.giorno);
        write(fd, riga, strlen(riga));
        close(fd);
    }
    return 1;
}

/* -----------------------------------------------------------------------------
 * Il file del disegno
 *
 * ! UNA RIGA PER CONTROLLO, E IL TESTO IN FONDO. Il testo di un'etichetta puo'
 * contenere spazi; qualunque altro ordine dei campi vorrebbe dire virgolette,
 * e le virgolette vogliono dire cosa succede a chi ne scrive una nel testo.
 * Mettendolo per ultimo la domanda non esiste: il resto della riga E' il testo.
 * --------------------------------------------------------------------------- */
/* ! LE MASCHERE SONO PIU' D'UNA, E IL FORMATO NON E' CAMBIATO PER QUESTO. Una
 * riga «F» apre una maschera e le righe «c» che seguono sono sue, fino alla
 * «F» dopo: e' lo stesso ordine che il file aveva gia' quando la maschera era
 * una sola. La riga vecchia si chiamava «f» e non aveva il nome; si continua a
 * leggerla (vedi dis_carica) e si smette di scriverla, cosi' un progetto fatto
 * prima di oggi si apre senza accorgersi di niente.
 *
 * ! IL NOME PRIMA DEL TITOLO, e non e' un dettaglio: il titolo puo' contenere
 * spazi ed e' per questo che sta in fondo alla riga. Il nome no — nome_pulito()
 * lo garantisce — quindi puo' stare in mezzo. */
static int dis_salva(void)
{
    char p[PERC_MAX], riga[256];
    int  fd, i, k;

    percorso(p, "finestra.dis");
    fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) { dico("non riesco a scrivere finestra.dis"); return 0; }

    sprintf(riga, "# exide 0.002 - lo scrive e lo legge solo exide\n");
    write(fd, riga, strlen(riga));

    for (k = 0; k < FORM_MAX; k++) {
        if (!g_form[k].usato) continue;

        sprintf(riga, "F %s %d %d %s\n",
                g_form[k].nome, g_form[k].w, g_form[k].h, g_form[k].titolo);
        write(fd, riga, strlen(riga));

        for (i = 0; i < CTRL_MAX; i++) {
            Ctrl *c = &g_ctrl[i];

            if (!c->usato || c->form != k) continue;
            sprintf(riga, "c %s %s %u %d %d %d %d %d %s\n",
                    g_strum[c->tipo].classe, c->nome, c->id,
                    c->x, c->y, c->w, c->h, c->evento, c->testo);
            write(fd, riga, strlen(riga));

            /* ! L'ICONA E' UNA RIGA A PARTE, E NON UN CAMPO IN PIU'. Nella
             * riga «c» il TESTO sta per ultimo perche' puo' contenere spazi:
             * qualunque campo aggiunto prima di lui sposterebbe il testo di
             * una parola, e ogni progetto fatto finora si aprirebbe con le
             * scritte sbagliate. Una riga «i» che segue il controllo si
             * aggiunge senza toccare niente — e un file senza quelle righe si
             * legge come si e' sempre letto. */
            if (c->icona[0]) {
                sprintf(riga, "i %s\n", c->icona);
                write(fd, riga, strlen(riga));
            }
            /* Lo stato con cui nasce, se non e' quello di tutti: una riga «s»
             * con visibile e attivo (1 o 0), come la «i» e per la stessa
             * ragione. Un progetto senza queste righe si legge come sempre. */
            if (c->nascosto || c->spento || c->sulmouse) {
                sprintf(riga, "s %d %d %d\n", !c->nascosto, !c->spento, c->sulmouse);
                write(fd, riga, strlen(riga));
            }
            /* (0.031) a grid: «r» with its rows, one «k» per column (type,
             * width, title last since it may have spaces) - a line each, so
             * no line grows past what dis_carica reads */
            if (e_griglia(c->tipo)) {
                const char *q = colonne_di(c);
                char        tit[64];
                int         tipo, larg;

                sprintf(riga, "r %d\n", c->righe);
                write(fd, riga, strlen(riga));
                while ((q = colonna_leggi(q, tit, sizeof(tit), &tipo, &larg)) != 0) {
                    sprintf(riga, "k %s %d %s\n", g_tipo_colonna[tipo], larg, tit);
                    write(fd, riga, strlen(riga));
                }
            }
        }
    }
    close(fd);
    return 1;
}

/* Via gli spazi e il fine-riga dalla coda: un percorso con uno spazio in fondo
 * e' un file che non si apre, e a guardarlo sembra quello giusto. */
static void taglia_coda(char *s)
{
    int i = (int)strlen(s);

    while (i > 0 && (s[i - 1] == ' ' || s[i - 1] == '\t' ||
                     s[i - 1] == '\r' || s[i - 1] == '\n')) s[--i] = '\0';
}

/* Una parola dalla riga: rende dove ricomincia il resto. */
static const char *parola(const char *s, char *out, unsigned int max)
{
    unsigned int n = 0;

    while (*s == ' ') s++;
    while (*s && *s != ' ' && *s != '\n' && n + 1 < max) out[n++] = *s++;
    out[n] = '\0';
    while (*s == ' ') s++;
    return s;
}

static int dis_carica(void)
{
    char p[PERC_MAX], buf[512], riga[256], w[64];
    int  fd, n, i;
    int  corrente = 0;          /* la maschera a cui appartengono le «c» */
    int  vista_una = 0;         /* la prima «F» riempie la principale */
    int  ultimo = -1;           /* l'ultimo controllo letto: la riga «i» e' sua */
    unsigned int col = 0;

    percorso(p, "finestra.dis");
    fd = open(p, O_RDONLY, 0);
    if (fd < 0) return 0;

    memset(g_ctrl, 0, sizeof(g_ctrl));
    memset(g_form, 0, sizeof(g_form));
    form_azzera(&g_form[0], "principale", "Finestra");
    g_form_sel = 0;
    corrente = 0;
    g_sel = -1;

    while ((n = (int)read(fd, buf, sizeof(buf))) > 0) {
        for (i = 0; i < n; i++) {
            const char *s;

            if (buf[i] != '\n') {
                if (col + 1 < sizeof(riga)) riga[col++] = buf[i];
                continue;
            }
            riga[col] = '\0';
            col = 0;

            if (riga[0] == '#' || riga[0] == '\0') continue;
            s = parola(riga, w, sizeof(w));

            /* La riga vecchia, senza nome: e' sempre la maschera principale.
             * Un file scritto prima del 3 settembre 2026 ha solo questa. */
            if (strcmp(w, "f") == 0) {
                s = parola(s, w, sizeof(w)); g_form[0].w = atoi(w);
                s = parola(s, w, sizeof(w)); g_form[0].h = atoi(w);
                strncpy(g_form[0].titolo, s, TESTO_MAX - 1);
                g_form[0].titolo[TESTO_MAX - 1] = '\0';
                corrente = 0;
                continue;
            }

            /* La riga nuova: nome, misura, titolo. La prima riempie la
             * principale — che c'e' gia' — e le altre aprono una maschera. */
            if (strcmp(w, "F") == 0) {
                int k;

                if (!vista_una) { k = 0; vista_una = 1; }
                else {
                    for (k = 0; k < FORM_MAX; k++) if (!g_form[k].usato) break;
                    /* ! PIU' DI FORM_MAX: SI SALTA LA MASCHERA E ANCHE I SUOI
                     * CONTROLLI. Lasciando `corrente` dov'era, le righe «c»
                     * che seguono finirebbero nella maschera PRECEDENTE —
                     * controlli che spuntano dentro una finestra che non e'
                     * la loro, che e' peggio di non vederli affatto. */
                    if (k == FORM_MAX) { corrente = -1; continue; }
                }

                memset(&g_form[k], 0, sizeof(g_form[k]));
                g_form[k].usato = 1;
                s = parola(s, g_form[k].nome, NOME_MAX);
                s = parola(s, w, sizeof(w)); g_form[k].w = atoi(w);
                s = parola(s, w, sizeof(w)); g_form[k].h = atoi(w);
                strncpy(g_form[k].titolo, s, TESTO_MAX - 1);
                g_form[k].titolo[TESTO_MAX - 1] = '\0';
                if (g_form[k].nome[0] == '\0')
                    sprintf(g_form[k].nome, "finestra%d", k + 1);
                corrente = k;
                continue;
            }
            /* ! LA RIGA «i» APPARTIENE AL CONTROLLO APPENA LETTO, e per
             * questo `ultimo` esiste: il formato non nomina il controllo una
             * seconda volta — sarebbe un nome da tenere d'accordo — e si
             * appoggia all'ordine, che in un file scritto da un programma solo
             * e' una garanzia. Una riga «i» che arrivasse per prima non ha un
             * padrone e si butta. */
            if (strcmp(w, "i") == 0) {
                if (ultimo >= 0 && s[0]) {
                    strncpy(g_ctrl[ultimo].icona, s, ICONA_MAX - 1);
                    g_ctrl[ultimo].icona[ICONA_MAX - 1] = '\0';
                    taglia_coda(g_ctrl[ultimo].icona);
                }
                continue;
            }

            if (strcmp(w, "r") == 0) {      /* a grid's rows (0.031) */
                if (ultimo >= 0) g_ctrl[ultimo].righe = atoi(s);
                continue;
            }
            if (strcmp(w, "k") == 0) {      /* a grid's column (0.031) */
                if (ultimo >= 0) {
                    char tipo[16], larg[16], *nuova;
                    const char *prima = colonne_di(&g_ctrl[ultimo]);
                    size_t l;

                    s = parola(s, tipo, sizeof(tipo));
                    s = parola(s, larg, sizeof(larg));
                    l = strlen(prima) + strlen(s) + strlen(tipo) + strlen(larg) + 8;
                    nuova = (char *)malloc(l);
                    if (nuova) {
                        snprintf(nuova, l, "%s%s%s:%s:%s", prima, prima[0] ? ", " : "", s, tipo, larg);
                        taglia_coda(nuova);
                        colonne_metti(&g_ctrl[ultimo], nuova);
                        free(nuova);
                    }
                }
                continue;
            }
            if (strcmp(w, "s") == 0) {      /* visibile e attivo: vedi dove si scrive */
                if (ultimo >= 0) {
                    s = parola(s, w, sizeof(w)); g_ctrl[ultimo].nascosto = (w[0] == '0');
                    s = parola(s, w, sizeof(w)); g_ctrl[ultimo].spento   = (w[0] == '0');
                    s = parola(s, w, sizeof(w)); g_ctrl[ultimo].sulmouse = (w[0] == '1');
                }
                continue;
            }

            if (strcmp(w, "c") != 0) continue;
            if (corrente < 0) continue;     /* la sua maschera non c'e' entrata */

            {
                int k, tipo = -1;
                Ctrl *c;

                s = parola(s, w, sizeof(w));
                for (k = 0; k < STRUM_N; k++)
                    if (strcmp(g_strum[k].classe, w) == 0 ||
                        strcmp(classe_di_prima(k), w) == 0) { tipo = k; break; }
                if (tipo < 0) continue;     /* classe sconosciuta: si salta */

                for (k = 0; k < CTRL_MAX; k++) if (!g_ctrl[k].usato) break;
                if (k == CTRL_MAX) continue;

                c = &g_ctrl[k];
                memset(c, 0, sizeof(*c));
                c->usato = 1;
                c->tipo  = tipo;
                c->form  = corrente;
                s = parola(s, c->nome, NOME_MAX);
                s = parola(s, w, sizeof(w)); c->id = (unsigned int)atoi(w);
                s = parola(s, w, sizeof(w)); c->x = atoi(w);
                s = parola(s, w, sizeof(w)); c->y = atoi(w);
                s = parola(s, w, sizeof(w)); c->w = atoi(w);
                s = parola(s, w, sizeof(w)); c->h = atoi(w);
                s = parola(s, w, sizeof(w)); c->evento = atoi(w);
                strncpy(c->testo, s, TESTO_MAX - 1);
                c->testo[TESTO_MAX - 1] = '\0';
                ultimo = k;
            }
        }
    }
    close(fd);
    return 1;
}

/* =============================================================================
 * GENERARE IL C
 *
 * ! QUEL CHE SI GENERA NON SI LEGGE MAI PIU', e per questo va scritto come se
 * qualcuno dovesse leggerlo. Un generatore che sputa righe illeggibili produce
 * un file che nessuno apre nemmeno quando il compilatore ci si ferma sopra — e
 * allora l'errore sembra del compilatore.
 * ============================================================================= */
static void nome_id(const Ctrl *c, char *out)
{
    unsigned int i;

    strcpy(out, "ID_");
    for (i = 0; c->nome[i] && i < NOME_MAX - 1; i++) {
        char ch = c->nome[i];

        out[3 + i] = (ch >= 'a' && ch <= 'z') ? (char)(ch - 32) : ch;
    }
    out[3 + i] = '\0';
}

static int ha_evento(const Ctrl *c)
{
    return g_strum[c->tipo].evento[c->evento] != 0;
}

static void nome_handler(const Ctrl *c, char *out)
{
    sprintf(out, "%s_%s", c->nome, g_strum[c->tipo].evento[c->evento]);
}

/* =============================================================================
 * DA QUALE MESSAGGIO ARRIVA UN EVENTO (7 ottobre 2026)
 *
 * Fino a oggi ogni evento usciva sotto EXM_COMMAND, e per tre di loro era
 * sbagliato:
 *   - «MouseOver» di un pulsante o di un'etichetta veniva chiamato al CLIC;
 *   - «Changed» di una casella o di un'area non veniva chiamato MAI: quei
 *     controlli consumano i loro tasti dentro il toolkit e un comando non lo
 *     mandano;
 *   - «Enter» di una casella neppure: Invio arriva alla finestra come tasto.
 * Adesso ognuno esce sotto il messaggio che gli corrisponde (exwin.so 0.015).
 * ============================================================================= */
#define ARRIVA_COMANDO   0      /* EXM_COMMAND: clic, scelta, spunta, scorrimento */
#define ARRIVA_SULMOUSE  1      /* EXM_MOUSE_OVER */
#define ARRIVA_CAMBIATO  2      /* EXM_CHANGED: casella, area testo, area codice */
#define ARRIVA_INVIO     3      /* EXM_KEY con Invio, e il fuoco sulla casella */
/* (0.031) a grid's Changed: not a message but the check before the change,
 * ex_grid_on_change(grid, handler); the handler returns 0 to accept. */
#define ARRIVA_GRIGLIA   4

static int come_arriva(const Ctrl *c)
{
    const char *e  = g_strum[c->tipo].evento[c->evento];
    const char *cl = g_strum[c->tipo].classe;
    int testo = !strcmp(cl, "textbox") || !strcmp(cl, "textarea") || !strcmp(cl, "codearea");

    if (!e) return ARRIVA_COMANDO;
    if (!strcmp(e, "MouseOver")) return ARRIVA_SULMOUSE;
    if (testo && !strcmp(e, "Changed")) return ARRIVA_CAMBIATO;
    if (!strcmp(cl, "textbox") && !strcmp(e, "Enter")) return ARRIVA_INVIO;
    if (!strcmp(cl, "grid") && !strcmp(e, "Changed")) return ARRIVA_GRIGLIA;
    return ARRIVA_COMANDO;
}

/* Il controllo ha ANCHE <nome>_MouseOver(), oltre all'handler del suo evento:
 * proprieta' «sulmouse». Se l'evento scelto e' gia' MouseOver l'handler e'
 * quello, e non se ne fa un secondo con lo stesso nome. */
static int ha_sulmouse_in_piu(const Ctrl *c)
{
    return c->sulmouse && !(ha_evento(c) && come_arriva(c) == ARRIVA_SULMOUSE);
}

static void nome_sulmouse(const Ctrl *c, char *out)
{
    sprintf(out, "%s_MouseOver", c->nome);
}

/* ! I NOMI DELLA MASCHERA PRINCIPALE NON HANNO IL SUO NOME DENTRO, e quelli
 * delle altre si'. Sarebbe piu' simmetrico chiamarle tutte allo stesso modo —
 * `principale_crea()`, `opzioni_crea()` — e ogni progetto fatto prima di oggi
 * smetterebbe di compilare: il suo finestra.c, che exide non riscrive MAI,
 * chiama `finestra_crea()` dal main. Fra la simmetria e i progetti che
 * continuano ad aprirsi non c'e' partita. */
static void form_var(int k, char *out)
{
    if (form_e_principale(k)) strcpy(out, "g_form");
    else sprintf(out, "g_form_%s", g_form[k].nome);
}

static void form_crea_fn(int k, char *out)
{
    if (form_e_principale(k)) strcpy(out, "window_create");
    else sprintf(out, "%s_create", g_form[k].nome);
}

static void form_proc_fn(int k, char *out)
{
    if (form_e_principale(k)) strcpy(out, "window_proc");
    else sprintf(out, "%s_proc", g_form[k].nome);
}

static int gen_h(void)
{
    char p[PERC_MAX], riga[256], idn[NOME_MAX + 8], hn[NOME_MAX + 32];
    char fn[NOME_MAX + 16], pn[NOME_MAX + 16];
    int  fd, i, k;

    percorso(p, "finestra.h");
    fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return 0;

#define SCRIVI(s) write(fd, (s), strlen(s))
    SCRIVI("/* GENERATO DA EXIDE - non modificare: si riscrive a ogni\n"
           " * salvataggio. Il tuo codice sta in finestra.c. */\n"
           "#ifndef FINESTRA_H\n#define FINESTRA_H\n\n"
           "#include \"exwin.h\"\n\n");

    for (i = 0; i < CTRL_MAX; i++)
        if (g_ctrl[i].usato) {
            nome_id(&g_ctrl[i], idn);
            sprintf(riga, "#define %-20s %u\n", idn, g_ctrl[i].id);
            SCRIVI(riga);
        }

    SCRIVI("\n");
    for (k = 0; k < FORM_MAX; k++)
        if (g_form[k].usato) {
            form_var(k, fn);
            sprintf(riga, "extern ExWindow %s;\n", fn);
            SCRIVI(riga);
        }

    for (i = 0; i < CTRL_MAX; i++)
        if (g_ctrl[i].usato) {
            sprintf(riga, "extern ExWindow %s;\n", g_ctrl[i].nome);
            SCRIVI(riga);
        }

    SCRIVI("\n/* La principale la apre il main di finestra.c. LE ALTRE LE APRI\n"
           " * TU, chiamando la loro <nome>_create() da dove serve - di solito\n"
           " * dall'handler di un pulsante. Chiamarla due volte non apre due\n"
           " * finestre: se c'e' gia', la ridisegna e basta.\n"
           " *\n"
           " * Chiudendone una col suo pulsante, la finestra viene distrutta e\n"
           " * il suo handle torna a zero: il programma NON esce. Esce solo\n"
           " * chiudendo la principale. */\n");

    for (k = 0; k < FORM_MAX; k++)
        if (g_form[k].usato) {
            form_crea_fn(k, fn);
            form_proc_fn(k, pn);
            sprintf(riga, "void %s(void);\n", fn);
            SCRIVI(riga);
            sprintf(riga, "long %s(ExWindow f, unsigned int msg,\n"
                          "%*sunsigned int wp, long lp);\n",
                    pn, (int)strlen(pn) + 6, "");
            SCRIVI(riga);
        }

    SCRIVI("\n/* Gli handler degli eventi: li scrivi tu in finestra.c. */\n");

    for (i = 0; i < CTRL_MAX; i++)
        if (g_ctrl[i].usato && ha_evento(&g_ctrl[i])) {
            nome_handler(&g_ctrl[i], hn);
            if (come_arriva(&g_ctrl[i]) == ARRIVA_GRIGLIA)
                sprintf(riga, "int %s(ExWindow grid, unsigned int row, unsigned int col,\n"
                              "%*sconst char *text);\n", hn, (int)strlen(hn) + 5, "");
            else
                sprintf(riga, "void %s(void);\n", hn);
            SCRIVI(riga);
        }
    for (i = 0; i < CTRL_MAX; i++)
        if (g_ctrl[i].usato && ha_sulmouse_in_piu(&g_ctrl[i])) {
            nome_sulmouse(&g_ctrl[i], hn);
            sprintf(riga, "void %s(void);\n", hn);
            SCRIVI(riga);
        }

    /* I nomi di prima del 3 ottobre 2026: h_<controllo>, finestra_crea(),
     * <maschera>_crea() e gli handler con l'evento in italiano. Un
     * finestra.c scritto allora compila ancora. */
    SCRIVI("\n/* Nomi di prima del 3 ottobre 2026, per il codice gia' scritto. */\n");
    for (i = 0; i < CTRL_MAX; i++)
        if (g_ctrl[i].usato) {
            sprintf(riga, "#define h_%s %s\n", g_ctrl[i].nome, g_ctrl[i].nome);
            SCRIVI(riga);
        }
    for (k = 0; k < FORM_MAX; k++)
        if (g_form[k].usato) {
            form_crea_fn(k, fn);
            if (form_e_principale(k)) sprintf(riga, "#define finestra_crea %s\n", fn);
            else sprintf(riga, "#define %s_crea %s\n", g_form[k].nome, fn);
            SCRIVI(riga);
        }

    SCRIVI("\n#endif /* FINESTRA_H */\n");
#undef SCRIVI
    close(fd);
    return 1;
}

static int gen_c(void)
{
    char p[PERC_MAX], riga[320], idn[NOME_MAX + 8], hn[NOME_MAX + 32];
    char fn[NOME_MAX + 16], pn[NOME_MAX + 16], vn[NOME_MAX + 16];
    int  fd, i, k;

    percorso(p, "finestra_gen.c");
    fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return 0;

#define SCRIVI(s) write(fd, (s), strlen(s))
    SCRIVI("/* GENERATO DA EXIDE - non modificare: si riscrive a ogni\n"
           " * salvataggio. Il tuo codice sta in finestra.c. */\n\n"
           "#include \"libc.h\"\n#include \"finestra.h\"\n\n");

    for (k = 0; k < FORM_MAX; k++)
        if (g_form[k].usato) {
            form_var(k, vn);
            sprintf(riga, "ExWindow %s;\n", vn);
            SCRIVI(riga);
        }

    for (i = 0; i < CTRL_MAX; i++)
        if (g_ctrl[i].usato) {
            sprintf(riga, "ExWindow %s;\n", g_ctrl[i].nome);
            SCRIVI(riga);
        }

    for (k = 0; k < FORM_MAX; k++) {
        if (!g_form[k].usato) continue;

        form_var(k, vn);
        form_crea_fn(k, fn);
        form_proc_fn(k, pn);

        /* ! CHIAMARLA DUE VOLTE NON APRE DUE FINESTRE. Una finestra si apre
         * dall'handler di un pulsante, e un pulsante si preme piu' di una
         * volta: senza questa riga il decimo clic darebbe la decima copia
         * della stessa finestra, tutte vive e tutte con gli stessi id. */
        sprintf(riga, "\nvoid %s(void)\n{\n"
                      "    if (%s) {\n"
                      "        ex_default_proc(%s, EXM_PAINT, 0, 0);\n"
                      "        return;\n    }\n\n", fn, vn, vn);
        SCRIVI(riga);

        sprintf(riga, "    %s = ex_create(\"window\", \"%s\",\n"
                      "        EX_CAPTION | EX_BORDER | EX_CLOSEBOX,\n"
                      "        EX_AUTO, EX_AUTO, %d, %d, 0, 0, %s);\n"
                      "    if (%s == 0) return;\n\n",
                vn, g_form[k].titolo, g_form[k].w, g_form[k].h, pn, vn);
        SCRIVI(riga);

        for (i = 0; i < CTRL_MAX; i++) {
            Ctrl *c = &g_ctrl[i];

            if (!c->usato || c->form != k) continue;
            nome_id(c, idn);
            sprintf(riga, "    %s = ex_create(\"%s\", \"%s\", EX_CHILD,\n"
                          "        %d, %d, %d, %d, %s, %s, 0);\n",
                    c->nome, g_strum[c->tipo].classe, c->testo,
                    c->x, c->y, c->w, c->h, vn, idn);
            SCRIVI(riga);

            /* ! L'ICONA SI APRE E SI ATTACCA, DUE RIGHE, e in un blocco suo:
             * la variabile dell'icona non serve a nessun altro, e lasciarla
             * fuori vorrebbe dire un nome in piu' per controllo in una
             * funzione che ne ha gia' uno per ognuno.
             *
             * ! E SE L'ICONA NON C'E' NON SUCCEDE NIENTE: ex_icon_open rende
             * 0, ex_set_icon con 0 toglie l'icona e basta. Un programma
             * generato non deve morire perche' e' stato copiato su una
             * macchina dove quel file non e' stato installato. */
            if (c->icona[0]) {
                sprintf(riga, "    { ExIcon ic = ex_icon_open(\"%s\");\n"
                              "      ex_set_icon(%s, ic, 0); }\n",
                        c->icona, c->nome);
                SCRIVI(riga);
            }

            /* Chi nasce nascosto o spento: una riga ciascuno, subito dopo la
             * creazione, cosi' la prima volta che la finestra si disegna e'
             * gia' come deve essere. */
            if (c->nascosto) {
                sprintf(riga, "    ex_set_visible(%s, 0);\n", c->nome);
                SCRIVI(riga);
            }
            if (c->spento) {
                sprintf(riga, "    ex_set_enabled(%s, 0);\n", c->nome);
                SCRIVI(riga);
            }
            /* (0.031) a grid: its columns, rows, name and check */
            if (e_griglia(c->tipo)) {
                const char *q = colonne_di(c);
                char        tit[64];
                int         tipo, larg, n = 0;

                while ((q = colonna_leggi(q, tit, sizeof(tit), &tipo, &larg)) != 0) {
                    sprintf(riga, "    ex_grid_set_col(%s, %d, \"%s\", %s, %d);\n",
                            c->nome, n++, tit, g_tipo_colonna_c[tipo], larg);
                    SCRIVI(riga);
                }
                if (c->righe > 0) {
                    sprintf(riga, "    ex_grid_set_rows(%s, %d);\n", c->nome, c->righe);
                    SCRIVI(riga);
                }
                if (c->testo[0]) {
                    sprintf(riga, "    ex_grid_show_name(%s, 1);\n", c->nome);
                    SCRIVI(riga);
                }
                if (ha_evento(c) && come_arriva(c) == ARRIVA_GRIGLIA) {
                    nome_handler(c, hn);
                    sprintf(riga, "    ex_grid_on_change(%s, %s);\n", c->nome, hn);
                    SCRIVI(riga);
                }
            }
        }

        /* Quel che la finestra deve chiedere al toolkit perche' gli eventi
         * arrivino: i movimenti del puntatore, se qualcuno ha un MouseOver;
         * «il testo e' cambiato», se una casella o un'area ha Changed. */
        {
            int vuole_mouse = 0, vuole_cambi = 0;

            for (i = 0; i < CTRL_MAX; i++) {
                Ctrl *c = &g_ctrl[i];

                if (!c->usato || c->form != k) continue;
                if (c->sulmouse || (ha_evento(c) && come_arriva(c) == ARRIVA_SULMOUSE))
                    vuole_mouse = 1;
                if (ha_evento(c) && come_arriva(c) == ARRIVA_CAMBIATO) vuole_cambi = 1;
            }
            if (vuole_mouse) {
                sprintf(riga, "    ex_track_mouse_hover(%s, 1);\n", vn);
                SCRIVI(riga);
            }
            if (vuole_cambi) {
                sprintf(riga, "    ex_notify_changes(%s, 1);\n", vn);
                SCRIVI(riga);
            }
        }

        sprintf(riga, "\n    ex_default_proc(%s, EXM_PAINT, 0, 0);\n}\n\n",
                vn);
        SCRIVI(riga);

        sprintf(riga, "long %s(ExWindow f, unsigned int msg,\n"
                      "%*sunsigned int wp, long lp)\n{\n"
                      "    if (msg == EXM_COMMAND) {\n"
                      "        switch (wp) {\n",
                pn, (int)strlen(pn) + 6, "");
        SCRIVI(riga);

        for (i = 0; i < CTRL_MAX; i++) {
            Ctrl *c = &g_ctrl[i];

            if (!c->usato || c->form != k || !ha_evento(c)) continue;
            if (come_arriva(c) != ARRIVA_COMANDO) continue;
            nome_id(c, idn);
            nome_handler(c, hn);
            if (e_griglia(c->tipo))
                sprintf(riga, "        case %s:\n"
                              "            if (EX_GRID_EVENT(lp) == %s) %s();\n"
                              "            return 0;\n", idn,
                        !strcmp(g_strum[c->tipo].evento[c->evento], "HeaderClick")
                            ? "EX_GRID_HEADER" : "EX_GRID_SELECT", hn);
            else
                sprintf(riga, "        case %s: %s(); return 0;\n", idn, hn);
            SCRIVI(riga);
        }

        SCRIVI("        default: break;\n        }\n    }\n\n");

        /* Il puntatore e' arrivato su un controllo. Chi non ha un handler
         * rende EX_NO_REDRAW: non c'e' niente di cambiato da ridisegnare. */
        {
            int n = 0;

            for (i = 0; i < CTRL_MAX; i++) {
                Ctrl *c = &g_ctrl[i];
                int   suo = c->usato && c->form == k && ha_evento(c) &&
                            come_arriva(c) == ARRIVA_SULMOUSE;

                if (!c->usato || c->form != k) continue;
                if (!suo && !ha_sulmouse_in_piu(c)) continue;
                if (n++ == 0)
                    SCRIVI("    if (msg == EXM_MOUSE_OVER) {\n        switch (wp) {\n");
                nome_id(c, idn);
                if (suo) nome_handler(c, hn); else nome_sulmouse(c, hn);
                sprintf(riga, "        case %s: %s(); return 0;\n", idn, hn);
                SCRIVI(riga);
            }
            if (n) SCRIVI("        default: return EX_NO_REDRAW;\n        }\n    }\n\n");
        }

        /* Il testo di una casella o di un'area e' cambiato. */
        {
            int n = 0;

            for (i = 0; i < CTRL_MAX; i++) {
                Ctrl *c = &g_ctrl[i];

                if (!c->usato || c->form != k || !ha_evento(c)) continue;
                if (come_arriva(c) != ARRIVA_CAMBIATO) continue;
                if (n++ == 0)
                    SCRIVI("    if (msg == EXM_CHANGED) {\n        switch (wp) {\n");
                nome_id(c, idn);
                nome_handler(c, hn);
                sprintf(riga, "        case %s: %s(); return 0;\n", idn, hn);
                SCRIVI(riga);
            }
            if (n) SCRIVI("        default: break;\n        }\n    }\n\n");
        }

        /* Invio in una casella: arriva come tasto, e la casella e' quella
         * che ha il cursore. */
        {
            int n = 0;

            for (i = 0; i < CTRL_MAX; i++) {
                Ctrl *c = &g_ctrl[i];

                if (!c->usato || c->form != k || !ha_evento(c)) continue;
                if (come_arriva(c) != ARRIVA_INVIO) continue;
                if (n++ == 0)
                    SCRIVI("    if (msg == EXM_KEY && ((wp & 0xFFFF) == '\\n' || (wp & 0xFFFF) == '\\r')) {\n"
                           "        ExWindow chi = ex_get_focus(f);\n\n");
                nome_handler(c, hn);
                sprintf(riga, "        if (chi == %s) { %s(); return 0; }\n", c->nome, hn);
                SCRIVI(riga);
            }
            if (n) SCRIVI("    }\n\n");
        }

        if (form_e_principale(k)) {
            SCRIVI("    if (msg == EXM_CLOSE) { ex_quit(0); return 0; }\n");
        } else {
            /* ! CHIUDERE UNA SECONDARIA NON ESCE DAL PROGRAMMA, e gli handle
             * tornano a zero. Il secondo pezzo conta quanto il primo: senza,
             * h_Casella1 continuerebbe a puntare a un controllo distrutto, e
             * chi lo tocca da un handler della finestra rimasta aperta
             * lavorerebbe su un fantasma. Riaprendola, <nome>_crea() li
             * riempie di nuovo. */
            sprintf(riga, "    if (msg == EXM_CLOSE) {\n"
                          "        ex_destroy(%s);\n"
                          "        %s = 0;\n", vn, vn);
            SCRIVI(riga);
            for (i = 0; i < CTRL_MAX; i++)
                if (g_ctrl[i].usato && g_ctrl[i].form == k) {
                    sprintf(riga, "        %s = 0;\n", g_ctrl[i].nome);
                    SCRIVI(riga);
                }
            SCRIVI("        return 0;\n    }\n");
        }

        SCRIVI("    return ex_default_proc(f, msg, wp, lp);\n}\n");
    }
#undef SCRIVI
    close(fd);
    return 1;
}

/* =============================================================================
 * IL FILE CHE E' TUO
 *
 * ! SI CREA UNA VOLTA E POI NON SI RISCRIVE PIU'. Da qui in avanti exide ci
 * AGGIUNGE in fondo gli handler che mancano, e non tocca niente di quel che
 * c'e' — nemmeno un handler di un controllo cancellato: cancellare del codice
 * scritto a mano perche' un rettangolo non c'e' piu' sulla maschera sarebbe la
 * cosa peggiore che un generatore possa fare.
 * ============================================================================= */
static int mio_c_assicura(void)
{
    char p[PERC_MAX];
    int  fd;

    percorso(p, "finestra.c");
    fd = open(p, O_RDONLY, 0);
    if (fd >= 0) { close(fd); return 1; }

    fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return 0;

#define SCRIVI(s) write(fd, (s), strlen(s))
    SCRIVI("/* Questo file e' TUO: exide ci aggiunge in fondo gli handler che\n"
           " * mancano e non riscrive mai quel che c'e' gia'.\n"
           " *\n"
           " * Gli id, i puntatori ai controlli e i prototipi degli handler\n"
           " * stanno in finestra.h, che invece si rigenera a ogni salvataggio.\n"
           " */\n\n"
           "#include \"libc.h\"\n#include \"finestra.h\"\n\n"
           "int main(void)\n{\n"
           "    ExMsg m;\n\n"
           "    window_create();\n"
           "    while (ex_get_message(&m)) ex_dispatch(&m);\n"
           "    return 0;\n}\n");
#undef SCRIVI
    close(fd);
    return 1;
}

/* Cerca `void NOME(` dentro finestra.c. Rende la riga (da 0) o -1. */
static int handler_riga(const char *nome)
{
    char p[PERC_MAX], buf[512], riga[256], cerca[NOME_MAX + 40], cerca_int[NOME_MAX + 40];
    int  fd, n, i, num = 0;
    unsigned int col = 0;

    sprintf(cerca, "void %s(", nome);
    sprintf(cerca_int, "int %s(", nome);       /* a grid's Changed (0.031) */
    percorso(p, "finestra.c");
    fd = open(p, O_RDONLY, 0);
    if (fd < 0) return -1;

    while ((n = (int)read(fd, buf, sizeof(buf))) > 0)
        for (i = 0; i < n; i++) {
            if (buf[i] != '\n') {
                if (col + 1 < sizeof(riga)) riga[col++] = buf[i];
                continue;
            }
            riga[col] = '\0';
            col = 0;
            if (strstr(riga, cerca) || strstr(riga, cerca_int)) { close(fd); return num; }
            num++;
        }
    close(fd);
    return -1;
}

/* Rende la riga su cui si trova l'handler, aggiungendolo in fondo se manca. */
/* Rinomina nel file del programmatore l'identificatore `vecchio` in `nuovo`,
 * solo come parola intera. Prima della prima volta ne fa una copia,
 * finestra.c.prima-inglese, e non la rifa' piu'. Rende 1 se ha cambiato. */
static int mio_c_rinomina(const char *vecchio, const char *nuovo)
{
    static char buf[256 * 1024];
    char  p[PERC_MAX], q[PERC_MAX + 16];
    int   fd, n = 0, r, fatto = 0;
    size_t lv = strlen(vecchio), ln = strlen(nuovo), i;

    percorso(p, "finestra.c");
    fd = open(p, O_RDONLY, 0);
    if (fd < 0) return 0;
    while (n < (int)sizeof(buf) - 1 &&
           (r = (int)read(fd, buf + n, sizeof(buf) - 1 - (size_t)n)) > 0) n += r;
    close(fd);
    buf[n] = 0;

    sprintf(q, "%s.prima-inglese", p);
    fd = open(q, O_RDONLY, 0);
    if (fd >= 0) close(fd);
    else {
        fd = open(q, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) { write(fd, buf, (size_t)n); close(fd); }
    }

    fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return 0;
    for (i = 0; i < (size_t)n; ) {
        int bordo_prima = (i == 0) || !(isalnum((unsigned char)buf[i - 1]) || buf[i - 1] == '_');
        if (bordo_prima && strncmp(buf + i, vecchio, lv) == 0 &&
            !(isalnum((unsigned char)buf[i + lv]) || buf[i + lv] == '_')) {
            write(fd, nuovo, ln);
            i += lv;
            fatto = 1;
        } else {
            write(fd, buf + i, 1);
            i++;
        }
    }
    close(fd);
    return fatto;
}

/* L'handler in piu' di «sulmouse»: se in finestra.c non c'e', lo aggiunge
 * vuoto, come handler_assicura fa per quello dell'evento. */
static void sulmouse_assicura(const Ctrl *c)
{
    char p[PERC_MAX], hn[NOME_MAX + 32], testo[256];
    int  fd;

    if (!ha_sulmouse_in_piu(c)) return;
    nome_sulmouse(c, hn);
    if (handler_riga(hn) >= 0) return;

    percorso(p, "finestra.c");
    fd = open(p, O_WRONLY, 0);
    if (fd < 0) return;
    lseek(fd, 0, SEEK_END);
    sprintf(testo, "\n/* %s: MouseOver */\nvoid %s(void)\n{\n    \n}\n", c->nome, hn);
    write(fd, testo, strlen(testo));
    close(fd);
}

static int handler_assicura(const Ctrl *c)
{
    char p[PERC_MAX], hn[NOME_MAX + 32], testo[512];
    int  fd, riga;

    if (!ha_evento(c)) return -1;
    nome_handler(c, hn);

    riga = handler_riga(hn);
    if (riga >= 0) return riga;

    /* ! UN PROGETTO DI PRIMA DEL 3 OTTOBRE 2026 ha l'handler col nome
     * italiano dell'evento (Pulsante1_Clic): si rinomina nel file del
     * programmatore invece di aggiungerne uno vuoto accanto, che lascerebbe
     * il codice vero senza nessuno che lo chiama. */
    if (g_strum[c->tipo].evento_it[c->evento]) {
        char vecchio[NOME_MAX + 32];

        sprintf(vecchio, "%s_%s", c->nome, g_strum[c->tipo].evento_it[c->evento]);
        if (handler_riga(vecchio) >= 0 && mio_c_rinomina(vecchio, hn)) {
            riga = handler_riga(hn);
            if (riga >= 0) return riga;
        }
    }

    percorso(p, "finestra.c");
    fd = open(p, O_WRONLY, 0);
    if (fd < 0) return -1;
    lseek(fd, 0, SEEK_END);

    /* Una riga vuota e rientrata fra le graffe: e' li' che il doppio clic
     * porta il cursore (vedi ed_dentro). */
    if (come_arriva(c) == ARRIVA_GRIGLIA)
        sprintf(testo, "\n/* %s: %s - before the cell changes: return 0 accepts\n"
                       " * text, anything else refuses it and the cell stays as it was */\n"
                       "int %s(ExWindow grid, unsigned int row, unsigned int col, const char *text)\n"
                       "{\n    \n    (void)grid; (void)row; (void)col; (void)text;\n"
                       "    return 0;\n}\n",
                c->nome, g_strum[c->tipo].evento[c->evento], hn);
    else
        sprintf(testo, "\n/* %s: %s */\nvoid %s(void)\n{\n    \n}\n",
                c->nome, g_strum[c->tipo].evento[c->evento], hn);
    write(fd, testo, strlen(testo));
    close(fd);

    return handler_riga(hn);
}

/* =============================================================================
 * LA FINESTRA DEL SORGENTE
 *
 * ! NON E' PIU' MODALE (4 ottobre 2026, chiesto dall'utente): resta in primo
 * piano ma si sposta, e sotto il disegnatore risponde — per leggere il nome o
 * il testo di un altro controllo mentre si scrive il codice che lo usa. Era
 * modale perche' una modifica alla maschera col sorgente aperto vuol dire
 * decidere quale delle due versioni vale; adesso lo si decide in un posto
 * solo: OGNI salvataggio del progetto salva prima quel che c'e' nell'editor e
 * poi lo ricarica (progetto_salva), cosi' gli handler aggiunti dal
 * disegnatore compaiono e niente di scritto a mano si perde.
 *
 * ! E ALLA CHIUSURA SI SALVA DA SE'. Chiedere «vuoi salvare?» a chi ha appena
 * chiuso l'editor di un progetto suo e' una domanda a cui si risponde sempre
 * si': una domanda che ha una sola risposta e' una domanda da non fare.
 * ============================================================================= */
static ExWindow g_ed, g_ed_cod, g_ed_funz, g_ed_tab, g_ed_stato, g_ed_pos;

/* =============================================================================
 * (voce 185) THE CODE EDITORS' HELP, excodice.so - the same as exeditor's
 *
 * Each editor has an area, a tree of its names, a language and an index:
 * colours by language and by what the index knows (variables, fields, types),
 * the box of names while typing and the parameters after "(", a click on a
 * name in the tree brings the text there. The index is made again a second
 * after the last change (EXM_CHANGED), on the 200 ms timer both windows have.
 * ============================================================================= */
typedef struct {
    ExWindow   area, albero;
    int        lingua;
    ExcIndice *ix;
    ExcColora  colora;
    ExcAiuto  *aiuto;
    int        atteso;
    long long  quando;
} Codice;

static Codice g_ed_c, g_fe_c;

static long long ora_ms(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* The area and the tree of a window just created, in language `lingua`. */
static void codice_attacca(Codice *C, ExWindow area, ExWindow albero, int lingua)
{
    C->area = area;
    C->albero = albero;
    C->atteso = 0;
    C->lingua = -1;
    if (!C->ix) C->ix = excodice_indice_nuovo();
    C->aiuto = C->ix ? excodice_aiuto_attacca(area, EXC_TESTO, C->ix) : 0;
    (void)lingua;
}

static void codice_lingua(Codice *C, int lingua)
{
    if (!C->ix) lingua = EXC_TESTO;
    if (C->aiuto) excodice_aiuto_chiudi(C->aiuto);
    if (lingua == C->lingua) return;
    C->lingua = lingua;
    C->colora.lingua = lingua;
    C->colora.ix = C->ix;
    ex_textarea_set_highlighter(C->area, lingua == EXC_TESTO ? 0 : excodice_colora,
                                lingua == EXC_TESTO ? 0 : &C->colora);
    if (C->aiuto) excodice_aiuto_lingua(C->aiuto, lingua, lingua == EXC_TESTO ? 0 : C->ix);
}

static void codice_indice(Codice *C, const char *cartella)
{
    C->atteso = 0;
    if (!C->area || !C->ix) return;
    if (C->lingua == EXC_TESTO) { if (C->albero) ex_tree_clear(C->albero); return; }
    excodice_indice_area(C->ix, C->lingua, C->area, cartella);
    if (C->albero) excodice_albero(C->albero, C->ix);
}

static void codice_cambiato(Codice *C)
{
    C->atteso = 1;
    C->quando = ora_ms() + 900;
}

/* On the timer: 1 when the index was made again (the window repaints). */
static int codice_tempo(Codice *C, const char *cartella)
{
    if (!C->atteso || ora_ms() < C->quando) return 0;
    codice_indice(C, cartella);
    return 1;
}

/* A tree event: the name chosen, selected in the text. */
static void codice_vai(Codice *C, long lp)
{
    const ExcSimbolo *s;
    int ev = EX_TREE_EVENT(lp);

    if (!C->albero || (ev != EX_TREE_SELECT && ev != EX_TREE_ACTIVATE)) return;
    s = excodice_albero_voce(C->albero, C->ix, ex_tree_get_selected(C->albero));
    if (!s) return;
    if (C->aiuto) excodice_aiuto_chiudi(C->aiuto);
    ex_textarea_select(C->area, s->riga, s->col, s->col + (unsigned int)strlen(s->nome));
    if (ev == EX_TREE_ACTIVATE) ex_set_focus(C->area);
}

/* Before the window goes: the hook leaves the area while it still exists. */
static void codice_stacca(Codice *C)
{
    if (C->aiuto) excodice_aiuto_stacca(C->aiuto);
    C->aiuto = 0;
    C->area = 0;
    C->albero = 0;
    C->lingua = -1;
    C->atteso = 0;
}

static const char *cartella_src(void)
{
    static char c[PERC_MAX];

    snprintf(c, sizeof(c), "%s/src", g_prog_dir);
    return c;
}

/* =============================================================================
 * (voce 176, the user: "non ci sono i numeri di riga e le colonne nel editor
 * del codice di ex-ide") WHERE THE CARET IS: the area draws its line numbers
 * itself (ex_textarea_set_line_numbers); line and column go in a label at
 * the right of the status line. The caret moves inside the toolkit, which
 * tells nobody, so a timer looks every 200 ms and repaints only on a change.
 * The column is the screen's (a tab counts to its stop), from 1 as the line.
 * ============================================================================= */
#define POS_W 150       /* "Riga 12345, Col 1234" */

static int posizione_aggiorna(ExWindow area, ExWindow etichetta)
{
    unsigned int r = 0, c = 0, col;
    char         t[48];
    const char  *ora;

    if (!area || !etichetta) return 0;
    ex_textarea_get_cursor(area, &r, &c);
    col = ex_textarea_get_column(area, 0);
    snprintf(t, sizeof(t), "Riga %u, Col %u", r, col + 1);   /* the line counts from 1 already */
    ora = ex_get_text(etichetta);
    if (ora && strcmp(ora, t) == 0) return 0;
    ex_set_text(etichetta, t);
    return 1;
}
static int        g_ed_file = 0;        /* quale linguetta */

static const char *const g_ed_nomi[3] = {
    "finestra.c", "finestra_gen.c", "finestra.h"
};

/* (voce 185) the names of what is in the area, in the tree on the left: the
 * index of excodice.so, with the included files of the project (finestra.h)
 * and of the system. It took the place of a rule that read column zero. */
static void ed_indice(void)
{
    codice_lingua(&g_ed_c, excodice_lingua(g_ed_nomi[g_ed_file]));
    codice_indice(&g_ed_c, cartella_src());
}

static int ed_carica(int quale)
{
    char p[PERC_MAX], buf[512], riga[300];
    int  fd, n, i;
    unsigned int col = 0;

    percorso(p, g_ed_nomi[quale]);
    ex_textarea_clear(g_ed_cod);

    fd = open(p, O_RDONLY, 0);
    if (fd < 0) { ex_set_text(g_ed_stato, "il file non c'e'"); return 0; }

    while ((n = (int)read(fd, buf, sizeof(buf))) > 0)
        for (i = 0; i < n; i++) {
            if (buf[i] == '\r') continue;
            if (buf[i] == '\n') {
                riga[col] = '\0';
                col = 0;
                if (!ex_textarea_add_line(g_ed_cod, riga)) goto pieno;
                continue;
            }
            if (col + 1 < sizeof(riga)) riga[col++] = buf[i];
        }
    riga[col] = '\0';
    if (col) ex_textarea_add_line(g_ed_cod, riga);
pieno:
    close(fd);
    ex_textarea_set_unmodified(g_ed_cod);
    g_ed_file = quale;
    ed_indice();
    return 1;
}

static int ed_salva(void)
{
    char p[PERC_MAX];
    int  fd;
    unsigned int i, n;

    if (!ex_textarea_is_modified(g_ed_cod)) return 1;

    percorso(p, g_ed_nomi[g_ed_file]);
    fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) { ex_set_text(g_ed_stato, "non riesco a scrivere"); return 0; }

    n = ex_textarea_line_count(g_ed_cod);
    for (i = 0; i < n; i++) {
        const char  *r = ex_textarea_line(g_ed_cod, i);
        unsigned int l = (unsigned int)strlen(r);

        if (l) write(fd, r, l);
        write(fd, "\n", 1);
    }
    close(fd);
    ex_textarea_set_unmodified(g_ed_cod);
    ex_set_text(g_ed_stato, "salvato");
    return 1;
}

/* ! GENERALIZZATA SU QUALE AREA E QUALE RIGA DI STATO, dal momento che il
 * file-editor (piu' avanti, aperto da «Files») ha bisogno della stessa
 * ricerca sulla sua propria area. La ricerca da capo e la riga trovata non
 * cambiano da un'area all'altra; scriverla due volte avrebbe voluto dire due
 * copie da tenere d'accordo per lo stesso identico ciclo. */
static void area_cerca(ExWindow area, ExWindow stato)
{
    static char cosa[64] = "";
    unsigned int i, n, r0 = 0, c0 = 0;

    if (!ex_dlg_riga("Cerca", "testo da cercare:", cosa, sizeof(cosa))) return;
    if (cosa[0] == '\0') return;

    ex_textarea_get_cursor(area, &r0, &c0);
    n = ex_textarea_line_count(area);

    for (i = 1; i <= n; i++) {
        unsigned int k = (r0 + i) % n;
        const char *r = ex_textarea_line(area, k);
        const char *t = strstr(r, cosa);

        if (t) {
            ex_textarea_set_cursor(area, k, (unsigned int)(t - r));
            ex_set_text(stato, "trovato");
            return;
        }
    }
    ex_set_text(stato, "non trovato");
}

static void ed_cerca(void) { area_cerca(g_ed_cod, g_ed_stato); }

/* =============================================================================
 * ! CERCA UNA VOLTA SOLA, SOSTITUISCE UNA VOLTA SOLA — la stessa scelta,
 * fatta due volte. Un «sostituisci tutto» che gira da solo su un intero file
 * e' comodo finche' funziona e un disastro silenzioso il giorno che «cerca»
 * trova qualcosa che non ci si aspettava: e in un sorgente C, dove lo stesso
 * pezzo di testo puo' comparire dentro una stringa, un commento e un nome di
 * variabile, capita piu' spesso di quanto sembri. Una sostituzione alla
 * volta, con il risultato visibile subito, e' la stessa prudenza di «Cerca»
 * applicata a chi scrive invece che a chi legge.
 *
 * ! DUE DOMANDE, NON UN DIALOGO SOLO: ExDlg ha `ex_dlg_riga`, che chiede una
 * parola per volta, e non un modulo con due caselle — e non vale la pena
 * scriverne uno apposta per due righe. Chi vuole annullare puo' farlo dopo
 * la prima domanda quanto dopo la seconda.
 * ============================================================================= */
static void area_sostituisci(ExWindow area, ExWindow stato)
{
    static char cerca[64]  = "";
    static char cambia[64] = "";
    unsigned int i, n, r0 = 0, c0 = 0;

    if (!ex_dlg_riga("Sostituisci", "cerca:", cerca, sizeof(cerca))) return;
    if (cerca[0] == '\0') return;
    if (!ex_dlg_riga("Sostituisci", "sostituisci con:", cambia, sizeof(cambia)))
        return;

    ex_textarea_get_cursor(area, &r0, &c0);
    n = ex_textarea_line_count(area);

    for (i = 1; i <= n; i++) {
        unsigned int k = (r0 + i) % n;
        const char *r = ex_textarea_line(area, k);
        const char *t = strstr(r, cerca);

        if (t) {
            /* ! IL PEZZO DOPO SI LEGGE DA `r` PRIMA DI SCRIVERE, non dopo:
             * ex_textarea_set_line sostituisce il contenuto della riga, e `r`
             * punta DENTRO quel contenuto. Costruire prima l'intera riga
             * nuova in un buffer nostro — e solo poi scriverla — e' cio' che
             * evita di leggere da un posto che si e' appena riscritto. */
            char         nuova[512];
            unsigned int prima = (unsigned int)(t - r);
            unsigned int dopo  = prima + (unsigned int)strlen(cerca);

            if (prima >= sizeof(nuova)) prima = sizeof(nuova) - 1;
            memcpy(nuova, r, prima);
            nuova[prima] = '\0';
            strncat(nuova, cambia, sizeof(nuova) - strlen(nuova) - 1);
            strncat(nuova, r + dopo, sizeof(nuova) - strlen(nuova) - 1);

            ex_textarea_set_line(area, k, nuova);
            ex_textarea_set_cursor(area, k, prima + (unsigned int)strlen(cambia));
            ex_set_text(stato, "sostituito");
            return;
        }
    }
    ex_set_text(stato, "non trovato");
}

/* ! IL CURSORE VA DENTRO LA FUNZIONE, non sul suo nome (4 ottobre 2026):
 * dopo la graffa che apre e prima di quella che chiude, dove si scrive.
 * `riga` e' quella di «void Nome(void)». Se fra le graffe c'e' una riga, il
 * cursore va li', dopo il rientro; se il corpo e' vuoto («{» e subito «}»),
 * va subito dopo la graffa aperta. */
static void ed_dentro(int riga)
{
    unsigned int n = ex_textarea_line_count(g_ed_cod), i, col = 0;
    const char *r;

    if (riga < 0) return;
    for (i = (unsigned int)riga; i < n && i < (unsigned int)riga + 4; i++)
        if (strchr(ex_textarea_line(g_ed_cod, i), '{')) break;
    if (i >= n || i >= (unsigned int)riga + 4) {
        ex_textarea_set_cursor(g_ed_cod, (unsigned int)riga, 0);
        return;
    }
    if (i + 1 < n) {
        r = ex_textarea_line(g_ed_cod, i + 1);
        while (r[col] == ' ' || r[col] == '\t') col++;
        if (r[col] != '}') {
            ex_textarea_set_cursor(g_ed_cod, i + 1, col);
            return;
        }
    }
    r = ex_textarea_line(g_ed_cod, i);
    ex_textarea_set_cursor(g_ed_cod, i, (unsigned int)(strchr(r, '{') - r) + 1);
}

static int ed_carica(int quale);

/* Il file sul disco e' cambiato sotto l'editor (il disegnatore ha aggiunto un
 * handler, o ha rigenerato finestra.h): si ricarica tenendo il cursore e la
 * vista dove stavano. */
static void ed_ricarica(void)
{
    unsigned int r = 1, c = 1, v;

    ex_textarea_get_cursor(g_ed_cod, &r, &c);
    v = ex_textarea_get_view(g_ed_cod, 0);
    if (!ed_carica(g_ed_file)) return;
    ex_textarea_set_cursor(g_ed_cod, r ? r - 1 : 0, c ? c - 1 : 0);
    ex_textarea_scroll_to(g_ed_cod, v);
    ex_default_proc(g_ed, EXM_PAINT, 0, 0);
}

static long proc_ed(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    switch (msg) {

    case EXM_TIMER: {
        int ora = codice_tempo(&g_ed_c, cartella_src());

        return posizione_aggiorna(g_ed_cod, g_ed_pos) || ora ? 0 : EX_NO_REDRAW;
    }
    case EXM_CHANGED:
        codice_cambiato(&g_ed_c);
        return EX_NO_REDRAW;

    /* Resized: the code takes the room, the function list keeps its width. */
    case EXM_SIZE: {
        int w = EX_X(lp), h = EX_Y(lp);

        if (w < 400) w = 400;
        if (h < 200) h = 200;
        ex_resize(g_ed_tab, w, 24);
        ex_resize(g_ed_funz, 200, h - 100);
        ex_resize(g_ed_cod, w - 214, h - 100);
        ex_move(g_ed_stato, 6, h - 44);
        ex_resize(g_ed_stato, w - 20 - POS_W, 16);
        ex_move(g_ed_pos, w - 8 - POS_W, h - 44);
        ex_default_proc(f, EXM_PAINT, 0, 0);
        return EX_NO_REDRAW;
    }
    case EXM_COMMAND:
        switch (wp) {
        case ID_ED_SALVA:  ed_salva(); break;
        case ID_ED_CHIUDI:
            ed_salva();
            codice_stacca(&g_ed_c);
            ex_destroy(f);
            g_ed = 0;
            principale_ridisegna();
            return 0;
        case ID_COPIA:     ex_textarea_copy(g_ed_cod);    break;
        case ID_INCOLLA:   ex_textarea_paste(g_ed_cod);  break;
        case ID_TAGLIA:    ex_textarea_cut(g_ed_cod);   break;
        case ID_CANCELLA:  ex_textarea_delete(g_ed_cod); break;
        case ID_CERCA:     ed_cerca();                 break;
        case ID_SOSTIT:    area_sostituisci(g_ed_cod, g_ed_stato); break;
        case ID_ED_TAB: {
            /* ! SI SALVA PRIMA DI CAMBIARE LINGUETTA: l'area del codice e' una
             * sola, e il testo di prima sparisce nel momento in cui si carica
             * l'altro file. */
            int nuovo = (int)lp;

            ed_salva();
            if (nuovo >= 0 && nuovo < 3) ed_carica(nuovo);
            break;
        }
        case ID_ED_FUNZ:
            codice_vai(&g_ed_c, lp);
            return 0;
        default: break;
        }
        ed_indice();
        return 0;

    /* ! LE SCORCIATOIE SCRITTE NEL MENU ADESSO FANNO QUALCOSA, anche qui. Il
     * menu di questa finestra prometteva Ctrl+S, Ctrl+C, Ctrl+V, Ctrl+X e
     * Ctrl+F dal primo giorno, e nessuno le aveva mai collegate: erano
     * etichette. In un editor pesano piu' che altrove — si salva con la mano
     * sulla tastiera, non aprendo un menu.
     *
     * ! E IL TOOLKIT NON LE MANGIA, apposta: in exwin.c, «per ogni altro
     * controllo un Ctrl+lettera e' una scorciatoia dell'applicazione e non
     * deve essere mangiata» — l'unica eccezione e' il terminale, dove Ctrl+C
     * e' un carattere. Quindi qui arrivano, ed e' l'applicazione che deve
     * decidere cosa farne. */
    case EXM_KEY:
        if (wp & KBD_MOD_CTRL) {
            switch (wp & KBD_KEY_MASK) {
            case 's': case 'S': ed_salva(); ed_indice(); return 0;
            case 'f': case 'F': ed_cerca();              return 0;
            case 'c': case 'C': ex_textarea_copy(g_ed_cod); return 0;
            case 'x': case 'X':
                ex_textarea_cut(g_ed_cod);
                ed_indice();
                /* ! IL DISEGNO SI RIFA' A MANO, e dalla voce di menu no: li'
                 * ridisegna il toolkit chiudendo la tendina. Da tastiera non
                 * chiude niente nessuno, e senza questa riga il testo cambia
                 * e lo schermo resta com'era. */
                ex_default_proc(f, EXM_PAINT, 0, 0);
                return 0;
            case 'v': case 'V':
                ex_textarea_paste(g_ed_cod);
                ed_indice();
                ex_default_proc(f, EXM_PAINT, 0, 0);
                return 0;
            default: break;
            }
        }
        return 0;

    case EXM_CLOSE:
        ed_salva();
        codice_stacca(&g_ed_c);
        ex_destroy(f);
        g_ed = 0;
        principale_ridisegna();
        return 0;

    default: break;
    }
    return ex_default_proc(f, msg, wp, lp);
}

/* `riga` e' quella di una funzione (o -1). Con `dentro` il file e' appena
 * cambiato sul disco — il doppio clic ha salvato il progetto e forse aggiunto
 * l'handler — quindi si ricarica, e il cursore va DENTRO la funzione. */
static void editor_apri(int quale, int riga, int dentro)
{
    ExWindow menu;
    unsigned int sw = 800, sh = 600;
    int i, w, h;

    if (g_prog_dir[0] == '\0') { dico("prima apri o crea un progetto"); return; }

    if (g_ed) {                         /* c'e' gia': si porta li' e basta */
        if (quale != g_ed_file) { ed_salva(); ed_carica(quale); }
        else if (dentro) ed_carica(quale);
        if (dentro) ed_dentro(riga);
        else if (riga >= 0) ex_textarea_set_cursor(g_ed_cod, (unsigned int)riga, 0);
        ex_item_select(g_ed_tab, (unsigned int)quale);
        ex_activate(g_ed);
        ex_set_focus(g_ed_cod);
        ex_default_proc(g_ed, EXM_PAINT, 0, 0);
        return;
    }

    /* ! LA MISURA SI PRENDE DALLO SCHERMO (4 ottobre 2026). Era 740 x 520
     * fissa: su uno schermo piu' stretto di 800 il bordo destro — dove
     * l'area del codice ha la sua barra di scorrimento — restava fuori, e la
     * finestra, modale, non si poteva nemmeno spostare. Adesso sta dentro lo
     * schermo, in basso a sinistra: le proprieta' del disegnatore, in alto a
     * destra, restano in vista. Si sposta e si allarga come ogni finestra. */
    ex_screen_size(&sw, &sh);
    w = (int)sw - 190; if (w > 640) w = 640; if (w < 400) w = 400;
    h = (int)sh - 240; if (h > 360) h = 360; if (h < 240) h = 240;
    g_ed = ex_create("window", "Sorgente",
                   EX_CAPTION | EX_BORDER | EX_CLOSEBOX | EX_TOPMOST | EX_RESIZABLE,
                   4, (int)sh - h - 60, w, h, 0, 0, proc_ed);
    if (g_ed == 0) { dico("non riesco ad aprire l'editor"); return; }

    menu = ex_menu_bar(g_ed);
    ex_menu_add_item(menu, "File", "Salva\tCtrl+S", ID_ED_SALVA);
    ex_menu_add_item(menu, "File", "-", 0);
    ex_menu_add_item(menu, "File", "Chiudi", ID_ED_CHIUDI);
    ex_menu_add_item(menu, "Modifica", "Copia\tCtrl+C",   ID_COPIA);
    ex_menu_add_item(menu, "Modifica", "Incolla\tCtrl+V", ID_INCOLLA);
    ex_menu_add_item(menu, "Modifica", "Taglia\tCtrl+X",  ID_TAGLIA);
    ex_menu_add_item(menu, "Modifica", "Cancella",        ID_CANCELLA);
    ex_menu_add_item(menu, "Modifica", "-", 0);
    ex_menu_add_item(menu, "Modifica", "Cerca\tCtrl+F",   ID_CERCA);
    ex_menu_add_item(menu, "Modifica", "Sostituisci",     ID_SOSTIT);

    g_ed_tab = ex_create("tab", "", EX_CHILD, 0, 22, w, 24, g_ed, ID_ED_TAB, 0);
    for (i = 0; i < 3; i++) ex_item_add(g_ed_tab, g_ed_nomi[i]);

    g_ed_funz = ex_create("tree", "", EX_CHILD, 4, 50, 200, h - 100,
                        g_ed, ID_ED_FUNZ, 0);
    g_ed_cod  = ex_create("codearea", "", EX_CHILD, 208, 50, w - 214, h - 100,
                        g_ed, ID_ED_CODICE, 0);
    g_ed_stato = ex_create("label", "", EX_CHILD, 6, h - 44, w - 20 - POS_W, 16,
                         g_ed, 0, 0);
    g_ed_pos = ex_create("label", "", EX_CHILD, w - 8 - POS_W, h - 44, POS_W, 16,
                         g_ed, 0, 0);

    ex_textarea_set_line_numbers(g_ed_cod, 1);
    codice_attacca(&g_ed_c, g_ed_cod, g_ed_funz, EXC_C);
    if (!g_ed_c.ix) ex_textarea_set_highlighter(g_ed_cod, ex_highlight_c, 0);   /* no memory */
    ex_notify_changes(g_ed, 1);
    ex_set_timer(g_ed, 200);

    /* ! UN EDITOR VUOTO NON DICE NIENTE A NESSUNO. Se il file non c'e' — e non
     * c'e' quando il progetto non si e' potuto scrivere — si chiude e si dice
     * perche', invece di mostrare una finestra bianca che sembra un difetto
     * dell'editor. */
    if (!ed_carica(quale)) {
        char avviso[PERC_MAX + 80];

        sprintf(avviso, "Non riesco a leggere %s/src/%s.\n\n"
                        "Il progetto e' stato creato davvero? Da CD non si "
                        "puo' scrivere: serve un disco montato in lettura e "
                        "scrittura.", g_prog_dir, g_ed_nomi[quale]);
        ex_destroy(g_ed);
        g_ed = 0;
        ex_dlg_avviso("Il sorgente non c'e'", avviso);
        dico("il sorgente non si legge");
        return;
    }
    ex_item_select(g_ed_tab, (unsigned int)quale);
    if (dentro) ed_dentro(riga);
    else if (riga >= 0) ex_textarea_set_cursor(g_ed_cod, (unsigned int)riga, 0);
    ex_set_focus(g_ed_cod);

    ex_default_proc(g_ed, EXM_PAINT, 0, 0);
}

/* Il progetto cambia o si chiude: il sorgente aperto e' di quello di prima.
 * Si salva e si chiude, come col suo pulsante. */
static void editor_chiudi(void)
{
    if (!g_ed) return;
    ed_salva();
    codice_stacca(&g_ed_c);
    ex_destroy(g_ed);
    g_ed = 0;
}

/* =============================================================================
 * IL PROGETTO — aprire, creare, salvare
 * ============================================================================= */
static void progetto_titolo(void)
{
    char t[PERC_MAX + 32];

    if (g_prog_dir[0]) sprintf(t, "EX-IDE - %s", g_prog_dir);
    else               strcpy(t, "EX-IDE - nessun progetto");
    ex_set_title(g_f, t);
}

static int progetto_salva(void)
{
    if (g_prog_dir[0] == '\0') { dico("non c'e' nessun progetto aperto"); return 0; }

    /* Quel che c'e' nell'editor va sul disco PRIMA: handler_assicura accoda a
     * finestra.c, e un testo non salvato gli passerebbe sopra dopo. */
    if (g_ed) ed_salva();

    if (!dis_salva()) return 0;
    if (!gen_h())     { dico("non riesco a scrivere finestra.h"); return 0; }
    if (!gen_c())     { dico("non riesco a scrivere finestra_gen.c"); return 0; }
    if (!mio_c_assicura()) { dico("non riesco a creare finestra.c"); return 0; }

    /* ! OGNI CONTROLLO CON UN EVENTO HA IL SUO HANDLER DOPO OGNI SALVATAGGIO,
     * e non solo quello su cui si e' fatto doppio clic. finestra.h dichiara
     * l'handler di TUTTI e finestra_gen.c li chiama: uno che manca non e' un
     * dettaglio da sistemare dopo, e' un progetto che non si collega — e
     * l'errore arriva dal collegatore, che dice «undefined reference» e non
     * «fai doppio clic sulla casella».
     *
     * Il doppio clic resta il modo di ARRIVARCI, non il modo di crearlo. */
    {
        int i;

        for (i = 0; i < CTRL_MAX; i++)
            if (g_ctrl[i].usato && ha_evento(&g_ctrl[i]))
                handler_assicura(&g_ctrl[i]);
        for (i = 0; i < CTRL_MAX; i++)
            if (g_ctrl[i].usato) sulmouse_assicura(&g_ctrl[i]);
    }

    if (g_ed) ed_ricarica();

    g_sporco = 0;
    dico("salvato: finestra.dis, finestra.h, finestra_gen.c");
    return 1;
}

/* =============================================================================
 * WHERE A PROJECT IS BORN - home the first time, then where the last one was
 *
 * ! HOME IS NOT COMPUTED, IT IS ASKED FOR: it is the HOME variable, and whoever
 * logs the user in fills it. Building it as "/home/" plus the user name means
 * getting root wrong - root lives in /root, not in /home/root - and getting it
 * wrong again the day homes move somewhere else.
 *
 * ! AND THE MEMORY LIVES IN THE USER'S PROFILE, $HOME/.app/exide/, not in a
 * file next to the program. It is the convention already written for every
 * program of this system, and it is also the only one that works on a machine
 * with more than one user: the last directory used belongs to WHOEVER uses it,
 * and on a system booted from CD a file next to the program could not even be
 * written.
 * ============================================================================= */

/* Builds $HOME/.app/exide/<name>, creating the directories that are missing.
 * Returns 0 if it cannot: then the memory lasts for this session only, and that
 * is no reason to stop anything - we start again from home. */
static int profilo_perc(char *dst, unsigned int dim, const char *nome)
{
    static const char *const passi[] = { "/.app", "/exide" };
    const char *casa = getenv("HOME");
    char        p[PERC_MAX];
    int         i, n;

    if (!casa || !casa[0]) return 0;
    if (strlen(casa) + 32 >= sizeof(p)) return 0;

    strcpy(p, casa);
    i = (int)strlen(p);
    /* Off with the trailing slashes, ALL of them: with HOME equal to "/" what
     * is left is the empty string and the pieces below give "/.app/exide", not
     * "//.app/exide". Same line as the browser (imp_prepara in browser.c). */
    while (i > 0 && p[i - 1] == '/') p[--i] = '\0';

    for (i = 0; i < 2; i++) {
        strncat(p, passi[i], sizeof(p) - strlen(p) - 1);
        if (mkdir(p, 0755) != 0 && errno != EEXIST) return 0;
    }

    n = snprintf(dst, dim, "%s/%s", p, nome);
    return n > 0 && (unsigned int)n < dim;
}

/* The directory to start from: the last one used if there is one, home
 * otherwise. */
static void ultima_leggi(char *dst, unsigned int dim)
{
    const char *casa;
    char        p[PERC_MAX], buf[PERC_MAX];
    int         fd, n;

    if (profilo_perc(p, sizeof(p), "ultima.txt") &&
        (fd = open(p, O_RDONLY, 0)) >= 0) {
        n = (int)read(fd, buf, sizeof(buf) - 1);
        close(fd);
        if (n > 0) {
            buf[n] = '\0';
            while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r' ||
                             buf[n - 1] == ' ')) buf[--n] = '\0';
            /* ! A PATH THAT DOES NOT START WITH A SLASH IS NOT A PATH. The
             * file sits in the user's profile, that is, somewhere an editor can
             * open it: what makes no sense is thrown away and we start again
             * from home, instead of proposing a made-up directory. */
            if (buf[0] == '/') {
                strncpy(dst, buf, dim - 1);
                dst[dim - 1] = '\0';
                return;
            }
        }
    }

    casa = getenv("HOME");
    strncpy(dst, (casa && casa[0]) ? casa : "/", dim - 1);
    dst[dim - 1] = '\0';
}

/* ! IT REMEMBERS THE CONTAINING DIRECTORY, NOT THE PROJECT. Having created
 * /home/pinco/progetti/prova, next time it proposes /home/pinco/progetti: the
 * new project is born BESIDE the previous one, not inside it - whoever makes
 * two in a row wants them to be siblings. */
static void ultima_scrivi(const char *dir_progetto)
{
    char  p[PERC_MAX], dove[PERC_MAX];
    char *taglio;
    int   fd;

    strncpy(dove, dir_progetto, sizeof(dove) - 1);
    dove[sizeof(dove) - 1] = '\0';

    taglio = strrchr(dove, '/');
    if (!taglio) return;
    if (taglio == dove) dove[1] = '\0';     /* un progetto nella radice */
    else                *taglio = '\0';

    if (!profilo_perc(p, sizeof(p), "ultima.txt")) return;

    fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    write(fd, dove, strlen(dove));
    write(fd, "\n", 1);
    close(fd);
}

static void progetto_nuovo(void)
{
    char dir[PERC_MAX];
    const char *n;
    unsigned int l;

    if (g_sporco && !ex_dlg_conferma("Modifiche non salvate",
                                     "Il disegno e' cambiato. Cominciare "
                                     "un progetto nuovo?",
                                     "Comincia", "Annulla")) return;

    /* ! NOW YOU BROWSE, INSTEAD OF TYPING A PATH FROM MEMORY. What stood here
     * before was ex_dlg_riga with "/progetti/prova" already inside it: anyone
     * without that directory had to know by heart where they were allowed to
     * write, and a path typed crooked became a project created where nobody
     * wanted it. The file dialog shows the tree, you walk into it, and since
     * today you can make a folder there too. */
    ultima_leggi(dir, sizeof(dir));

    /* The trailing slash tells the dialog "this is the DIRECTORY, the name is
     * still to be typed": without it the last piece would land in the name box
     * and we would start one level higher up. */
    l = (unsigned int)strlen(dir);
    if (l && dir[l - 1] != '/' && l + 2 < sizeof(dir)) {
        dir[l] = '/';
        dir[l + 1] = '\0';
    }

    if (!ex_dlg_percorso("Progetto nuovo", "Progetto:", "Crea",
                         dir, sizeof(dir))) return;
    if (dir[0] == '\0') return;

    if (!progetto_crea(dir)) { dico("non riesco a creare la directory"); return; }

    ultima_scrivi(dir);

    editor_chiudi();
    strncpy(g_prog_dir, dir, PERC_MAX - 1);
    g_prog_dir[PERC_MAX - 1] = '\0';
    n = strrchr(g_prog_dir, '/');
    strncpy(g_prog_nome, n ? n + 1 : g_prog_dir, NOME_MAX - 1);
    g_prog_nome[NOME_MAX - 1] = '\0';

    memset(g_ctrl, 0, sizeof(g_ctrl));
    memset(g_form, 0, sizeof(g_form));
    form_azzera(&g_form[0], "principale", g_prog_nome);
    g_form_sel = 0;
    g_sel = -1;
    storia_azzera();

    progetto_salva();
    progetto_titolo();
    form_mostra();
    prop_mostra();
    dico("progetto creato: src, inc, lib, bin, obj");
}

static void progetto_apri_dir(const char *dir);

static void progetto_apri(void)
{
    char p[PERC_MAX];
    char *taglio;

    /* no project yet: where the last one was born, or home, as a folder
     * (the trailing slash: nothing in the name box). It proposed "/progetti",
     * i.e. the root, to anyone without that directory. */
    if (g_prog_dir[0]) {
        strncpy(p, g_prog_dir, PERC_MAX - 1);
        p[PERC_MAX - 1] = '\0';
    } else {
        unsigned int l;

        ultima_leggi(p, sizeof(p));
        l = (unsigned int)strlen(p);
        if (l && p[l - 1] != '/' && l + 2 < sizeof(p)) { p[l] = '/'; p[l + 1] = '\0'; }
    }

    /* ! SI SCEGLIE UN FILE, E SI TIENE LA SUA DIRECTORY. Il dialogo di ExDlg
     * sceglie file, non directory: si punta finestra.dis e si risale di due
     * livelli, che e' anche il modo di verificare che quella directory sia
     * davvero un progetto e non una qualunque. */
    if (!ex_dlg_apri(p, sizeof(p))) return;

    taglio = strrchr(p, '/');
    if (!taglio) { dico("percorso strano: serve .../src/finestra.dis"); return; }
    *taglio = '\0';                     /* via il nome del file */
    taglio = strrchr(p, '/');
    if (!taglio || strcmp(taglio + 1, "src") != 0) {
        dico("scegli il finestra.dis dentro src/");
        return;
    }
    *taglio = '\0';                     /* via anche «src» */

    progetto_apri_dir(p);
}

/* Apre il progetto nella directory `dir` (quella che contiene src/): la
 * usano «Apri...» e la riga di comando, `exide /progetti/prova`. */
static void progetto_apri_dir(const char *dir)
{
    editor_chiudi();
    strncpy(g_prog_dir, dir, PERC_MAX - 1);
    g_prog_dir[PERC_MAX - 1] = '\0';

    if (!dis_carica()) { dico("finestra.dis non si legge"); return; }
    storia_azzera();            /* la storia non attraversa i progetti */

    g_sel = -1;
    g_sporco = 0;
    progetto_titolo();
    form_mostra();
    prop_mostra();
    dico("progetto aperto");
}

/* Definita vicino al file-editor, dove sia «Sorgente» che «Files» sono gia'
 * dichiarati: la usa progetto_salva_come(), qui sotto. */
static void editori_salva_tutti(void);

/* =============================================================================
 * SALVA CON NOME — copia l'INTERO progetto in una directory nuova
 *
 * ! NON E' «SALVA IL DISEGNO IN UN ALTRO POSTO», e la differenza conta. Un
 * progetto e' una directory intera — sorgenti scritti a mano compresi — e un
 * «Salva con nome» che rigenerasse solo finestra.dis/.h/_gen.c nella nuova
 * sede perderebbe silenziosamente finestra.c: esattamente il file che il
 * resto di exide si guarda bene dal toccare mai. Si copia tutto, si passa al
 * progetto copiato, e da li' in poi si lavora sulla copia — e' quello che
 * «Salva con nome» vuol dire in ogni altro programma.
 *
 * ! GLI EDITOR APERTI SI SVUOTANO PRIMA DI COPIARE (editori_salva_tutti()).
 * Se «Sorgente» o un file aperto da «Files» hanno modifiche non ancora
 * scritte su disco, copiare adesso porterebbe nella copia la versione
 * VECCHIA — e chi ha appena scritto qualcosa non se lo aspetta.
 *
 * ! UN LIVELLO SOLO DENTRO OGNI SOTTODIRECTORY, ed e' un limite dichiarato:
 * src, inc, lib, bin, obj sono pensate piatte da progetto_crea() in poi, e un
 * progetto che ci mette sottocartelle dentro va oltre quel che questa
 * funzione sa seguire — la stessa scelta di «Files», per la stessa ragione.
 * ============================================================================= */
/* ! UN PERCORSO TAGLIATO NON SI USA, e non e' pignoleria: un percorso tagliato
 * non e' «quasi giusto», e' il nome di un file DIVERSO — che poi si apre con
 * O_TRUNC. Qui i pezzi non sono piu' i nomi corti decisi da noi come nel resto
 * del programma: `PERC_MAX` e' 320 e un nome trovato da listdir_from puo'
 * essere lungo 256 (DIRENT_NAME_MAX), quindi la somma puo' non starci. snprintf
 * rende quanto SAREBBE servito (vedi u_car in lib/libc.c), ed e' l'unico modo
 * che ha il chiamante di accorgersene. */
static int perc_unisci(char *dst, unsigned int dim, const char *a,
                       const char *b, const char *c)
{
    int n = c ? snprintf(dst, dim, "%s/%s/%s", a, b, c)
              : snprintf(dst, dim, "%s/%s", a, b);

    return n > 0 && (unsigned int)n < dim;
}

static int copia_file(const char *da, const char *a)
{
    char buf[1024];
    int  fd_in, fd_out, n = 0;

    /* ! MAI UN FILE SU SE STESSO, ed e' la differenza fra una copia e una
     * distruzione. Il VFS tronca all'APERTURA — vfs.c, il ramo O_TRUNC chiama
     * ext2_truncate(...,0) — e non guarda chi altro tiene quel file aperto:
     * con `da` uguale ad `a` il file e' gia' vuoto quando la lettura comincia,
     * la read rende 0, il ciclo non gira nemmeno una volta e questa funzione
     * direbbe RIUSCITO di un file che ha appena azzerato. Chi chiama lo
     * controlla piu' in grande; qui c'e' lo stesso, perche' costa una riga e
     * perche' e' il posto in cui il danno accadrebbe. */
    if (strcmp(da, a) == 0) return 0;

    fd_in = open(da, O_RDONLY, 0);
    if (fd_in < 0) return 0;
    fd_out = open(a, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd_out < 0) { close(fd_in); return 0; }

    while ((n = (int)read(fd_in, buf, sizeof(buf))) > 0)
        if (write(fd_out, buf, (unsigned int)n) != n) { n = -1; break; }

    close(fd_in);
    close(fd_out);
    return n >= 0;
}

/* Rende QUANTI FILE NON SONO ARRIVATI: zero vuol dire che la sottodirectory
 * e' copiata tutta. Prima non rendeva niente, e un errore di scrittura non
 * aveva nessun modo di farsi vedere. */
static int copia_sottodir(const char *dest, const char *nome)
{
    char     srcdir[PERC_MAX], da[PERC_MAX], a[PERC_MAX];
    DirEntry v[8];
    int      start = 0, n, i, guasti = 0;

    if (!perc_unisci(srcdir, sizeof(srcdir), g_prog_dir, nome, 0)) return 1;

    while ((n = listdir_from(srcdir, v, 8, start)) > 0) {
        for (i = 0; i < n; i++) {
            if (v[i].is_dir) continue;      /* un livello solo, vedi sopra */
            if (v[i].name[0] == '.' && v[i].name[1] == '\0') continue;

            if (!perc_unisci(da, sizeof(da), g_prog_dir, nome, v[i].name) ||
                !perc_unisci(a,  sizeof(a),  dest,       nome, v[i].name)) {
                guasti++;
                continue;
            }
            if (!copia_file(da, a)) guasti++;
        }
        start += n;
        if (n < 8) break;
    }
    return guasti;
}

static void progetto_salva_come(const char *nuova)
{
    static const char *const sotto[] = { "src", "inc", "lib", "bin", "obj", 0 };
    char         dest[PERC_MAX], p[PERC_MAX], q[PERC_MAX];
    char         avviso[2 * PERC_MAX + 220];
    unsigned int l;
    int          i, fd, guasti = 0;

    if (g_prog_dir[0] == '\0') { dico("prima apri o crea un progetto"); return; }

    /* ! LA BARRA FINALE NON CAMBIA LA DIRECTORY MA CAMBIA strcmp, e qui sotto
     * e' proprio uno strcmp a decidere se la destinazione e' quella di adesso:
     * «/disk/prg6/» e «/disk/prg6» sono lo stesso posto. Si toglie prima. */
    strncpy(dest, nuova, PERC_MAX - 1);
    dest[PERC_MAX - 1] = '\0';
    l = (unsigned int)strlen(dest);
    while (l > 1 && dest[l - 1] == '/') dest[--l] = '\0';
    if (dest[0] == '\0') { dico("serve un percorso"); return; }

    /* ! COPIARE UN PROGETTO SU SE STESSO LO CANCELLA — vedi copia_file qui
     * sopra. Il campo del dialogo nasce riempito con «<dir>-copia», ma resta
     * un campo di testo: chi ci riscrive dentro il percorso di adesso, senza
     * questa riga, si ritroverebbe ogni file a zero byte e la riga di stato
     * che dice «progetto copiato». */
    if (strcmp(dest, g_prog_dir) == 0) {
        dico("e' la directory di adesso: per una copia serve un nome diverso");
        return;
    }

    /* ! UN PROGETTO CHE C'E' GIA' NON SI SOVRASCRIVE IN SILENZIO, ed e' la
     * stessa prudenza con cui progetto_crea() si rifiuta di riscrivere una
     * scheda gia' esistente. Si guarda con una lettura, che non tocca niente.
     * Bastano i due segni che fanno un progetto: il disegno e la scheda. */
    if ((perc_unisci(p, sizeof(p), dest, "src", "finestra.dis") &&
         (fd = open(p, O_RDONLY, 0)) >= 0) ||
        (perc_unisci(p, sizeof(p), dest, "progetto.txt", 0) &&
         (fd = open(p, O_RDONLY, 0)) >= 0)) {
        close(fd);
        snprintf(avviso, sizeof(avviso),
                 "In %s c'e' gia' un progetto.\n\n"
                 "\"Salva con nome\" non lo sovrascrive: i sorgenti scritti a "
                 "mano che ci sono dentro andrebbero persi, e non c'e' modo "
                 "di riaverli. Scegli una directory che non esiste ancora, "
                 "oppure sposta altrove quella di prima.", dest);
        ex_dlg_avviso("C'e' gia' un progetto", avviso);
        dico("non copiato: li' dentro c'e' gia' un progetto");
        return;
    }

    editori_salva_tutti();
    if (!progetto_salva()) return;      /* il disegno in memoria, sul vecchio progetto */

    mkdir(dest, 0755);
    for (i = 0; sotto[i]; i++) {
        if (!perc_unisci(p, sizeof(p), dest, sotto[i], 0)) { guasti++; continue; }
        mkdir(p, 0755);
    }

    /* ! LA PROVA CHE CONTA E' SCRIVERE, non chiedere — la stessa di
     * progetto_crea(), e per la stessa ragione: mkdir non si lamenta quando il
     * disco e' in sola lettura, e senza questa prova la copia «riuscirebbe»
     * lasciando l'IDE puntato su una directory che non esiste. Il file di
     * prova si toglie subito: se restasse, un secondo tentativo sulla stessa
     * destinazione la troverebbe e la scambierebbe per un progetto gia' li'. */
    if (!perc_unisci(p, sizeof(p), dest, "src", "prova.tmp") ||
        (fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644)) < 0) {
        snprintf(avviso, sizeof(avviso),
                 "Non riesco a scrivere in %s.\n\n"
                 "Il progetto NON e' stato copiato: si continua a lavorare "
                 "in %s, che non e' stato toccato.", dest, g_prog_dir);
        ex_dlg_avviso("Non si puo' scrivere", avviso);
        dico("non copiato: non si puo' scrivere li'");
        return;
    }
    close(fd);
    unlink(p);

    for (i = 0; sotto[i]; i++) guasti += copia_sottodir(dest, sotto[i]);

    if (perc_unisci(p, sizeof(p), g_prog_dir, "progetto.txt", 0) &&
        perc_unisci(q, sizeof(q), dest,       "progetto.txt", 0))
        guasti += !copia_file(p, q);
    else
        guasti++;

    /* compila.sh puo' non esserci ancora — lo scrive la finestra del
     * compilatore la prima volta. La sua assenza non e' un guasto; la sua
     * presenza sfortunata si'. */
    if (perc_unisci(p, sizeof(p), g_prog_dir, "compila.sh", 0) &&
        perc_unisci(q, sizeof(q), dest,       "compila.sh", 0)) {
        fd = open(p, O_RDONLY, 0);
        if (fd >= 0) { close(fd); guasti += !copia_file(p, q); }
    }

    /* ! SE QUALCOSA NON E' ARRIVATO, NON CI SI SPOSTA. Mezza copia piu' un IDE
     * che punta alla mezza copia vuol dire che il prossimo Salva scrive li'
     * dentro, e da quel momento la mezza copia E' il progetto. Restando dove
     * si era, quello buono resta buono e la copia incompleta e' li' da
     * guardare — che e' l'unica cosa utile da fare, dopo. */
    if (guasti) {
        snprintf(avviso, sizeof(avviso),
                 "%d file non sono arrivati in %s.\n\n"
                 "Si continua a lavorare in %s, che non e' stato toccato. La "
                 "copia incompleta e' rimasta dov'e': guardala prima di "
                 "riprovare.", guasti, dest, g_prog_dir);
        ex_dlg_avviso("Copia incompleta", avviso);
        dico("copia incompleta: si resta nel progetto di prima");
        return;
    }

    editor_chiudi();
    strncpy(g_prog_dir, dest, PERC_MAX - 1);
    g_prog_dir[PERC_MAX - 1] = '\0';
    {
        const char *n = strrchr(g_prog_dir, '/');

        strncpy(g_prog_nome, n ? n + 1 : g_prog_dir, NOME_MAX - 1);
        g_prog_nome[NOME_MAX - 1] = '\0';
    }

    g_sporco = 0;
    progetto_titolo();
    dico("progetto copiato: ora si lavora nella nuova directory");
}

/* =============================================================================
 * IL MANUALE — la spiegazione sta nel programma, non in un file accanto
 *
 * ! UN MANUALE CHE STA IN UN FILE E' UN MANUALE CHE UN GIORNO NON C'E'. Da CD,
 * da disco, da un'installazione a componenti: il file puo' mancare, e chi apre
 * «Manuale» si trova una finestra vuota. Queste righe pesano tre kilobyte e ci
 * sono sempre.
 * ============================================================================= */
static const char *const g_manuale[] = {
"EX-IDE - l'ambiente di sviluppo visuale di EX-OS",
"",
"! QUESTO E' IL PROMEMORIA, non il manuale. Quello vero e' la PAGINA:",
"  Aiuto > Manuale la apre nel navigatore, con l'indice in cima, un",
"  rimando per ogni strumento e gli esempi scritti per intero. Sta in",
"  /exwin/doc/exide.html - se stai leggendo QUESTO, quel file non",
"  c'era: manca il componente /exwin, oppure il CD non e' montato.",
"",
"COME SI FA UN PROGRAMMA",
"",
"1. File > Nuovo progetto, e si da' una directory: exide ci crea",
"   dentro src, inc, lib, bin e obj, piu' progetto.txt.",
"2. Si sceglie uno strumento a sinistra e si clicca sulla maschera.",
"3. Lo si sposta trascinandolo e lo si ridimensiona tirando una delle",
"   otto maniglie. Le proprieta' a destra: si sceglie la riga, si",
"   scrive nella casella, si preme Applica.",
"4. Doppio clic sul controllo: si apre il sorgente dentro la funzione",
"   che l'evento chiamera'. Se non c'era, exide la aggiunge vuota.",
"5. File > Salva scrive finestra.dis, finestra.h e finestra_gen.c.",
"6. Strumenti > Compilatore, e il pulsante Compila.",
"",
"Ctrl+Z annulla, fino a sedici passi indietro; Ctrl+Y rifa' quel",
"che si e' annullato. Una modifica nuova butta il ramo rifatto.",
"",
"Ctrl+C, Ctrl+X e Ctrl+V copiano, tagliano e incollano un CONTROLLO.",
"",
"LE ICONE",
"",
"Un Pulsante e un'Etichetta possono mostrare un'icona prima della",
"scritta: si sceglie il controllo, poi Strumenti > Icona del",
"controllo... Il disegnatore la fa vedere subito, e nel codice",
"generato escono due righe - ex_icon_open() piu' ex_set_icon().",
"",
"Le icone di sistema stanno in /exwin/icon/baseapp/ a 64 e 128",
"pixel; vanno bene anche PNG, JPG, GIF e BMP. Non serve una copia",
"per ogni misura: il sistema le rimpicciolisce da se'.",
"",
"Per il solo ornamento c'e' lo strumento IMMAGINE: e' fatto solo",
"dell'icona, non si preme e non ha eventi. Per una figura che si",
"CLICCA si usa invece un'Etichetta col testo vuoto e l'icona, che",
"l'evento Clic ce l'ha.",
"",
"VISIBILE E ATTIVO",
"",
"Ogni controllo ha le proprieta' visibile e attivo, che valgono si",
"finche' non ci si scrive no.",
"  visibile no   il controllo c'e' ma non si vede e non si clicca;",
"                nel programma: ex_set_visible(TextBox1, 0), e con",
"                1 torna com'era.",
"  attivo no     si vede, velato, con dentro quel che il programma",
"                ci mette, ma chi usa il programma non lo preme e",
"                non ci scrive: ex_set_enabled(TextBox1, 0).",
"Sulla maschera uno spento ha righe verticali e uno nascosto una",
"griglia: si vedono tutti e due, o non si potrebbero scegliere.",
"ex_is_visible() e ex_is_enabled() dicono come sta adesso.",
"",
"SUL MOUSE",
"",
"Con la proprieta' sulmouse a si ogni controllo ha un secondo",
"handler, <nome>_MouseOver(), chiamato quando il puntatore ci",
"arriva sopra (una volta, non a ogni movimento). Da li':",
"  ex_show_popup_pointer(\"un aiuto\", \"0\", \"0\", \"0\");",
"mostra un riquadro accanto al puntatore. I tre colori - sfondo,",
"scritta, bordo - sono \"rosso,verde,blu\" oppure \"0\" per quello",
"di tutti (sfondo giallo sbiadito). Se ne va da solo quando il",
"puntatore cambia controllo, a un clic, a un tasto.",
"",
"Si incolla sempre nella maschera che si sta disegnando: taglia,",
"cambia maschera dall'elenco, incolla, ed e' li'. Il nome e l'id si",
"rifanno (sono unici in tutto il progetto) e l'handler della copia",
"nasce vuoto: il codice dell'originale resta dell'originale.",
"",
"I QUATTRO FILE, E QUALE E' TUO",
"",
"  finestra.dis     il disegno: lo legge e lo scrive solo exide",
"  finestra.h       gli id, i puntatori e i prototipi - generato",
"  finestra_gen.c   crea i controlli e smista gli eventi - generato",
"  finestra.c       IL TUO: exide ci aggiunge in fondo gli handler che",
"                   mancano e non riscrive mai quel che c'e' gia'",
"",
"PIU' DI UNA FINESTRA",
"",
"  L'elenco sopra la maschera le cambia; Nuova e Togli. La principale",
"  la apre il programma; le altre le apri tu chiamando la loro",
"  <nome>_crea() dal codice. Chiuderne una non fa uscire il programma.",
"",
"GLI STRUMENTI, E I LORO EVENTI",
"",
"  Pulsante      Clic, SulMouse       ex_set_text/prendi",
"  Etichetta     SulMouse, Clic       ex_set_text",
"  Casella       Cambiato, Invio      ex_get_text (63 caratteri)",
"  Spunta        Cambiato             ex_is_checked / ex_set_checked",
"  Radio         Cambiato             come la Spunta; gruppi = padri",
"  Riquadro      -                    raggruppa, e fa da padre",
"  Separatore    -",
"  Intestazione  -",
"  Lista         Scelta, Apertura     ex_lista_*",
"  Area testo    Cambiato             ex_area_*  (due per programma)",
"  Area codice   Cambiato             ex_area_*, ex_textarea_set_highlighter",
"  Elenco        Scelta               ex_voce_*",
"  Linguette     Scelta               ex_voce_*, come l'Elenco",
"  Scorrimento   Scorso               ex_scorri_*  (la forma decide se",
"                                     e' verticale o orizzontale)",
"",
"! CAMBIARE UN DATO NON RIDISEGNA: dopo aver cambiato un controllo si",
"  chiude con ex_default_proc(g_form, EXM_PAINT, 0, 0).",
"",
"Gli esempi - due caselle che si scambiano il testo, un pulsante che",
"chiude, l'uscita con la conferma, aprire una seconda finestra - sono",
"nella pagina, scritti per intero con il perche' di ogni riga.",
0
};

/* ! IL MANUALE BUONO E' LA PAGINA, e questa funzione prova prima quella. In
 * `/exwin/doc/exide.html` c'e' lo stesso testo con l'indice in cima e un
 * rimando per ogni strumento e ogni esempio: un manuale lungo senza indice si
 * legge una volta sola, e la seconda si cerca la riga scorrendo. Il navigatore
 * sa saltare alle ancore dal 3 settembre 2026, quindi adesso l'indice porta
 * davvero dove dice.
 *
 * ! E NON SI RISCRIVE UN VISUALIZZATORE, per la stessa ragione per cui
 * «Directory» non riscrive un file manager: il navigatore c'e', impagina,
 * colora, segue i link e lo fa gia' per le altre nove pagine della guida.
 *
 * Rende 1 se il navigatore e' partito. */
static int manuale_pagina(void)
{
    /* ! EXBROWSER FIRST, AND THE OLD NAME AFTER IT. The browser became
     * EXBrowser on 23 September 2026; a system updated by halves — a new
     * exide over an /exwin that still has only /exwin/bin/browser — must
     * still open the manual. */
    static const char *const bin[] = {
        "/exwin/bin/exbrowser",
        "/cdrom/exwin/bin/exbrowser",
        "/exwin/bin/browser",
        "/cdrom/exwin/bin/browser"
    };
    static const char *const doc[] = {
        "file:///exwin/doc/exide.html",
        "file:///cdrom/exwin/doc/exide.html"
    };
    int b, d, fd;

    for (d = 0; d < 2; d++) {
        /* Il percorso vero, senza «file://», per guardare se il file c'e':
         * lanciare il navigatore su una pagina che non esiste vorrebbe dire
         * una finestra aperta apposta per dire che non ha trovato niente. */
        fd = open(doc[d] + 7, O_RDONLY, 0);
        if (fd < 0) continue;
        close(fd);

        for (b = 0; b < (int)(sizeof(bin) / sizeof(bin[0])); b++) {
            char *av[3];

            av[0] = (char *)bin[b];
            av[1] = (char *)doc[d];
            av[2] = 0;
            if (spawn_ex(av[0], av, environ, 0, 0) >= 0) {
                dico("manuale aperto nel navigatore");
                return 1;
            }
        }
    }
    return 0;
}

/* ! E QUELLO DENTRO IL PROGRAMMA RESTA, ed e' la ragione per cui era stato
 * scritto: un manuale che sta in un file e' un manuale che un giorno non c'e'
 * — il componente /exwin non installato, un CD montato a meta', una copia del
 * solo binario. Queste righe pesano tre kilobyte e ci sono sempre. Adesso sono
 * la seconda scelta invece che l'unica. */
/* The manual's and the shell's windows: one control each, which fills the
 * window when it is resized (30 September 2026). And their X closes THAT
 * window: with no procedure the base took it for the program's X, and closing
 * the manual closed exide. */
static ExWindow g_man_f = 0, g_man_a = 0, g_sh_f = 0, g_sh_t = 0;

static long proc_uno(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    int dentro = (f == g_man_f) ? 8 : 4;
    ExWindow c = (f == g_man_f) ? g_man_a : g_sh_t;

    if (msg == EXM_SIZE) {
        ex_resize(c, EX_X(lp) - dentro, EX_Y(lp) - dentro);
        ex_default_proc(f, EXM_PAINT, 0, 0);
        return EX_NO_REDRAW;
    }
    if (msg == EXM_CLOSE) {
        ex_destroy(f);
        if (f == g_man_f) g_man_f = g_man_a = 0;
        else              g_sh_f = g_sh_t = 0;
        return EX_NO_REDRAW;
    }
    return ex_default_proc(f, msg, wp, lp);
}

static void manuale(void)
{
#define fm g_man_f
#define am g_man_a
    int i;

    if (fm) { ex_default_proc(fm, EXM_PAINT, 0, 0); return; }

    if (manuale_pagina()) return;

    fm = ex_create("window", "Manuale di EX-IDE",
                 EX_CAPTION | EX_BORDER | EX_CLOSEBOX | EX_RESIZABLE, 60, 40, 620, 460, 0, 0, proc_uno);
    if (fm == 0) { dico("non riesco ad aprire il manuale"); return; }

    am = ex_create("textarea", "", EX_CHILD, 4, 4, 612, 452, fm, 0, 0);
    if (am == 0) { ex_destroy(fm); fm = 0; dico("non c'e' posto per il manuale"); return; }

    for (i = 0; g_manuale[i]; i++)
        if (!ex_textarea_add_line(am, g_manuale[i])) break;

    ex_default_proc(fm, EXM_PAINT, 0, 0);
}
#undef fm
#undef am

static void informazioni(void)
{
    char t[700];

    exinfo_testo(t, sizeof(t), "EX-IDE", VERSIONE_APP,
                 "L'ambiente di sviluppo visuale di EX-OS: si disegna una "
                 "finestra con gli strumenti di ExWin e ne esce del C da "
                 "compilare. Il disegno sta in finestra.dis, il codice "
                 "generato in finestra.h e finestra_gen.c, e il tuo in "
                 "finestra.c - che exide non riscrive mai.");
    ex_dlg_avviso("Informazioni su", t);
}

/* =============================================================================
 * LA FINESTRA DEL COMPILATORE
 *
 * ! LA RIGA DI COMPILAZIONE FINISCE IN UN FILE, E IL FILE E' IL PRODOTTO.
 * `compila.sh` sta nella directory del progetto, si legge, si corregge a mano e
 * si lancia dalla shell come qualunque altro script: il pulsante «Compila» non
 * fa niente di diverso da quel che si potrebbe fare digitando. Un ambiente che
 * compila con una riga che nessuno puo' vedere e' un ambiente in cui, il giorno
 * che qualcosa non torna, non si ha nessun appiglio.
 *
 * ! E LA RADICE DEGLI STRUMENTI E' UN CAMPO SOLO. Da li' si ricavano il
 * compilatore, gli header, lo start.S e l'avvio della libc (libexos_avvio.a):
 * sono quattro percorsi che stanno o tutti sul CD (/cdrom/exos) o tutti sul
 * disco dopo `toolinst` (/exos). Sei campi da tenere d'accordo sarebbero sei
 * modi di sbagliarne uno.
 *
 * ! IL COMPILATORE VA CHIAMATO CON IL SUO PERCORSO DENTRO L'ALBERO, e non dal
 * PATH: GCC si calcola dove stanno le proprie cose da DOVE STA LUI. Lanciato
 * come /cdrom/bin/gcc cerca gli header in /cdrom/lib/gcc e non trova niente;
 * lanciato come /cdrom/exos/bin/gcc torna tutto al suo posto. Sta scritto nel
 * leggimi del CD degli strumenti, ed e' la ragione per cui qui si compone il
 * percorso invece di scrivere «gcc».
 * ============================================================================= */
static ExWindow g_cc, g_cc_f_radice, g_cc_f_opz, g_cc_f_nome, g_cc_uscita,
                  g_cc_stato;

/* Il nome del binario: se non l'ha scelto nessuno, e' quello del progetto. */
static const char *binario(void)
{
    if (g_cc_nome[0]) return g_cc_nome;
    return g_prog_nome[0] ? g_prog_nome : "programma";
}

/* ! LA RADICE PREDEFINITA E' DOVE IL COMPILATORE C'E' (10 ottobre 2026).
 * Nasceva fissa a /cdrom/exos, il CD degli strumenti: su una macchina che li
 * ha sul disco - messi da `toolinst` o scaricati da `netupdate -check
 * -yesall` - exide cercava gcc sul lettore e diceva che non c'era, e
 * bisognava saperlo e correggere il campo a mano. Segnalato dall'utente.
 * Il disco viene prima del CD: e' quello che resta quando il CD si toglie.
 * Chi ha scritto un'altra radice nel campo non viene toccato. */
static void cc_radice_scegli(void)
{
    static const char *const dove[] = { "/exos", "/cdrom/exos" };
    char cc[PERC_MAX];
    int  k;

    sprintf(cc, "%s/bin/gcc", g_cc_radice);
    if (strcmp(g_cc_radice, "/cdrom/exos") != 0 && access(cc, F_OK) == 0) return;
    for (k = 0; k < 2; k++) {
        sprintf(cc, "%s/bin/gcc", dove[k]);
        if (access(cc, F_OK) == 0) { strcpy(g_cc_radice, dove[k]); return; }
    }
}

/* ! A PROGRAM ON /lib/ld-exos.so (voce 105): the same link as LD_DIN in the
 * Makefile. The base is 0x08000000 as with lib/programma.ld, and the code in
 * pages of its own; programma.ld itself would throw away .gnu.hash and .rel*,
 * which a dynamic program cannot do without. */
/* At 64 bit the same base, and pages of 4 KB as tools/costruisci-utente64.sh
 * links every program of the system. */
#if defined(__x86_64__)
#define CC_PAGINE " -Wl,-z,max-page-size=4096"
#else
#define CC_PAGINE ""
#endif
#define CC_DINAMICO \
    "-Wl,-Ttext-segment=0x08000000 -Wl,-z,separate-code -Wl,--hash-style=both" \
    " -Wl,-dynamic-linker,/lib/ld-exos.so" CC_PAGINE

/* The first of `dove` + `nome` that exists, or the first one anyway (the
 * link will say what is missing). */
static void dove_sta(const char *const *dove, int quanti, const char *nome,
                     char *out, unsigned int max)
{
    int k;

    for (k = 0; k < quanti; k++) {
        snprintf(out, max, "%s%s", dove[k], nome);
        if (access(out, F_OK) == 0) return;
    }
    snprintf(out, max, "%s%s", dove[0], nome);
}

/* Compone la riga di compilazione. Rende quanti caratteri ha scritto. */
static unsigned int riga_compila(char *out, unsigned int max)
{
    static const char *const so_dove[] = { "/exwin/lib/", "/cdrom/exwin/lib/" };
    static const char *const ld_dove[] = { "/lib/", "/rdboot/lib/", "/cdrom/lib/" };
    char r[PERC_MAX], p[PERC_MAX];
    int  i;
    unsigned int n;

    strncpy(r, g_cc_radice, sizeof(r) - 1);
    r[sizeof(r) - 1] = '\0';

    out[0] = '\0';
    snprintf(out, max,
             "%s/bin/gcc " CC_OBBLIGATORIE " %s -I %s/include -I inc "
             CC_DINAMICO " %s/start.S"
             " src/finestra.c src/finestra_gen.c",
             r, g_cc_opzioni, r, r);

    for (i = 0; i < g_lib_n; i++) {
        const char *s = g_lib[i].stub;

        if (!g_lib[i].scelta || s[0] == '\0') continue;
        strncat(out, " ", max - strlen(out) - 1);
        n = (unsigned int)strlen(s);
        if (s[0] == '/') {
            /* una libreria aggiunta a mano e' gia' un percorso intero */
            strncat(out, s, max - strlen(out) - 1);
        } else if (n > 3 && strcmp(s + n - 3, ".so") == 0) {
            dove_sta(so_dove, 2, s, p, sizeof(p));
            strncat(out, p, max - strlen(out) - 1);
        } else {
            /* uno stub dell'albero degli strumenti, relativo alla radice */
            strncat(out, r, max - strlen(out) - 1);
            strncat(out, "/", max - strlen(out) - 1);
            strncat(out, s, max - strlen(out) - 1);
        }
    }

    /* the program's start, then the shared libc */
    strncat(out, " ", max - strlen(out) - 1);
    strncat(out, r, max - strlen(out) - 1);
    strncat(out, "/libexos_avvio.a ", max - strlen(out) - 1);
    dove_sta(ld_dove, 3, "ld-exos.so", p, sizeof(p));
    strncat(out, p, max - strlen(out) - 1);
    strncat(out, " -o bin/", max - strlen(out) - 1);
    strncat(out, binario(), max - strlen(out) - 1);

    return (unsigned int)strlen(out);
}

/* Scrive compila.sh nella directory del progetto. */
static int scrivi_script(void)
{
    static char riga[2048];
    char p[PERC_MAX], testa[512];
    int  fd;

    if (g_prog_dir[0] == '\0') { dico("prima apri o crea un progetto"); return 0; }

    riga_compila(riga, sizeof(riga));

    sprintf(p, "%s/compila.sh", g_prog_dir);
    fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) { dico("non riesco a scrivere compila.sh"); return 0; }

    sprintf(testa,
            "# GENERATO DA EXIDE - si riscrive a ogni \"Scrivi compila.sh\".\n"
            "#\n"
            "# Si puo' lanciare anche a mano, dalla directory del progetto:\n"
            "#     cd %s\n"
            "#     sh compila.sh\n"
            "#\n"
            "# Il compilatore va chiamato con il suo percorso DENTRO l'albero\n"
            "# degli strumenti: GCC calcola dove stanno le proprie cose da dove\n"
            "# sta lui, e da /bin non troverebbe ne' cc1 ne' gli header.\n\n",
            g_prog_dir);
    write(fd, testa, strlen(testa));
    write(fd, riga, strlen(riga));
    write(fd, "\n", 1);
    close(fd);
    return 1;
}

/* Rilegge il registro dell'ultima compilazione dentro la lista. */
static void carica_uscita(void)
{
    char p[PERC_MAX], buf[512], riga[200];
    int  fd, n, i;
    int  salta = 0;                 /* dentro una sequenza di colore */
    unsigned int col = 0, righe = 0;

    ex_list_clear(g_cc_uscita);
    sprintf(p, "%s/obj/compila.log", g_prog_dir);

    fd = open(p, O_RDONLY, 0);
    if (fd < 0) { ex_list_add(g_cc_uscita, "(nessun registro)"); return; }

    while ((n = (int)read(fd, buf, sizeof(buf))) > 0)
        for (i = 0; i < n; i++) {
            if (buf[i] == '\r') continue;

            /* ! I COLORI DELLA SHELL SI BUTTANO VIA QUI. Il registro lo
             * scrive /bin/sh, che stampa ogni riga dello script preceduta
             * dal nome del file IN CIANO — cioe' con dentro un ESC [96m.
             * Una lista non sa cosa farsene: li mostra come caratteri, e la
             * prima riga del registro diventa «<-[96m/disk/prova/compila.sh>
             * <-[0m/cdrom/...». Chi la guarda sta cercando l'errore del
             * compilatore, e trova prima un rebus.
             *
             * Si toglie qui e non nella shell: il registro si legge anche
             * con `cat`, e li' i colori sono giusti. */
            if (buf[i] == 27) { salta = 1; continue; }
            if (salta) {
                if (buf[i] >= '@' && buf[i] <= '~' && buf[i] != '[') salta = 0;
                continue;
            }

            if (buf[i] != '\n') {
                if (col + 1 < sizeof(riga)) riga[col++] = buf[i];
                continue;
            }
            riga[col] = '\0';
            col = 0;
            if (!ex_list_add(g_cc_uscita, riga)) goto fine;
            righe++;
        }
    riga[col] = '\0';
    if (col) ex_list_add(g_cc_uscita, riga);
fine:
    close(fd);
    if (righe == 0 && col == 0)
        ex_list_add(g_cc_uscita, "(il compilatore non ha detto niente:"
                                       " e' andata bene)");
}

/* =============================================================================
 * ! SI ASPETTA SENZA MORIRE, e non con un waitpid che blocca. Una compilazione
 * dentro EX-OS non e' istantanea — cc1 e' un programma da quaranta megabyte —
 * e una finestra ferma per un minuto sembra un programma piantato. Si guarda se
 * il figlio e' finito con WNOHANG, si smista un pugno di messaggi, si dorme un
 * istante: e' la stessa forma dell'attesa di rete del navigatore.
 * ============================================================================= */
static int aspetta_vivo(int pid)
{
    unsigned int inizio = uptime_ms();
    int stato = 0;

    for (;;) {
        ExMsg m;
        int   n = 0;
        int   r = waitpid(pid, &stato, WNOHANG);

        if (r == pid) return WIFEXITED(stato) ? WEXITSTATUS(stato) : 128 + WTERMSIG(stato);   /* D44 */
        if (r < 0)    return -1;

        while (n++ < 8 && ex_peek_message(&m)) ex_dispatch(&m);
        usleep(20000);

        /* Un tetto c'e', e generoso: cinque minuti. Oltre, si smette di
         * aspettare e si dice — meglio di una finestra che aspetta per
         * sempre un compilatore che si e' impiccato. */
        if (uptime_ms() - inizio > 300000u) return -2;
    }
}

/* L'exwin.h della radice degli strumenti e' quello con l'API inglese? Si
 * cerca un nome che c'e' solo da allora. Se il file non si apre si lascia
 * fare al compilatore: dira' lui che manca. */
static int strumenti_attuali(void)
{
    static const char CERCA[] = "ex_peek_message";
    char h[PERC_MAX], buf[2048];
    unsigned int visti = 0;
    int  fd, n, i;

    sprintf(h, "%s/include/exwin.h", g_cc_radice);
    fd = open(h, O_RDONLY, 0);
    if (fd < 0) return 1;
    while ((n = (int)read(fd, buf, sizeof(buf))) > 0)
        for (i = 0; i < n; i++) {
            if (buf[i] == CERCA[visti]) {
                if (++visti == sizeof(CERCA) - 1) { close(fd); return 1; }
            } else {
                visti = buf[i] == CERCA[0] ? 1u : 0u;
            }
        }
    close(fd);
    return 0;
}

static void compila(void)
{
    char        p[PERC_MAX], log[PERC_MAX], msg[120];
    char        prima[PERC_MAX];
    char       *argv[3];
    SpawnRedir  red[2];
    int         pid, stato;

    if (g_prog_dir[0] == '\0') { dico("prima apri o crea un progetto"); return; }
    if (!progetto_salva()) return;
    if (!scrivi_script()) return;

    sprintf(p, "%s/compila.sh", g_prog_dir);
    sprintf(log, "%s/obj/compila.log", g_prog_dir);

    /* ! SI GUARDA SE IL COMPILATORE C'E', PRIMA DI LANCIARLO, e la ragione
     * e' quel che si vede quando non c'e'. La radice predefinita e'
     * /cdrom/exos, cioe' il CD degli strumenti montato su /cdrom: se non lo
     * e' — ed e' il caso NORMALE, perche' avviando dal CD di sistema su
     * /cdrom non c'e' niente, e chi ha usato `toolinst` ha gli strumenti in
     * /exos — la riga partiva lo stesso e finiva nella shell, che rispondeva
     * «comando non trovato». Chi guardava leggeva «il compilatore si e'
     * fermato (esito 127)» e sotto un pezzo di quel messaggio: un errore che
     * parla del compilatore quando il compilatore non e' mai partito.
     *
     * Qui invece si dice la cosa vera e si dice COSA FARE. Non e' una
     * cortesia: e' l'unica differenza fra un ambiente che si puo' usare e
     * uno in cui bisogna gia' sapere la risposta. */
    {
        char cc[PERC_MAX];

        sprintf(cc, "%s/bin/gcc", g_cc_radice);
        if (access(cc, F_OK) != 0) {
            ex_list_clear(g_cc_uscita);
            ex_list_add(g_cc_uscita, "Il compilatore non c'e':");
            ex_list_add(g_cc_uscita, cc);
            ex_list_add(g_cc_uscita, "");
            ex_list_add(g_cc_uscita,
                "Sta sul CD DEGLI STRUMENTI, che e' un secondo CD: montalo e");
            ex_list_add(g_cc_uscita,
                "riprova.    mount cd1 /cdrom");
            ex_list_add(g_cc_uscita, "");
            ex_list_add(g_cc_uscita,
                "Se invece li hai gia' installati sul disco con `toolinst`,");
            ex_list_add(g_cc_uscita,
                "scrivi /exos nella radice qui sopra.");
            ex_set_text(g_cc_stato,
                           "il compilatore non c'e': guarda qui sotto");
            dico("il compilatore non c'e' nella radice degli strumenti");
            ex_default_proc(g_cc, EXM_PAINT, 0, 0);
            return;
        }
    }

    /* ! E SI GUARDA SE GLI HEADER SONO QUELLI CHE QUESTO EXIDE SI ASPETTA
     * (4 ottobre 2026). Il 3 ottobre l'API di ExWin e' passata all'inglese, e
     * `netupdate` ha portato su una macchina l'exide nuovo con gli strumenti
     * di prima: finestra.h diceva ExWindow, exwin.h conosceva solo
     * ExFinestra, e il compilatore rispondeva con una pagina di «tipo
     * sconosciuto» che sembrava un difetto del codice generato. Un exwin.h
     * senza ex_peek_message e' di prima: lo si dice, e si dice cosa fare. */
    if (!strumenti_attuali()) {
        ex_list_clear(g_cc_uscita);
        ex_list_add(g_cc_uscita, "Gli strumenti di sviluppo sono piu' vecchi di questo exide:");
        {
            char h[PERC_MAX];
            sprintf(h, "%s/include/exwin.h", g_cc_radice);
            ex_list_add(g_cc_uscita, h);
        }
        ex_list_add(g_cc_uscita, "non ha l'API in inglese (ExWindow, ex_create...), e il codice");
        ex_list_add(g_cc_uscita, "generato qui non ci compilerebbe.");
        ex_list_add(g_cc_uscita, "");
        ex_list_add(g_cc_uscita, "Aggiornali:   netupdate -check");
        ex_list_add(g_cc_uscita, "oppure monta il CD degli strumenti nuovo e rilancia toolinst.");
        ex_set_text(g_cc_stato, "strumenti da aggiornare: guarda qui sotto");
        dico("gli strumenti di sviluppo sono di prima dell'API inglese");
        ex_default_proc(g_cc, EXM_PAINT, 0, 0);
        return;
    }

    /* ! L'USCITA VA IN UN FILE, non in una pipe: una pipe vorrebbe dire
     * leggerla mentre il figlio scrive, e chi legge una pipe piena mentre il
     * figlio ne riempie un'altra si blocca. Un file lo si rilegge dopo, tutto
     * insieme, e resta li' anche dopo — che e' quel che serve a chi vuole
     * rileggere l'errore con calma.
     *
     * ! MA LO STESSO FILE APERTO DUE VOLTE SONO DUE POSIZIONI, e questo e'
     * costato il registro. Il figlio aveva l'uscita e gli ERRORI su due
     * aperture distinte dello stesso percorso: in EX-OS l'offset sta nel
     * descrittore (vedi il commento su dup() in libc.h), quindi tutti e due
     * partivano da zero e si scrivevano addosso. Il risultato era leggibile
     * solo quando gcc non diceva niente — cioe' quando andava bene. Appena
     * c'era un errore da leggere, il registro diventava un miscuglio delle
     * due scritture, con mezza riga di una dentro l'altra: proprio nel
     * momento in cui serviva.
     *
     * La cura e' O_APPEND SU TUTTI E DUE, che qui non e' un dettaglio: il
     * kernel rilegge la fine del file a ogni write (syscall_impl.c), quindi
     * due descrittori che accodano allo stesso file non si sovrappongono
     * mai. Il file si azzera una volta sola, prima — ed e' anche il modo di
     * accorgersi che obj/ non c'e' PRIMA di lanciare il compilatore. */
    {
        int t = open(log, O_WRONLY | O_CREAT | O_TRUNC, 0644);

        if (t < 0) {
            ex_set_text(g_cc_stato, "non riesco a scrivere obj/compila.log");
            return;
        }
        close(t);
    }

    red[0].fd = 1; red[0].flags = O_WRONLY | O_CREAT | O_APPEND;
    red[0].percorso = log; red[0].fd_padre = -1;
    red[1].fd = 2; red[1].flags = O_WRONLY | O_CREAT | O_APPEND;
    red[1].percorso = log; red[1].fd_padre = -1;

    argv[0] = "sh";
    argv[1] = p;
    argv[2] = 0;

    ex_set_text(g_cc_stato, "compilo...");
    ex_default_proc(g_cc, EXM_PAINT, 0, 0);

    /* ! IL FIGLIO EREDITA LA NOSTRA DIRECTORY DI LAVORO, e spawn_ex non ne
     * prende una per parametro: se non ci si sposta prima, `sh` — e con lui
     * gcc — restano nella directory da cui e' partito exide, che e' la radice
     * del CD in sola lettura. compila.sh scrive percorsi RELATIVI apposta
     * (src/finestra.c, -o bin/...) perche' e' pensato per girare "da dentro"
     * il progetto, come se lo si lanciasse a mano dopo un `cd`; e gcc, oltre
     * agli oggetti, scrive anche dei file temporanei nella directory corrente
     * — che e' il punto in cui il difetto si vedeva: "Cannot create temporary
     * file in ./: filesystem in sola lettura", con il progetto giusto scelto
     * e il disco giusto montato, perche' il cwd non era ne' l'uno ne' l'altro. */
    prima[0] = '\0';
    getcwd(prima, sizeof(prima));
    if (chdir(g_prog_dir) != 0) {
        ex_set_text(g_cc_stato, "non riesco a entrare nella directory del progetto");
        return;
    }

    pid = spawn_ex("/bin/sh", argv, environ, red, 2);

    /* Si torna subito da dove si era, riuscito o no il lancio: exide non deve
     * restare "dentro" un progetto per un dettaglio di implementazione — il
     * resto del programma (dialoghi, l'editor) non se lo aspetta. */
    if (prima[0]) chdir(prima);

    if (pid < 0) {
        ex_set_text(g_cc_stato, "non riesco ad avviare /bin/sh");
        return;
    }

    stato = aspetta_vivo(pid);
    carica_uscita();

    if (stato == -2) strcpy(msg, "il compilatore non e' tornato in cinque minuti");
    else if (stato == 0) sprintf(msg, "fatto: bin/%s", binario());
    else sprintf(msg, "il compilatore si e' fermato (esito %d): guarda qui sotto",
                 stato);

    ex_set_text(g_cc_stato, msg);
    dico(msg);
    ex_default_proc(g_cc, EXM_PAINT, 0, 0);
}

static long proc_cc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    static char riga[2048];

    switch (msg) {
    case EXM_COMMAND:
        switch (wp) {
        case ID_CC_RADICE:
            strncpy(g_cc_radice, ex_get_text(g_cc_f_radice),
                    sizeof(g_cc_radice) - 1);
            g_cc_radice[sizeof(g_cc_radice) - 1] = '\0';
            break;
        case ID_CC_OPZ:
            strncpy(g_cc_opzioni, ex_get_text(g_cc_f_opz),
                    sizeof(g_cc_opzioni) - 1);
            g_cc_opzioni[sizeof(g_cc_opzioni) - 1] = '\0';
            break;
        case ID_CC_NOME:
            strncpy(g_cc_nome, ex_get_text(g_cc_f_nome),
                    sizeof(g_cc_nome) - 1);
            g_cc_nome[sizeof(g_cc_nome) - 1] = '\0';
            break;
        case ID_CC_SCRIVI:
            /* I campi si rileggono sempre: chi ha scritto e non ha premuto
             * Invio si aspetta lo stesso che valga quel che vede. */
            strncpy(g_cc_radice, ex_get_text(g_cc_f_radice), sizeof(g_cc_radice) - 1);
            strncpy(g_cc_opzioni, ex_get_text(g_cc_f_opz), sizeof(g_cc_opzioni) - 1);
            strncpy(g_cc_nome, ex_get_text(g_cc_f_nome), sizeof(g_cc_nome) - 1);
            if (scrivi_script()) {
                riga_compila(riga, sizeof(riga));
                ex_list_clear(g_cc_uscita);
                ex_list_add(g_cc_uscita, "compila.sh scritto:");
                ex_list_add(g_cc_uscita, riga);
                ex_set_text(g_cc_stato, "compila.sh scritto nel progetto");
            }
            break;
        case ID_CC_COMPILA:
            strncpy(g_cc_radice, ex_get_text(g_cc_f_radice), sizeof(g_cc_radice) - 1);
            strncpy(g_cc_opzioni, ex_get_text(g_cc_f_opz), sizeof(g_cc_opzioni) - 1);
            strncpy(g_cc_nome, ex_get_text(g_cc_f_nome), sizeof(g_cc_nome) - 1);
            compila();
            break;
        case ID_CC_CHIUDI:
            ex_destroy(f);
            g_cc = 0;
            principale_ridisegna();
            return 0;
        default: break;
        }
        return 0;

    case EXM_CLOSE:
        ex_destroy(f);
        g_cc = 0;
        principale_ridisegna();
        return 0;

    default: break;
    }
    return ex_default_proc(f, msg, wp, lp);
}

static void compilatore_apri(void)
{
    if (g_prog_dir[0] == '\0') { dico("prima apri o crea un progetto"); return; }
    if (g_cc) { ex_default_proc(g_cc, EXM_PAINT, 0, 0); return; }

    g_cc = ex_create("window", "Compilatore",
                   EX_CAPTION | EX_BORDER | EX_CLOSEBOX | EX_MODAL,
                   40, 40, 700, 440, 0, 0, proc_cc);
    if (g_cc == 0) { dico("non riesco ad aprire il compilatore"); return; }

    ex_create("label", "radice degli strumenti:", EX_CHILD,
            10, 12, 190, 16, g_cc, 0, 0);
    g_cc_f_radice = ex_create("textbox", g_cc_radice, EX_CHILD,
                            206, 8, 470, 22, g_cc, ID_CC_RADICE, 0);

    ex_create("label", "opzioni:", EX_CHILD, 10, 42, 190, 16, g_cc, 0, 0);
    g_cc_f_opz = ex_create("textbox", g_cc_opzioni, EX_CHILD,
                         206, 38, 470, 22, g_cc, ID_CC_OPZ, 0);

    ex_create("label", "nome del binario (in bin/):", EX_CHILD,
            10, 72, 190, 16, g_cc, 0, 0);
    g_cc_f_nome = ex_create("textbox", binario(), EX_CHILD,
                          206, 68, 200, 22, g_cc, ID_CC_NOME, 0);

    ex_create("button", "Scrivi compila.sh", EX_CHILD,
            10, 102, 150, 26, g_cc, ID_CC_SCRIVI, 0);
    ex_create("button", "Compila", EX_CHILD,
            168, 102, 100, 26, g_cc, ID_CC_COMPILA, 0);
    ex_create("button", "Chiudi", EX_CHILD,
            276, 102, 100, 26, g_cc, ID_CC_CHIUDI, 0);

    ex_create("header", "Uscita del compilatore", EX_CHILD,
            10, 136, 666, 20, g_cc, 0, 0);
    g_cc_uscita = ex_create("list", "", EX_CHILD, 10, 158, 666, 220,
                          g_cc, ID_CC_USCITA, 0);
    g_cc_stato = ex_create("label", "", EX_CHILD, 10, 386, 666, 16,
                         g_cc, 0, 0);

    carica_uscita();
    ex_default_proc(g_cc, EXM_PAINT, 0, 0);
}

/* =============================================================================
 * LA FINESTRA DELLE LIBRERIE
 *
 * ! LA SPUNTA STA DENTRO LA RIGA, e non e' un ripiego: una lista di controlli
 * «spunta» uno sotto l'altro sarebbe una lista che non scorre — i controlli
 * stanno dove sono stati messi, e dodici righe piu' l'aggiunta a mano non ci
 * starebbero in una finestra ragionevole. Cliccare la riga la accende: e' quel
 * che fa chiunque, e la parentesi quadra dice com'e' messa.
 * ============================================================================= */
static ExWindow g_libf, g_lib_lista;

static void lib_mostra(void)
{
    char riga[LIB_NOME_MAX + 8];
    int  i;

    ex_list_clear(g_lib_lista);
    for (i = 0; i < g_lib_n; i++) {
        sprintf(riga, "[%c] %s", g_lib[i].scelta ? 'x' : ' ', g_lib[i].nome);
        ex_list_add(g_lib_lista, riga);
    }
}

static void lib_aggiungi(void)
{
    char perc[PERC_MAX] = "";

    if (g_lib_n >= LIB_MAX) { dico("non c'e' posto per un'altra libreria"); return; }
    if (!ex_dlg_riga("Libreria tua", "percorso dello stub (.c):",
                     perc, sizeof(perc))) return;
    if (perc[0] == '\0') return;

    strncpy(g_lib[g_lib_n].stub, perc, PERC_MAX - 1);
    g_lib[g_lib_n].stub[PERC_MAX - 1] = '\0';
    strncpy(g_lib[g_lib_n].nome, perc, LIB_NOME_MAX - 1);
    g_lib[g_lib_n].nome[LIB_NOME_MAX - 1] = '\0';
    g_lib[g_lib_n].base = 0;
    g_lib[g_lib_n].scelta = 1;
    g_lib_n++;
    lib_mostra();
}

static long proc_lib(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    switch (msg) {
    case EXM_COMMAND:
        if (wp == ID_LIB_ELENCO) {
            unsigned int k = ex_list_get_selected(g_lib_lista);

            if ((int)k < g_lib_n) {
                if (g_lib[k].base) {
                    dico("exwin serve sempre: non si toglie");
                } else {
                    g_lib[k].scelta = !g_lib[k].scelta;
                    lib_mostra();
                    ex_list_select(g_lib_lista, k);
                }
            }
        } else if (wp == ID_LIB_AGG) {
            lib_aggiungi();
        } else if (wp == ID_LIB_CHIUDI) {
            ex_destroy(f);
            g_libf = 0;
            principale_ridisegna();
            return 0;
        }
        return 0;

    case EXM_CLOSE:
        ex_destroy(f);
        g_libf = 0;
        principale_ridisegna();
        return 0;

    default: break;
    }
    return ex_default_proc(f, msg, wp, lp);
}

static void librerie_apri(void)
{
    if (g_libf) { ex_default_proc(g_libf, EXM_PAINT, 0, 0); return; }

    g_libf = ex_create("window", "Librerie",
                     EX_CAPTION | EX_BORDER | EX_CLOSEBOX | EX_MODAL,
                     120, 80, 420, 320, 0, 0, proc_lib);
    if (g_libf == 0) { dico("non riesco ad aprire le librerie"); return; }

    ex_create("label", "clicca una riga per accenderla o spegnerla",
            EX_CHILD, 10, 10, 400, 16, g_libf, 0, 0);
    g_lib_lista = ex_create("list", "", EX_CHILD, 10, 32, 396, 210,
                          g_libf, ID_LIB_ELENCO, 0);
    ex_create("button", "Aggiungi...", EX_CHILD, 10, 250, 120, 26,
            g_libf, ID_LIB_AGG, 0);
    ex_create("button", "Chiudi", EX_CHILD, 138, 250, 100, 26,
            g_libf, ID_LIB_CHIUDI, 0);

    lib_mostra();
    ex_default_proc(g_libf, EXM_PAINT, 0, 0);
}

/* =============================================================================
 * LA SCHEDA DEL PROGETTO
 *
 * ! IL FILE E' LO STESSO CHE progetto_crea() HA GIA' SCRITTO. Questa finestra
 * non inventa un secondo formato: rilegge progetto.txt, lascia modificare
 * quel che ha senso modificare, e lo riscrive. Chi apre il file con un editor
 * qualunque — o con «Sorgente», che non lo sa leggere ma lo mostrerebbe come
 * testo — vede la stessa cosa che vede questa finestra.
 *
 * ! IL NOME E LA DATA DI CREAZIONE NON SI EDITANO QUI, e non e' una
 * dimenticanza: il nome viene dalla directory del progetto — riscriverlo in
 * questo campo non rinominerebbe niente, e un campo che non fa quel che
 * promette e' peggio di un campo assente. La data di creazione, per
 * definizione, non e' qualcosa che si possa correggere senza che smetta di
 * essere vera. Si mostrano come etichette, non come caselle.
 *
 * ! LA NOTA E' L'UNICO CAMPO SU PIU' RIGHE, ed e' per questo che vive fuori
 * dalle «chiave = valore» del resto del file: dopo la riga «[nota]» tutto cio'
 * che segue, fino alla fine del file, e' la nota — comprese le righe vuote.
 * Le altre chiavi si scambiano sulla stessa riga apposta per restare un
 * formato a una riga per campo; darle anche loro il permesso di andare a capo
 * vorrebbe dire non sapere piu' dove finisce un valore e comincia il prossimo.
 * ============================================================================= */
#define PRG_CAMPO_MAX 64   /* = TESTO_LEN di exwin.c: quanto una casella regge
                            * DAVVERO. Scriverne una piu' grande qui non
                            * aiuterebbe: la casella la taglierebbe lo stesso —
                            * vedi il difetto delle opzioni del compilatore. */

static ExWindow g_prgf, g_prg_e_nome, g_prg_e_creato,
                  g_prg_c_autore, g_prg_c_vers, g_prg_c_descr, g_prg_c_nota,
                  g_prg_stato;

static char g_prg_nome[PRG_CAMPO_MAX]    = "";
static char g_prg_creato[PRG_CAMPO_MAX]  = "";

static void progetto_percorso(char *out)
{
    sprintf(out, "%s/progetto.txt", g_prog_dir);
}

/* Il valore dopo il primo '=' di "chiave = valore", con gli spazi tolti da
 * tutt'e due i lati. Rende 0 se sulla riga non c'e' nessun '='. */
static int prg_valore(const char *riga, const char *chiave, char *out,
                      unsigned int max)
{
    unsigned int kl = (unsigned int)strlen(chiave);
    const char  *eq;
    const char  *v;
    unsigned int n;

    if (strncmp(riga, chiave, kl) != 0) return 0;
    eq = riga + kl;
    while (*eq == ' ' || *eq == '\t') eq++;
    if (*eq != '=') return 0;

    v = eq + 1;
    while (*v == ' ' || *v == '\t') v++;

    n = (unsigned int)strlen(v);
    while (n > 0 && (v[n - 1] == ' ' || v[n - 1] == '\t')) n--;
    if (n >= max) n = max - 1;

    memcpy(out, v, n);
    out[n] = '\0';
    return 1;
}

static void progetto_leggi(void)
{
    char p[PERC_MAX], buf[512], riga[300];
    char autore[PRG_CAMPO_MAX] = "", vers[PRG_CAMPO_MAX] = "0.001";
    char descr[PRG_CAMPO_MAX]  = "";
    int  fd, n, i, nota = 0;
    unsigned int col = 0;

    /* Il nome viene SEMPRE dalla directory, mai dal file: e' cosi' che lo
     * mostra il titolo della finestra principale (progetto_nuovo/apri/
     * salva_come derivano g_prog_dir allo stesso modo), e non c'e' un
     * secondo posto dove possa restare vecchio. Se leggessimo "nome" dal
     * file, una copia fatta con "Salva con nome" mostrerebbe qui il nome
     * DEL PROGETTO ORIGINALE — la directory e' prg6-copia ma la scheda
     * direbbe ancora prg6, perche' progetto.txt e' stato copiato cosi'
     * com'era. Derivarlo qui lo tiene sempre allineato, e il prossimo Salva
     * lo riscrive nel file da solo. */
    {
        const char *dn = strrchr(g_prog_dir, '/');
        strncpy(g_prg_nome, dn ? dn + 1 : g_prog_dir, PRG_CAMPO_MAX - 1);
        g_prg_nome[PRG_CAMPO_MAX - 1] = '\0';
    }
    g_prg_creato[0] = '\0';
    ex_textarea_clear(g_prg_c_nota);

    progetto_percorso(p);
    fd = open(p, O_RDONLY, 0);
    if (fd < 0) {
        /* Nessun file: si propone com'era in progetto_crea(), ma non si
         * scrive — solo Salva scrive. */
        RtcTime ora;

        strncpy(autore, EXINFO_AUTORE, PRG_CAMPO_MAX - 1);
        memset(&ora, 0, sizeof(ora));
        time_now(&ora);
        sprintf(g_prg_creato, "%04u-%02u-%02u", (unsigned int)ora.anno,
                (unsigned int)ora.mese, (unsigned int)ora.giorno);
    } else {
        while ((n = (int)read(fd, buf, sizeof(buf))) > 0)
            for (i = 0; i < n; i++) {
                if (buf[i] == '\r') continue;
                if (buf[i] != '\n') {
                    if (col + 1 < sizeof(riga)) riga[col++] = buf[i];
                    continue;
                }
                riga[col] = '\0';
                col = 0;

                if (nota) {
                    ex_textarea_add_line(g_prg_c_nota, riga);
                    continue;
                }
                if (strcmp(riga, "[nota]") == 0) { nota = 1; continue; }

                if (prg_valore(riga, "autore", autore, sizeof(autore))) continue;
                if (prg_valore(riga, "versione", vers, sizeof(vers))) continue;
                if (prg_valore(riga, "creato", g_prg_creato, sizeof(g_prg_creato))) continue;
                if (prg_valore(riga, "descrizione", descr, sizeof(descr))) continue;
            }
        if (col && nota) { riga[col] = '\0'; ex_textarea_add_line(g_prg_c_nota, riga); }
        close(fd);
    }

    ex_set_text(g_prg_e_nome, g_prg_nome);
    ex_set_text(g_prg_e_creato, g_prg_creato[0] ? g_prg_creato : "(non ancora salvata)");
    ex_set_text(g_prg_c_autore, autore);
    ex_set_text(g_prg_c_vers, vers);
    ex_set_text(g_prg_c_descr, descr);
    ex_textarea_set_unmodified(g_prg_c_nota);
}

static void progetto_scheda_salva(void)
{
    char p[PERC_MAX], riga[PRG_CAMPO_MAX + 32];
    int  fd, i, n;

    progetto_percorso(p);
    fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) { ex_set_text(g_prg_stato, "non riesco a scrivere progetto.txt"); return; }

    sprintf(riga, "nome = %s\n", g_prg_nome);
    write(fd, riga, strlen(riga));
    snprintf(riga, sizeof(riga), "autore = %s\n", ex_get_text(g_prg_c_autore));
    write(fd, riga, strlen(riga));
    snprintf(riga, sizeof(riga), "versione = %s\n", ex_get_text(g_prg_c_vers));
    write(fd, riga, strlen(riga));
    sprintf(riga, "creato = %s\n", g_prg_creato);
    write(fd, riga, strlen(riga));
    snprintf(riga, sizeof(riga), "descrizione = %s\n", ex_get_text(g_prg_c_descr));
    write(fd, riga, strlen(riga));

    write(fd, "\n[nota]\n", 8);
    n = (int)ex_textarea_line_count(g_prg_c_nota);
    for (i = 0; i < n; i++) {
        const char  *r = ex_textarea_line(g_prg_c_nota, (unsigned int)i);
        unsigned int l = (unsigned int)strlen(r);

        if (l) write(fd, r, l);
        write(fd, "\n", 1);
    }
    close(fd);

    ex_set_text(g_prg_stato, "salvato: progetto.txt");
    dico("scheda del progetto salvata");
}

static long proc_prg(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    switch (msg) {
    case EXM_COMMAND:
        if (wp == ID_PR_SALVA) {
            progetto_scheda_salva();
        } else if (wp == ID_PR_CHIUDI) {
            progetto_scheda_salva();
            ex_destroy(f);
            g_prgf = 0;
            principale_ridisegna();
            return 0;
        }
        return 0;

    case EXM_CLOSE:
        /* ! LA X CHIUDE COME «CHIUDI», salvando: e' una scheda di dati, non
         * codice — non c'e' niente da poter rompere restando aggiornati,
         * e chiedere conferma per un'informazione a basso rischio sarebbe
         * una domanda che si impara a schiacciare senza leggerla. */
        progetto_scheda_salva();
        ex_destroy(f);
        g_prgf = 0;
        principale_ridisegna();
        return 0;

    default: break;
    }
    return ex_default_proc(f, msg, wp, lp);
}

static void progetto_scheda_apri(void)
{
    if (g_prog_dir[0] == '\0') { dico("prima apri o crea un progetto"); return; }
    if (g_prgf) { ex_default_proc(g_prgf, EXM_PAINT, 0, 0); return; }

    g_prgf = ex_create("window", "Progetto",
                     EX_CAPTION | EX_BORDER | EX_CLOSEBOX | EX_MODAL,
                     100, 60, 520, 420, 0, 0, proc_prg);
    if (g_prgf == 0) { dico("non riesco ad aprire la scheda del progetto"); return; }

    ex_create("label", "nome:", EX_CHILD, 10, 12, 90, 16, g_prgf, 0, 0);
    g_prg_e_nome = ex_create("label", "", EX_CHILD, 110, 12, 380, 16,
                           g_prgf, 0, 0);

    ex_create("label", "autore:", EX_CHILD, 10, 38, 90, 16, g_prgf, 0, 0);
    g_prg_c_autore = ex_create("textbox", "", EX_CHILD, 110, 34, 380, 22,
                             g_prgf, ID_PR_AUTORE, 0);

    ex_create("label", "versione:", EX_CHILD, 10, 68, 90, 16, g_prgf, 0, 0);
    g_prg_c_vers = ex_create("textbox", "", EX_CHILD, 110, 64, 120, 22,
                           g_prgf, ID_PR_VERS, 0);

    ex_create("label", "creato:", EX_CHILD, 250, 68, 60, 16, g_prgf, 0, 0);
    g_prg_e_creato = ex_create("label", "", EX_CHILD, 310, 68, 180, 16,
                             g_prgf, 0, 0);

    ex_create("label", "descrizione:", EX_CHILD, 10, 98, 90, 16, g_prgf, 0, 0);
    g_prg_c_descr = ex_create("textbox", "", EX_CHILD, 110, 94, 380, 22,
                            g_prgf, ID_PR_DESCR, 0);

    ex_create("header", "Nota", EX_CHILD, 10, 128, 480, 20, g_prgf, 0, 0);
    g_prg_c_nota = ex_create("textarea", "", EX_CHILD, 10, 150, 480, 190,
                           g_prgf, ID_PR_NOTA, 0);

    ex_create("button", "Salva", EX_CHILD, 10, 350, 90, 26,
            g_prgf, ID_PR_SALVA, 0);
    ex_create("button", "Chiudi", EX_CHILD, 108, 350, 90, 26,
            g_prgf, ID_PR_CHIUDI, 0);
    g_prg_stato = ex_create("label", "", EX_CHILD, 10, 384, 480, 16,
                          g_prgf, 0, 0);

    progetto_leggi();
    ex_set_focus(g_prg_c_autore);
    ex_default_proc(g_prgf, EXM_PAINT, 0, 0);
}

/* =============================================================================
 * IL FILE-EDITOR — UN SORGENTE QUALUNQUE, non i tre del disegno
 *
 * ! NON E' LA STESSA FINESTRA DI «Sorgente», ed e' una scelta e non una
 * scorciatoia. La finestra di «Sorgente» conosce esattamente tre nomi —
 * finestra.c, finestra_gen.c, finestra.h — e mezzo programma (gli handler, il
 * salvataggio generato) e' scritto sapendo che sono quelli. Infilarci un
 * quarto nome qualunque vorrebbe dire portare quella certezza dappertutto:
 * ogni punto che oggi scrive `g_ed_nomi[quale]` dovrebbe imparare a gestire
 * anche «non e' uno dei tre». Una finestra a parte, piu' piccola e piu'
 * semplice, costa meno e non rischia di rompere quella che gia' funziona.
 *
 * ! IL COLORITORE SI DECIDE DAL NOME, e si spegne per chi non lo vuole. La
 * stessa area «areacodice» resta in vita da un file all'altro — riaprirla
 * ogni volta vorrebbe dire perdere il posto nel toolkit che gia' non si
 * libera (vedi il perche' in exwin.c) — e se non si azzera il coloritore un
 * file .txt aperto dopo un .c si vede colorato come se fosse C.
 * ============================================================================= */
static ExWindow g_fe_f, g_fe_cod, g_fe_stato, g_fe_tab, g_fe_pos, g_fe_nomi;
static int      g_fe_w = 640, g_fe_h = 460;
static void     fe_posto(void);
static ExWindow g_fe_btn[5];      /* Salva, Cerca, Sostituisci, Chiudi, Apri */
static char       g_fe_nome[64] = "";     /* relativo a <progetto>/src */

/* LE SCHEDE (29 settembre 2026, @EXIDE-SCHEDE): i file aperti, uno per
 * scheda, nell'ordine della barra. ! CAMBIANDO SCHEDA SI SALVA, come fanno le
 * linguette di «Sorgente»: e' la regola di exide, e cosi' non serve tenere
 * in memoria i testi delle schede che aspettano — ognuna si rilegge dal
 * disco quando torna. */
#define FE_MAX 10
static char g_fe_file[FE_MAX][64];
static int  g_fe_n = 0;

static void file_percorso(char *out, const char *nome)
{
    sprintf(out, "%s/src/%s", g_prog_dir, nome);
}

/* (voce 185) the names' column shows only for a language excodice knows */
static int fe_nomi_w(void)
{
    if (!g_fe_nomi || g_fe_c.lingua == EXC_TESTO || g_fe_c.lingua < 0 || g_fe_w < 520) return 0;
    return 160;
}

static void fe_posto(void)
{
    int nw = fe_nomi_w();

    if (!g_fe_f) return;
    if (g_fe_nomi) {
        ex_show(g_fe_nomi, nw > 0);
        if (nw) ex_resize(g_fe_nomi, nw - 4, g_fe_h - 84);
    }
    ex_move(g_fe_cod, 4 + nw, 28);
    ex_resize(g_fe_cod, g_fe_w - 8 - nw, g_fe_h - 84);
}

static int fe_carica(const char *nome)
{
    char p[PERC_MAX], buf[512], riga[300];
    int  fd, n, i;
    unsigned int col = 0;

    file_percorso(p, nome);
    ex_textarea_clear(g_fe_cod);

    fd = open(p, O_RDONLY, 0);
    if (fd < 0) { ex_set_text(g_fe_stato, "il file non c'e'"); return 0; }

    while ((n = (int)read(fd, buf, sizeof(buf))) > 0)
        for (i = 0; i < n; i++) {
            if (buf[i] == '\r') continue;
            if (buf[i] != '\n') {
                if (col + 1 < sizeof(riga)) riga[col++] = buf[i];
                continue;
            }
            riga[col] = '\0';
            col = 0;
            if (!ex_textarea_add_line(g_fe_cod, riga)) goto pieno;
        }
    riga[col] = '\0';
    if (col) ex_textarea_add_line(g_fe_cod, riga);
pieno:
    close(fd);
    ex_textarea_set_unmodified(g_fe_cod);

    strncpy(g_fe_nome, nome, sizeof(g_fe_nome) - 1);
    g_fe_nome[sizeof(g_fe_nome) - 1] = '\0';
    ex_set_title(g_fe_f, nome);
    /* (voce 185) the language from the name: .c .h .bas .java .rs .php .html... */
    codice_lingua(&g_fe_c, excodice_lingua(nome));
    codice_indice(&g_fe_c, cartella_src());
    fe_posto();
    return 1;
}

static int fe_salva(void)
{
    char p[PERC_MAX];
    int  fd;
    unsigned int i, n;

    if (!ex_textarea_is_modified(g_fe_cod)) return 1;

    file_percorso(p, g_fe_nome);
    fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) { ex_set_text(g_fe_stato, "non riesco a scrivere"); return 0; }

    n = ex_textarea_line_count(g_fe_cod);
    for (i = 0; i < n; i++) {
        const char  *r = ex_textarea_line(g_fe_cod, i);
        unsigned int l = (unsigned int)strlen(r);

        if (l) write(fd, r, l);
        write(fd, "\n", 1);
    }
    close(fd);
    ex_textarea_set_unmodified(g_fe_cod);
    ex_set_text(g_fe_stato, "salvato");
    return 1;
}

/* ! SVUOTA VERSO IL DISCO OGNI EDITOR RIMASTO APERTO, e sta qui — non prima,
 * vicino a «Salva con nome» che la chiama — perche' e' qui che «Sorgente» E
 * il file-editor sono gia' tutt'e due dichiarati. Serve a chi copia l'intero
 * progetto: copiare mentre una finestra tiene ancora in memoria una riga non
 * scritta vorrebbe dire portare nella copia la versione VECCHIA. */
static void editori_salva_tutti(void)
{
    if (g_ed)   ed_salva();
    if (g_fe_f) fe_salva();
}

static void fe_apri_altro(void);

static long proc_fe(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    switch (msg) {
    case EXM_TIMER: {
        int ora = codice_tempo(&g_fe_c, cartella_src());

        return posizione_aggiorna(g_fe_cod, g_fe_pos) || ora ? 0 : EX_NO_REDRAW;
    }
    case EXM_CHANGED:
        codice_cambiato(&g_fe_c);
        return EX_NO_REDRAW;
    /* Resized: the code takes the room, the buttons stay under it. */
    case EXM_SIZE: {
        static const int bx[5] = { 4, 102, 200, 318, 416 };
        int w = EX_X(lp), h = EX_Y(lp), i;

        if (w < 520) w = 520;
        if (h < 200) h = 200;
        g_fe_w = w;
        g_fe_h = h;
        ex_resize(g_fe_tab, w - 8, 22);
        fe_posto();
        for (i = 0; i < 5; i++) ex_move(g_fe_btn[i], bx[i], h - 52);
        ex_move(g_fe_stato, 4, h - 20);
        ex_resize(g_fe_stato, w - 10 - POS_W, 16);
        ex_move(g_fe_pos, w - 6 - POS_W, h - 20);
        ex_default_proc(f, EXM_PAINT, 0, 0);
        return EX_NO_REDRAW;
    }
    case EXM_COMMAND:
        switch (wp) {
        case ID_FE_SALVA:  fe_salva(); break;
        case ID_FE_APRI:   fe_apri_altro(); break;
        case ID_FE_NOMI:   codice_vai(&g_fe_c, lp); return 0;
        case ID_FE_TAB:
            if (lp >= 0 && lp < g_fe_n && strcmp(g_fe_file[lp], g_fe_nome) != 0) {
                fe_salva();
                fe_carica(g_fe_file[lp]);
                ex_set_focus(g_fe_cod);
            }
            break;
        case ID_FE_CERCA:  area_cerca(g_fe_cod, g_fe_stato); break;
        case ID_FE_SOSTIT: area_sostituisci(g_fe_cod, g_fe_stato); break;
        case ID_FE_CHIUDI:
            fe_salva();
            codice_stacca(&g_fe_c);
            ex_destroy(f);
            g_fe_f = 0;
            g_fe_n = 0;
            principale_ridisegna();
            return 0;
        default: break;
        }
        return 0;

    /* Le stesse scorciatoie dell'altro editor: chi passa da una finestra
     * all'altra non deve ricordarsi in quale delle due funzionano. Qui non
     * c'e' un menu che le prometta, e proprio per questo vanno scritte nel
     * manuale: una scorciatoia che nessuno annuncia non la trova nessuno. */
    case EXM_KEY:
        if (wp & KBD_MOD_CTRL) {
            switch (wp & KBD_KEY_MASK) {
            case 's': case 'S': fe_salva();                        return 0;
            case 'o': case 'O': fe_apri_altro();                   return 0;
            case 'f': case 'F': area_cerca(g_fe_cod, g_fe_stato);  return 0;
            case 'c': case 'C': ex_textarea_copy(g_fe_cod);           return 0;
            case 'x': case 'X':
                ex_textarea_cut(g_fe_cod);
                ex_default_proc(f, EXM_PAINT, 0, 0);
                return 0;
            case 'v': case 'V':
                ex_textarea_paste(g_fe_cod);
                ex_default_proc(f, EXM_PAINT, 0, 0);
                return 0;
            default: break;
            }
        }
        return 0;

    /* La X di una scheda, o Ctrl+W: si salva quella scelta, e l'ultima
     * che si chiude chiude la finestra. */
    case EXM_TAB_CLOSE: {
        int i = (int)lp, k, era = (strcmp(g_fe_file[i], g_fe_nome) == 0);

        if (i < 0 || i >= g_fe_n) return 0;
        if (era) fe_salva();
        if (g_fe_n == 1) return proc_fe(f, EXM_CLOSE, 0, 0);
        for (k = i; k + 1 < g_fe_n; k++) strcpy(g_fe_file[k], g_fe_file[k + 1]);
        g_fe_n--;
        ex_item_remove(g_fe_tab, (unsigned int)i);
        if (era) fe_carica(g_fe_file[ex_item_get_selected(g_fe_tab)]);
        ex_default_proc(f, EXM_PAINT, 0, 0);
        return 0;
    }

    case EXM_CLOSE:
        fe_salva();
        codice_stacca(&g_fe_c);
        ex_destroy(f);
        g_fe_f = 0;
        g_fe_n = 0;
        principale_ridisegna();
        return 0;

    default: break;
    }
    return ex_default_proc(f, msg, wp, lp);
}

static void file_editor_apri(const char *nome);

/* «Apri...» dentro la finestra: la finestra e' modale, e l'elenco Files non
 * si raggiunge finche' e' aperta — un altro sorgente si sceglie da qui. Solo
 * dentro <progetto>/src, come l'elenco: il nome della scheda e' relativo a
 * li'. */
static void fe_apri_altro(void)
{
    char p[PERC_MAX], src[PERC_MAX];
    size_t l;

    file_percorso(p, g_fe_nome);
    if (!ex_dlg_apri(p, sizeof(p))) return;
    snprintf(src, sizeof(src), "%s/src/", g_prog_dir);
    l = strlen(src);
    if (strncmp(p, src, l) != 0 || !p[l] || strlen(p + l) >= 64) {
        ex_set_text(g_fe_stato, "qui si aprono i sorgenti del progetto (src/)");
        return;
    }
    file_editor_apri(p + l);
}

/* La scheda di `nome`, aggiunta se non c'e'. -1 se la barra e' piena. */
static int fe_scheda(const char *nome)
{
    int i;

    for (i = 0; i < g_fe_n; i++) if (strcmp(g_fe_file[i], nome) == 0) return i;
    if (g_fe_n >= FE_MAX || !ex_item_add(g_fe_tab, nome)) return -1;
    strncpy(g_fe_file[g_fe_n], nome, sizeof(g_fe_file[0]) - 1);
    g_fe_file[g_fe_n][sizeof(g_fe_file[0]) - 1] = '\0';
    return g_fe_n++;
}

/* Apre `nome` (un file dentro <progetto>/src) nel file-editor, in una scheda
 * sua (@EXIDE-SCHEDE); se e' gia' aperto, la sua scheda. Il file di prima si
 * salva prima di cambiare — la stessa regola delle linguette del sorgente
 * principale. */
static void file_editor_apri(const char *nome)
{
    int k;

    if (g_fe_f) {
        k = fe_scheda(nome);
        if (k < 0) {
            char m[80];
            snprintf(m, sizeof(m), "al massimo %d file aperti: chiudine uno", FE_MAX);
            ex_set_text(g_fe_stato, m);
            return;
        }
        if (strcmp(g_fe_nome, nome) != 0) { fe_salva(); fe_carica(nome); }
        ex_item_select(g_fe_tab, (unsigned int)k);
        ex_set_focus(g_fe_cod);
        ex_default_proc(g_fe_f, EXM_PAINT, 0, 0);
        return;
    }

    g_fe_f = ex_create("window", nome,
                     EX_CAPTION | EX_BORDER | EX_CLOSEBOX | EX_MODAL | EX_RESIZABLE,
                     60, 40, 640, 460, 0, 0, proc_fe);
    if (g_fe_f == 0) { dico("non riesco ad aprire il file"); return; }

    g_fe_tab = ex_create("tab", "", EX_CHILD, 4, 4, 632, 22, g_fe_f, ID_FE_TAB, 0);
    ex_items_as_tabs(g_fe_tab, 1);
    g_fe_n = 0;
    g_fe_w = 640;
    g_fe_h = 460;
    g_fe_nomi = ex_create("tree", "", EX_CHILD, 4, 28, 156, 376, g_fe_f, ID_FE_NOMI, 0);
    g_fe_cod = ex_create("codearea", "", EX_CHILD, 4, 28, 632, 376,
                       g_fe_f, 0, 0);
    g_fe_btn[0] = ex_create("button", "Salva", EX_CHILD, 4, 408, 90, 26, g_fe_f, ID_FE_SALVA, 0);
    g_fe_btn[1] = ex_create("button", "Cerca", EX_CHILD, 102, 408, 90, 26, g_fe_f, ID_FE_CERCA, 0);
    g_fe_btn[2] = ex_create("button", "Sostituisci", EX_CHILD, 200, 408, 110, 26,
                          g_fe_f, ID_FE_SOSTIT, 0);
    g_fe_btn[3] = ex_create("button", "Chiudi", EX_CHILD, 318, 408, 90, 26, g_fe_f, ID_FE_CHIUDI, 0);
    g_fe_btn[4] = ex_create("button", "Apri...", EX_CHILD, 416, 408, 90, 26, g_fe_f, ID_FE_APRI, 0);
    g_fe_stato = ex_create("label", "", EX_CHILD, 4, 440, 630 - POS_W, 16, g_fe_f, 0, 0);
    g_fe_pos = ex_create("label", "", EX_CHILD, 634 - POS_W, 440, POS_W, 16, g_fe_f, 0, 0);
    ex_textarea_set_line_numbers(g_fe_cod, 1);
    codice_attacca(&g_fe_c, g_fe_cod, g_fe_nomi, EXC_TESTO);
    ex_notify_changes(g_fe_f, 1);
    ex_set_timer(g_fe_f, 200);

    fe_scheda(nome);
    fe_carica(nome);
    ex_set_focus(g_fe_cod);
    ex_default_proc(g_fe_f, EXM_PAINT, 0, 0);
}

/* =============================================================================
 * LA FINESTRA FILES — i sorgenti del progetto, un doppio clic e si aprono
 *
 * ! SCOPE: SOLO <progetto>/src, non tutto l'albero. E' il posto dove stanno i
 * sorgenti veri, ed e' l'unica lettura di «files» compatibile con «un doppio
 * clic apre come sorgente» — un doppio clic su un file .o dentro obj/ non
 * aprirebbe niente di leggibile. Chi vuole vedere anche bin/ e obj/ ha
 * «Directory», qui accanto, che mostra tutto.
 * ============================================================================= */
#define FL_MAX      64
#define FL_NOME_MAX 64

static ExWindow   g_flf, g_fl_lista;
static char         g_fl_nome[FL_MAX][FL_NOME_MAX];
static unsigned int g_fl_n;

static void files_mostra(void)
{
    char         srcdir[PERC_MAX], riga[80];
    DirEntry     v[8];
    int          start = 0, n, i;
    unsigned int dim[FL_MAX];

    sprintf(srcdir, "%s/src", g_prog_dir);
    ex_list_clear(g_fl_lista);
    g_fl_n = 0;

    while ((n = listdir_from(srcdir, v, 8, start)) > 0) {
        for (i = 0; i < n && g_fl_n < FL_MAX; i++) {
            if (v[i].is_dir) continue;      /* qui si aprono file, non cartelle */
            if (v[i].name[0] == '.' && v[i].name[1] == '\0') continue;
            strncpy(g_fl_nome[g_fl_n], v[i].name, FL_NOME_MAX - 1);
            g_fl_nome[g_fl_n][FL_NOME_MAX - 1] = '\0';
            dim[g_fl_n] = v[i].size;
            g_fl_n++;
        }
        start += n;
        if (n < 8) break;
    }

    for (i = 0; i < (int)g_fl_n; i++) {
        sprintf(riga, "%-40s %8u", g_fl_nome[i], dim[i]);
        ex_list_add(g_fl_lista, riga);
    }
    if (g_fl_n == 0) ex_list_add(g_fl_lista, "(src/ e' vuota)");
}

static long proc_fl(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    switch (msg) {
    case EXM_COMMAND:
        if (wp == ID_FL_ELENCO) {
            unsigned int k = ex_list_get_selected(g_fl_lista);

            /* ! SOLO IL DOPPIO CLIC O L'INVIO APRONO, come in ogni lista di
             * questo toolkit — EX_IS_OPEN(lp). Una riga scelta con le frecce
             * non deve gia' aprire un file: chi scorre l'elenco per leggere i
             * nomi non sta chiedendo di aprirli tutti uno per uno. */
            if (EX_IS_OPEN(lp) && k < g_fl_n) file_editor_apri(g_fl_nome[k]);
        } else if (wp == ID_FL_CHIUDI) {
            ex_destroy(f);
            g_flf = 0;
            principale_ridisegna();
            return 0;
        }
        return 0;

    case EXM_CLOSE:
        ex_destroy(f);
        g_flf = 0;
        principale_ridisegna();
        return 0;

    default: break;
    }
    return ex_default_proc(f, msg, wp, lp);
}

static void files_apri(void)
{
    if (g_prog_dir[0] == '\0') { dico("prima apri o crea un progetto"); return; }
    if (g_flf) { files_mostra(); ex_default_proc(g_flf, EXM_PAINT, 0, 0); return; }

    g_flf = ex_create("window", "Files",
                    EX_CAPTION | EX_BORDER | EX_CLOSEBOX | EX_MODAL,
                    140, 90, 420, 340, 0, 0, proc_fl);
    if (g_flf == 0) { dico("non riesco ad aprire la finestra dei file"); return; }

    ex_create("label", "doppio clic per aprire un sorgente:", EX_CHILD,
            10, 10, 400, 16, g_flf, 0, 0);
    g_fl_lista = ex_create("list", "", EX_CHILD, 10, 32, 396, 250,
                         g_flf, ID_FL_ELENCO, 0);
    ex_create("button", "Chiudi", EX_CHILD, 10, 292, 100, 26,
            g_flf, ID_FL_CHIUDI, 0);

    files_mostra();
    ex_default_proc(g_flf, EXM_PAINT, 0, 0);
}

/* =============================================================================
 * LA VOCE DIRECTORY — tutto l'albero, comprese le cose che non sono sorgenti
 *
 * ! NON SI RISCRIVE UN SECONDO FILE MANAGER, SE C'E' GIA' QUELLO VERO. exide
 * sa disegnare rettangoli e liste, non copiare, spostare o cancellare file in
 * sicurezza — filemgr lo sa gia' fare, con la sua stessa struttura ad albero
 * piu' elenco che la voce Directory promette. Riscriverlo qui dentro sarebbe
 * la stessa copia che l'esistenza delle librerie condivise serve a togliere,
 * solo fatta di sorgente invece che di .so.
 *
 * ! SI PASSA LA DIRECTORY DEL PROGETTO COME ARGOMENTO, non si apre sulla
 * radice: filemgr accetta gia' un percorso di partenza (lo stesso argomento
 * che usa chi lo avvia dal menu Applicazioni), e chi ha chiesto «Directory»
 * voleva vedere il SUO progetto, non ripartire da /.
 * ============================================================================= */
static void directory_apri(void)
{
    static const char *const dove[] = {
        "/exwin/bin/filemgr",
        "/cdrom/exwin/bin/filemgr"
    };
    int k;

    if (g_prog_dir[0] == '\0') { dico("prima apri o crea un progetto"); return; }

    for (k = 0; k < 2; k++) {
        char *av[3];

        av[0] = (char *)dove[k];
        av[1] = g_prog_dir;
        av[2] = 0;
        if (spawn_ex(av[0], av, environ, 0, 0) >= 0) {
            dico("file manager aperto sulla directory del progetto");
            return;
        }
    }
    dico("non trovo filemgr (ne' in /exwin ne' in /cdrom/exwin)");
}

/* =============================================================================
 * LA SHELL NELLA DIRECTORY DEL PROGETTO
 *
 * ! LA DIRECTORY SI CAMBIA PRIMA DI CREARE IL CONTROLLO, e non si passa al
 * terminale: il controllo «terminale» avvia il programma che ha per titolo, e
 * quel programma nasce nella directory di chi lo crea. Un argomento in piu' nel
 * protocollo servirebbe a fare quel che un chdir fa gia'.
 * ============================================================================= */
static void shell_progetto(void)
{
#define ft g_sh_f
#define t  g_sh_t

    if (g_prog_dir[0] == '\0') { dico("prima apri o crea un progetto"); return; }
    if (ft) { ex_default_proc(ft, EXM_PAINT, 0, 0); return; }

    if (chdir(g_prog_dir) != 0) { dico("non riesco a entrare nel progetto"); return; }

    ft = ex_create("window", "Shell del progetto",
                 EX_CAPTION | EX_BORDER | EX_CLOSEBOX | EX_RESIZABLE, 80, 60, 648, 408, 0, 0, proc_uno);
    if (ft == 0) { dico("non riesco ad aprire la shell"); return; }

    t = ex_create("terminal", "/bin/sh", EX_CHILD, 2, 2, 644, 404, ft, 0, 0);
    if (t == 0) {
        ex_destroy(ft);
        ft = 0;
        dico("la shell non parte");
        return;
    }
    ex_default_proc(ft, EXM_PAINT, 0, 0);
    dico("shell aperta nella directory del progetto");
}
#undef ft
#undef t

/* =============================================================================
 * LA PROCEDURA DELLA FINESTRA
 * ============================================================================= */
static int g_trascina = 0;
static int g_tras_dx, g_tras_dy;
/* (EXIDE002) the group drag: where each chosen one and the mouse were at the
 * start, and which control the grid snaps (the one that was clicked) */
static int g_tras_x0[CTRL_MAX], g_tras_y0[CTRL_MAX];
static int g_tras_mx, g_tras_my, g_tras_rif = -1;

static void tras_comincia(int k, int x, int y)
{
    int i;

    for (i = 0; i < CTRL_MAX; i++) { g_tras_x0[i] = g_ctrl[i].x; g_tras_y0[i] = g_ctrl[i].y; }
    g_tras_mx  = x;
    g_tras_my  = y;
    g_tras_rif = k;
}

/* The chosen ones moved by (dx, dy) from where they were (x0, y0), the group
 * kept inside the form as one rectangle. 1 if something moved. */
static int scelti_sposta(const int *x0, const int *y0, int dx, int dy)
{
    int i, minx = 1 << 30, miny = 1 << 30, maxx = -(1 << 30), maxy = -(1 << 30), mosso = 0;

    scelti_norm();
    if (!g_scelti) return 0;
    for (i = 0; i < CTRL_MAX; i++) {
        if (!SCELTO(i)) continue;
        if (x0[i] < minx) minx = x0[i];
        if (y0[i] < miny) miny = y0[i];
        if (x0[i] + g_ctrl[i].w > maxx) maxx = x0[i] + g_ctrl[i].w;
        if (y0[i] + g_ctrl[i].h > maxy) maxy = y0[i] + g_ctrl[i].h;
    }
    if (maxx + dx > forma()->w) dx = forma()->w - maxx;
    if (maxy + dy > forma()->h) dy = forma()->h - maxy;
    if (minx + dx < 0) dx = -minx;
    if (miny + dy < 0) dy = -miny;
    for (i = 0; i < CTRL_MAX; i++) {
        if (!SCELTO(i)) continue;
        if (g_ctrl[i].x != x0[i] + dx || g_ctrl[i].y != y0[i] + dy) mosso = 1;
    }
    if (!mosso) return 0;
    if (!g_tras_segnato) { istante_segna(); g_tras_segnato = 1; }
    for (i = 0; i < CTRL_MAX; i++) {
        if (!SCELTO(i)) continue;
        g_ctrl[i].x = x0[i] + dx;
        g_ctrl[i].y = y0[i] + dy;
    }
    g_sporco = 1;
    return 1;
}

static void tela_rifai(void)
{
    disegna_tela_solo();
    ex_update_rect(g_f, TELA_X, TELA_Y, TELA_W, TELA_H);
}

static void tela_clic(int x, int y, int doppio, unsigned int mods)
{
    int ox = TELA_X + 8, oy = TELA_Y + 28;
    int k;

    if (x < TELA_X || x >= TELA_X + TELA_W ||
        y < TELA_Y || y >= TELA_Y + TELA_H) return;

    /* ! LE MANIGLIE SI GUARDANO PRIMA DEL CONTROLLO, e non e' un dettaglio
     * d'ordine: stanno a cavallo del bordo, quindi meta' di ognuna cade
     * DENTRO il controllo. Cercando prima il controllo, un clic sull'angolo
     * comincerebbe uno spostamento e la maniglia non si potrebbe prendere
     * mai — con il risultato che le maniglie si vedono e non servono a
     * niente, che e' come stavano fino a oggi. */
    if (!doppio) {
        int man = maniglia_in(x, y);

        if (man >= 0) {
            g_ridim = man;
            g_tras_segnato = 0;
            dico("tira per cambiare la misura");
            return;
        }
    }

    k = ctrl_in(x, y);

    /* (EXIDE002) Ctrl+click adds or takes away one, without dragging */
    if (k >= 0 && !doppio && (mods & KBD_MOD_CTRL)) {
        scelti_norm();
        g_scelti ^= BIT(k);
        if (!SCELTO(k) && g_sel == k) {             /* the first went out */
            int i;

            g_sel = -1;
            for (i = 0; i < CTRL_MAX; i++) if (SCELTO(i)) { g_sel = i; break; }
        } else if (SCELTO(k) && g_sel < 0) g_sel = k;
        if (g_sel >= 0 && !SCELTO(g_sel)) g_scelti |= BIT(g_sel);
        prop_mostra();
        tela_rifai();
        {
            char t[64];

            sprintf(t, "%d controlli scelti", quanti_scelti());
            dico(t);
        }
        return;
    }

    if (k >= 0) {
        scelti_norm();
        if (doppio) {
            g_sel = k; g_scelti = BIT(k);
        } else if (mods & KBD_MOD_SHIFT) {          /* Shift adds him and drags all */
            if (g_sel < 0) g_sel = k;
            g_scelti |= BIT(k) | BIT(g_sel);
        } else if (!SCELTO(k)) {                    /* only him */
            g_sel = k; g_scelti = BIT(k);
        }                                           /* already in: the set is dragged */
        /* ! IL DOPPIO CLIC APRE IL CODICE, e non aggiunge un controllo: chi fa
         * doppio clic su qualcosa che c'e' gia' sta chiedendo di quello, non
         * di uno nuovo. */
        if (doppio) {
            int riga;

            if (g_prog_dir[0] == '\0') { dico("prima apri o crea un progetto"); return; }
            if (!ha_evento(&g_ctrl[k])) {
                dico("questo controllo non ha eventi");
                prop_mostra();
                return;
            }
            if (!progetto_salva()) return;   /* il perche' l'ha gia' detto */
            riga = handler_assicura(&g_ctrl[k]);
            editor_apri(0, riga, 1);
            return;
        }
        g_trascina = 1;
        g_tras_segnato = 0;
        g_tras_dx  = x - (ox + g_ctrl[k].x);
        g_tras_dy  = y - (oy + g_ctrl[k].y);
        tras_comincia(k, x, y);
        prop_mostra();
        if (quanti_scelti() > 1) {
            char t[64];

            sprintf(t, "%d controlli scelti: tirali per spostarli insieme", quanti_scelti());
            dico(t);
        } else
            dico(g_ctrl[k].nome);
        tela_rifai();
        return;
    }

    /* Sul vuoto: se c'e' uno strumento armato si mette li', altrimenti si
     * deseleziona — che e' come si arriva alle proprieta' della maschera. */
    if (g_strum_sel >= 0) {
        int n = aggiungi(g_strum_sel, x - ox, y - oy);

        if (n >= 0) {
            char t[NOME_MAX + 64];

            g_sel = n;
            /* ! POSATO UNO, SI TORNA AL PUNTATORE (4 ottobre 2026, chiesto
             * dall'utente): lo strumento restava armato, e il clic dopo —
             * fatto per scegliere o spostare — metteva un altro controllo
             * dove non lo voleva nessuno. Chi ne vuole un secondo lo sceglie
             * di nuovo dal pannello. */
            g_strum_sel = -1;
            sprintf(t, "%s messo: ora il mouse sceglie e sposta", g_ctrl[n].nome);
            dico(t);
        }
    } else {
        /* (EXIDE002) on the empty form the rubber band starts; with Shift
         * what it catches is added to what was chosen */
        if (!(mods & KBD_MOD_SHIFT)) { g_sel = -1; g_scelti = 0; }
        g_elastico = !doppio;
        g_el_mods  = mods;
        g_el_x1 = g_el_x2 = x - ox;
        g_el_y1 = g_el_y2 = y - oy;
        dico("maschera");
    }
    prop_mostra();
    tela_rifai();
}

/* (EXIDE002) the band let go: the controls it TOUCHES are chosen (as VB),
 * with Alt only those all inside. */
static void elastico_fine(unsigned int mods)
{
    int x1 = g_el_x1 < g_el_x2 ? g_el_x1 : g_el_x2, x2 = g_el_x1 < g_el_x2 ? g_el_x2 : g_el_x1;
    int y1 = g_el_y1 < g_el_y2 ? g_el_y1 : g_el_y2, y2 = g_el_y1 < g_el_y2 ? g_el_y2 : g_el_y1;
    int i, n;

    g_elastico = 0;
    if (x2 - x1 >= 2 || y2 - y1 >= 2) {
        for (i = 0; i < CTRL_MAX; i++) {
            const Ctrl *c = &g_ctrl[i];
            int dentro;

            if (!c->usato || c->form != g_form_sel) continue;
            if (mods & KBD_MOD_ALT)
                dentro = c->x >= x1 && c->y >= y1 && c->x + c->w <= x2 && c->y + c->h <= y2;
            else
                dentro = c->x <= x2 && c->x + c->w >= x1 && c->y <= y2 && c->y + c->h >= y1;
            if (!dentro) continue;
            g_scelti |= BIT(i);
            if (g_sel < 0) g_sel = i;
        }
    }
    n = quanti_scelti();
    prop_mostra();
    tela_rifai();
    if (n > 1) {
        char t[64];

        sprintf(t, "%d controlli scelti", n);
        dico(t);
    } else if (n == 1) dico(g_ctrl[g_sel].nome);
}

/* (EXIDE002) Arrows move the chosen ones by 1 (Shift: the grid), Ctrl+arrows
 * change their size. Held down, they make ONE undo step: the first arrow
 * marks it, the next ones within 600 ms do not. */
static unsigned int g_ultima_freccia = 0;

static void frecce(unsigned int c, unsigned int mods)
{
    int dx = 0, dy = 0, passo = (mods & KBD_MOD_SHIFT) ? GRIGLIA : 1, i;
    unsigned int ora = uptime_ms();
    int x0[CTRL_MAX], y0[CTRL_MAX];

    if (quanti_scelti() == 0) { dico("non c'e' niente di scelto"); return; }
    if (c == KBD_K_LEFT)  dx = -passo;
    if (c == KBD_K_RIGHT) dx =  passo;
    if (c == KBD_K_UP)    dy = -passo;
    if (c == KBD_K_DOWN)  dy =  passo;
    g_tras_segnato = (ora - g_ultima_freccia <= 600u && g_ultima_freccia != 0);
    g_ultima_freccia = ora;

    if (mods & KBD_MOD_CTRL) {
        int cambiato = 0;

        for (i = 0; i < CTRL_MAX; i++) {
            int w, h;

            if (!SCELTO(i)) continue;
            w = g_ctrl[i].w + dx;
            h = g_ctrl[i].h + dy;
            if (w < MISURA_MIN) w = MISURA_MIN;
            if (h < MISURA_MIN) h = MISURA_MIN;
            if (g_ctrl[i].x + w > forma()->w) w = forma()->w - g_ctrl[i].x;
            if (g_ctrl[i].y + h > forma()->h) h = forma()->h - g_ctrl[i].y;
            if (w == g_ctrl[i].w && h == g_ctrl[i].h) continue;
            if (!g_tras_segnato) { istante_segna(); g_tras_segnato = 1; }
            g_ctrl[i].w = w;
            g_ctrl[i].h = h;
            cambiato = 1;
        }
        if (!cambiato) return;
        g_sporco = 1;
    } else {
        for (i = 0; i < CTRL_MAX; i++) { x0[i] = g_ctrl[i].x; y0[i] = g_ctrl[i].y; }
        if (!scelti_sposta(x0, y0, dx, dy)) return;
    }
    prop_mostra();
    tela_rifai();
}

static void scegli_tutti(void)
{
    int i, n;

    g_scelti = 0;
    g_sel = -1;
    for (i = 0; i < CTRL_MAX; i++)
        if (g_ctrl[i].usato && g_ctrl[i].form == g_form_sel) {
            g_scelti |= BIT(i);
            if (g_sel < 0) g_sel = i;
        }
    n = quanti_scelti();
    prop_mostra();
    tela_rifai();
    {
        char t[64];

        sprintf(t, "%d controlli scelti", n);
        dico(t);
    }
}

/* ! TAGLIA E' COPIA PIU' ELIMINA, e si scrive cosi' invece di rifare le due
 * cose: elimina() fotografa gia' per Annulla e dice gia' che l'handler resta
 * in finestra.c. Qui si cambia solo il messaggio, perche' «tolto dal disegno»
 * e «tagliato, incollalo dove vuoi» sono due cose diverse per chi legge. */
static void ctrl_taglia(void);

static void elimina(void)
{
    int i, n;

    if (g_sel < 0 || !g_ctrl[g_sel].usato) { dico("non c'e' niente di scelto"); return; }

    n = quanti_scelti();
    istante_segna();

    /* (EXIDE002) the whole set, one undo step */
    for (i = 0; i < CTRL_MAX; i++)
        if (SCELTO(i) && i != g_sel) g_ctrl[i].usato = 0;
    g_scelti = 0;

    /* ! SI TOGLIE DAL DISEGNO E NON DAL CODICE. L'handler in finestra.c resta
     * dov'e': e' codice scritto a mano, e cancellarlo perche' un rettangolo non
     * c'e' piu' sulla maschera sarebbe la cosa peggiore che questo programma
     * possa fare. Se non serve piu', lo si toglie leggendolo. */
    g_ctrl[g_sel].usato = 0;
    g_sel = -1;
    g_sporco = 1;
    prop_mostra();
    tela_rifai();
    if (n > 1) {
        char t[80];

        sprintf(t, "%d controlli tolti dal disegno (gli handler in finestra.c restano)", n);
        dico(t);
    } else
        dico("controllo tolto dal disegno (l'handler in finestra.c resta)");
}

static void ctrl_taglia(void)
{
    if (g_sel < 0 || !g_ctrl[g_sel].usato) { dico("non c'e' niente di scelto"); return; }

    ctrl_copia();
    elimina();
    dico("tagliato: Incolla lo rimette, anche in un'altra maschera");
}

/* =============================================================================
 * THE MAIN WINDOW, RESIZED (30 September 2026, asked by the user)
 *
 * Tools on the left and properties on the right keep their width; the canvas
 * in the middle takes the rest; everything grows downwards to the status
 * line. The numbers are those of the 780x486 window it starts as, written as
 * distances from the right and bottom edges.
 * ============================================================================= */
static ExWindow g_int_prop, g_btn_applica, g_btn_elimina;

static void finestra_disponi(int w, int h)
{
    if (w < 560) w = 560;
    if (h < 300) h = 300;
    g_tela_w = w - TELA_X - 180;
    g_tela_h = h - 90;
    g_str_h = h - 90;
    ex_move(g_int_prop, w - 174, 24);
    ex_move(g_lst_prop, w - 174, 46);
    ex_resize(g_lst_prop, 168, h - 146);
    ex_move(g_val, w - 174, h - 94);
    ex_move(g_btn_applica, w - 174, h - 68);
    ex_move(g_btn_elimina, w - 86, h - 68);
    ex_move(g_stato, 8, h - 34);
    ex_resize(g_stato, w - 20, 16);
}

static long proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    switch (msg) {
    case EXM_SIZE:
        finestra_disponi(EX_X(lp), EX_Y(lp));
        ex_default_proc(f, EXM_PAINT, 0, 0);
        disegna_tela();
        ex_update(f);
        return EX_NO_REDRAW;
    case EXM_COMMAND:
        switch (wp) {
        case ID_PROPRIETA: {
            char v[64];
            int  k = (int)ex_list_get_selected(g_lst_prop);

            /* Senza controllo scelto l'elenco e' quello della maschera, e i
             * valori vanno letti da li': prop_valore risponderebbe vuoto. */
            if (g_sel < 0 || !g_ctrl[g_sel].usato) { fprop_valore(k, v, sizeof(v)); ex_set_text(g_val, v); }
            else ex_set_text(g_val, prop_valore_casella(k));
            val_segna(k);
            ex_set_focus(g_val);
            break;
        }

        case ID_VALORE:
        case ID_APPLICA:  prop_applica(); break;
        case ID_AUTOAGG:
            g_auto_prop = !g_auto_prop;
            impostazioni_scrivi();
            ex_menu_check(g_menu, ID_AUTOAGG, g_auto_prop);
            dico(g_auto_prop ? "le proprieta' si applicano uscendo dalla casella"
                             : "le proprieta' si applicano col pulsante Applica");
            break;
        case ID_ELIMINA:  elimina();      break;

        /* L'elenco a discesa manda la riga scelta in lp, non l'indice della
         * maschera: fra le due c'e' di mezzo quale posto e' libero. */
        case ID_FORM:       form_scegli(form_da_riga((int)lp)); break;
        case ID_FORM_NUOVA: form_nuova(); break;
        case ID_FORM_TOGLI: form_togli(); break;

        case ID_NUOVO:      progetto_nuovo();  break;
        case ID_APRI:       progetto_apri();   break;
        case ID_SALVA:      progetto_salva();  break;
        case ID_SALVA_COME: {
            char dir[PERC_MAX];

            if (g_prog_dir[0] == '\0') { dico("prima apri o crea un progetto"); break; }
            strncpy(dir, g_prog_dir, PERC_MAX - 1);
            dir[PERC_MAX - 1] = '\0';
            strncat(dir, "-copia", PERC_MAX - strlen(dir) - 1);

            if (ex_dlg_riga("Salva con nome", "nuova directory del progetto:",
                            dir, sizeof(dir)) && dir[0])
                progetto_salva_come(dir);
            break;
        }
        case ID_CHIUDI:
            if (g_sporco && !ex_dlg_conferma("Modifiche non salvate",
                                             "Chiudere il progetto senza "
                                             "salvare?", "Chiudi", "Annulla"))
                break;
            editor_chiudi();
            g_prog_dir[0] = '\0';
            memset(g_ctrl, 0, sizeof(g_ctrl));
            g_sel = -1;
            g_sporco = 0;
            progetto_titolo();
            prop_mostra();
            dico("progetto chiuso");
            break;
        case ID_ESCI:
            if (g_sporco && !ex_dlg_conferma("Modifiche non salvate",
                                             "Uscire senza salvare?",
                                             "Esci", "Annulla")) break;
            ex_quit(0);
            break;

        case ID_SORGENTE:  editor_apri(0, -1, 0);   break;
        case ID_SHELL:     shell_progetto();     break;
        case ID_COMPILA:   compilatore_apri();   break;
        case ID_LIBRERIE:  librerie_apri();      break;
        case ID_PROGETTO:  progetto_scheda_apri(); break;
        case ID_FILES:     files_apri();           break;
        case ID_DIRECTORY: directory_apri();       break;
        case ID_ICONA:     icona_scegli();         break;

        case ID_MANUALE:   manuale();       break;
        case ID_INFO:      informazioni();  break;

        case ID_ANNULLA:  annulla(); break;
        case ID_RIFAI:    rifai();   break;

        /* ! QUI DENTRO COPIA E INCOLLA PARLANO DEL DISEGNO, non del testo, e
         * non e' un'ambiguita': la finestra principale E' il disegnatore. Il
         * testo si copia dentro l'editor, che ha il suo menu e i suoi
         * appunti — quelli di sistema, che portano caratteri. */
        case ID_COPIA:    ctrl_copia();   break;
        case ID_TAGLIA:   ctrl_taglia();  break;
        case ID_INCOLLA:  ctrl_incolla(); break;
        case ID_CANCELLA: elimina();      break;

        case ID_CERCA: case ID_SOSTIT:
            dico("Cerca e Sostituisci lavorano dentro il sorgente");
            break;

        default: break;
        }
        return 0;

    case EXM_MOUSE_DOWN: {
        int x = EX_X(lp), y = EX_Y(lp);
        int st = strumento_a(x, y);

        if (st > -2) {
            g_strum_sel = st;
            if (st < 0) dico("puntatore: clicca un oggetto per sceglierlo, tiralo per spostarlo");
            else {
                char t[80];

                sprintf(t, "%s: clicca sulla maschera per metterlo", g_strum[st].etichetta);
                dico(t);
            }
            disegna_strumenti();
            ex_update(f);
            return EX_NO_REDRAW;
        }

        tela_clic(x, y, 0, wp);
        /* ! ONLY A CLICK ON THE CANVAS takes the keys away from the boxes
         * (30 September 2026). The toolkit sends EXM_MOUSE_DOWN for a click in
         * a text box too, after giving it the focus and placing the caret:
         * taking the focus away here for every click left the property box
         * deaf to the mouse - clicked, no caret, typing went nowhere. */
        if (x >= TELA_X && x < TELA_X + TELA_W && y >= TELA_Y && y < TELA_Y + TELA_H)
            ex_clear_focus(f);
        return 0;
    }

    case EXM_DOUBLE_CLICK:
        tela_clic(EX_X(lp), EX_Y(lp), 1, 0);
        return 0;

    case EXM_MOUSE_MOVE:
        if (g_elastico) {
            int ox = TELA_X + 8, oy = TELA_Y + 28;
            int nx = EX_X(lp) - ox, ny = EX_Y(lp) - oy;

            if (nx != g_el_x2 || ny != g_el_y2) {
                g_el_x2 = nx;
                g_el_y2 = ny;
                tela_rifai();
            }
            return EX_NO_REDRAW;
        }
        if (!g_trascina && g_ridim < 0) {
            int st = strumento_a(EX_X(lp), EX_Y(lp));

            if (st != g_str_sopra) {
                g_str_sopra = st;
                disegna_strumenti();
                ex_update(f);
            }
            return EX_NO_REDRAW;
        }
        if (g_ridim >= 0 && g_sel >= 0 && g_ctrl[g_sel].usato) {
            ridimensiona(EX_X(lp), EX_Y(lp));
            return 0;
        }
        if (g_trascina && g_sel >= 0 && g_ctrl[g_sel].usato &&
            g_tras_rif >= 0 && g_ctrl[g_tras_rif].usato) {
            /* (EXIDE002) the whole set by the same step; the clicked one
             * snaps to the grid as before, the others follow it */
            int r  = g_tras_rif;
            int dx = arrotonda(g_tras_x0[r] + EX_X(lp) - g_tras_mx) - g_tras_x0[r];
            int dy = arrotonda(g_tras_y0[r] + EX_Y(lp) - g_tras_my) - g_tras_y0[r];

            if (scelti_sposta(g_tras_x0, g_tras_y0, dx, dy)) {
                prop_mostra();
                /* ! IL DISEGNO SI RIFA' QUI, e prima non lo faceva nessuno:
                 * EXM_PAINT non arriva da solo mentre si trascina, e il
                 * controllo si vedeva saltare nel posto nuovo solo quando
                 * qualcos'altro faceva ridisegnare la finestra. */
                /* (debug/bug_EXIDE001) only the canvas, and only its
                 * rectangle to the server: 60-100 times a second the whole
                 * window with the tool panel was the flicker on slow PCs */
                disegna_tela_solo();
                ex_update_rect(g_f, TELA_X, TELA_Y, TELA_W, TELA_H);
            }
        }
        return 0;

    case EXM_MOUSE_UP:
        if (g_elastico) elastico_fine(g_el_mods);
        g_trascina = 0;
        g_ridim = -1;
        return 0;

    case EXM_KEY:
        if ((wp & KBD_KEY_MASK) == KBD_K_DEL) { elimina(); return 0; }
        /* (EXIDE002) the keyboard on the canvas */
        {
            unsigned int c = wp & KBD_KEY_MASK;

            if (c == KBD_K_LEFT || c == KBD_K_RIGHT || c == KBD_K_UP || c == KBD_K_DOWN) {
                frecce(c, wp);
                return 0;
            }
            if (c == 27) {                          /* Esc: back to the form */
                g_sel = -1;
                g_scelti = 0;
                prop_mostra();
                tela_rifai();
                dico("maschera");
                return 0;
            }
        }

        /* ! LE SCORCIATOIE SCRITTE NEL MENU ADESSO FANNO QUALCOSA. Erano
         * etichette e basta — il menu prometteva Ctrl+S dal primo giorno e
         * premerlo non salvava — e per Annulla la scorciatoia conta piu' che
         * per gli altri: si annulla subito dopo aver sbagliato, con la mano
         * ancora sulla tastiera, non aprendo un menu.
         *
         * Ctrl+A arriva come 'a' | KBD_MOD_CTRL (vedi kbd_proto.h); si guarda
         * anche la maiuscola perche' con il Bloc Maiusc acceso arriva quella. */
        if (wp & KBD_MOD_CTRL) {
            switch (wp & KBD_KEY_MASK) {
            case 'a': case 'A': scegli_tutti();   return 0;
            case 'z': case 'Z': annulla();        return 0;
            case 'y': case 'Y': rifai();          return 0;
            case 'c': case 'C': ctrl_copia();     return 0;
            case 'x': case 'X': ctrl_taglia();    return 0;
            case 'v': case 'V': ctrl_incolla();   return 0;
            case 's': case 'S': progetto_salva(); return 0;
            case 'n': case 'N': progetto_nuovo(); return 0;
            case 'o': case 'O': progetto_apri();  return 0;
            case 'q': case 'Q': ex_quit(0);       return 0;
            default: break;
            }
        }
        return 0;

    case EXM_PAINT:
        ex_default_proc(f, EXM_PAINT, 0, 0);
        disegna_tela();
        ex_update(f);
        return 0;

    case EXM_CLOSE:
        if (g_sporco && !ex_dlg_conferma("Modifiche non salvate",
                                         "Uscire senza salvare?",
                                         "Esci", "Annulla")) return 0;
        ex_quit(0);
        return 0;

    default: break;
    }
    return ex_default_proc(f, msg, wp, lp);
}

int main(int argc, char **argv)
{
    ExMsg m;
    int   i;

    /* ! LA MASCHERA PRINCIPALE ESISTE DA PRIMA DEL PROGETTO. Senza, exide
     * appena aperto disegnerebbe una finestra 0x0 senza titolo: si apre
     * SEMPRE su un disegno, anche quando non c'e' niente da salvare. */
    form_azzera(&g_form[0], "principale", "Finestra");
    cc_radice_scegli();

    g_f = ex_create("window", "EX-IDE - nessun progetto",
                  EX_CAPTION | EX_BORDER | EX_CLOSEBOX | EX_RESIZABLE, 4, 24, 780, 486, 0, 0, proc);
    if (g_f == 0) {
        printf("exide: il server a finestre non risponde.\n");
        printf("       Avvialo con:  exwin\n");
        return 1;
    }

    g_menu = ex_menu_bar(g_f);
    ex_menu_add_item(g_menu, "File", "Nuovo progetto\tCtrl+N", ID_NUOVO);
    ex_menu_add_item(g_menu, "File", "Apri...\tCtrl+O",        ID_APRI);
    ex_menu_add_item(g_menu, "File", "Salva\tCtrl+S",          ID_SALVA);
    ex_menu_add_item(g_menu, "File", "Salva con nome...",      ID_SALVA_COME);
    ex_menu_add_item(g_menu, "File", "Chiudi",                 ID_CHIUDI);
    ex_menu_add_item(g_menu, "File", "-",                      0);
    ex_menu_add_item(g_menu, "File", "Esci\tCtrl+Q",           ID_ESCI);

    ex_menu_add_item(g_menu, "Modifica", "Annulla\tCtrl+Z", ID_ANNULLA);
    ex_menu_add_item(g_menu, "Modifica", "Rifai\tCtrl+Y",   ID_RIFAI);
    ex_menu_add_item(g_menu, "Modifica", "-",               0);
    ex_menu_add_item(g_menu, "Modifica", "Copia\tCtrl+C",   ID_COPIA);
    ex_menu_add_item(g_menu, "Modifica", "Incolla\tCtrl+V", ID_INCOLLA);
    ex_menu_add_item(g_menu, "Modifica", "Taglia\tCtrl+X",  ID_TAGLIA);
    ex_menu_add_item(g_menu, "Modifica", "Cancella",        ID_CANCELLA);
    ex_menu_add_item(g_menu, "Modifica", "-",               0);
    ex_menu_add_item(g_menu, "Modifica", "Cerca\tCtrl+F",   ID_CERCA);
    ex_menu_add_item(g_menu, "Modifica", "Sostituisci",     ID_SOSTIT);

    ex_menu_add_item(g_menu, "Strumenti", "Sorgente",    ID_SORGENTE);
    ex_menu_add_item(g_menu, "Strumenti", "Shell",       ID_SHELL);
    ex_menu_add_item(g_menu, "Strumenti", "Compilatore", ID_COMPILA);
    ex_menu_add_item(g_menu, "Strumenti", "Librerie",    ID_LIBRERIE);
    ex_menu_add_item(g_menu, "Strumenti", "Files",       ID_FILES);
    ex_menu_add_item(g_menu, "Strumenti", "Directory",   ID_DIRECTORY);
    ex_menu_add_item(g_menu, "Strumenti", "-",           0);
    ex_menu_add_item(g_menu, "Strumenti", "Icona del controllo...", ID_ICONA);
    ex_menu_add_item(g_menu, "Strumenti", "Progetto",    ID_PROGETTO);
    ex_menu_add_item(g_menu, "Strumenti", "-",           0);
    ex_menu_add_item(g_menu, "Strumenti", "Autoaggiorna Proprieta", ID_AUTOAGG);
    impostazioni_leggi();
    ex_menu_check(g_menu, ID_AUTOAGG, g_auto_prop);

    ex_menu_add_item(g_menu, "Aiuto", "Manuale",          ID_MANUALE);
    ex_menu_add_item(g_menu, "Aiuto", "Informazioni su",  ID_INFO);

    ex_create("header", "Strumenti", EX_CHILD, 6, 24, 152, 20, g_f, 0, 0);
    /* Il pannello lo disegna disegna_strumenti(): qui si aprono solo le icone
     * di chi ne ha messe in /exwin/icon/strumenti. */
    g_font_nota = ex_font_find(EX_FAMILY_SANS, 11, 0, 0);
    for (i = 0; i < STRUM_N; i++) g_str_ic[i] = icona_strumento(i);

    /* ! LA STRISCIA SOPRA LA TELA ERA VUOTA, ed e' esattamente larga quanto
     * la tela: 436 pixel fra il pannello degli strumenti e quello delle
     * proprieta'. L'elenco delle maschere sta li' perche' e' li' che si
     * guarda quando ci si chiede «quale sto disegnando» — sopra il disegno,
     * non in un menu che bisogna aprire per sapere la risposta. */
    g_cmb_form = ex_create("combo", "", EX_CHILD, TELA_X, 24, 256, 22,
                         g_f, ID_FORM, 0);
    ex_create("button", "Nuova", EX_CHILD, TELA_X + 262, 24, 84, 22,
            g_f, ID_FORM_NUOVA, 0);
    ex_create("button", "Togli", EX_CHILD, TELA_X + 350, 24, 84, 22,
            g_f, ID_FORM_TOGLI, 0);

    g_int_prop = ex_create("header", "Proprieta'", EX_CHILD, 606, 24, 168, 20,
                         g_f, 0, 0);
    g_lst_prop = ex_create("list", "", EX_CHILD, 606, 46, 168, 340,
                         g_f, ID_PROPRIETA, 0);
    g_val = ex_create("textbox", "", EX_CHILD, 606, 392, 168, 22, g_f, ID_VALORE, 0);
    g_btn_applica = ex_create("button", "Applica", EX_CHILD, 606, 418, 80, 24,
                            g_f, ID_APPLICA, 0);
    g_btn_elimina = ex_create("button", "Elimina", EX_CHILD, 694, 418, 80, 24,
                            g_f, ID_ELIMINA, 0);

    g_stato = ex_create("label", "", EX_CHILD, 8, 452, 760, 16, g_f, 0, 0);

    /* Un argomento e' la directory di un progetto da aprire subito. */
    if (argc >= 2) {
        /* a relative path is the shell's, before we move to home */
        if (argv[1][0] != '/' && getcwd(g_prog_dir, PERC_MAX - 1)) {
            unsigned int l = (unsigned int)strlen(g_prog_dir);

            if (l && g_prog_dir[l - 1] != '/' && l + 1 < PERC_MAX) g_prog_dir[l++] = '/';
            g_prog_dir[l] = '\0';
            strncat(g_prog_dir, argv[1], PERC_MAX - l - 1);
        } else {
            strncpy(g_prog_dir, argv[1], PERC_MAX - 1);
        }
        g_prog_dir[PERC_MAX - 1] = '\0';
        if (!dis_carica()) g_prog_dir[0] = '\0';
        storia_azzera();
    }

    /* ! IT WORKS FROM THE USER'S PROFILE, as every program of the desktop
     * (voce 124; 30/11/2026, the user: exide started its searches from "/"
     * when launched from a shell sitting there) */
    {
        const char *casa = getenv("HOME");

        if (casa && casa[0] && chdir(casa) != 0) { /* stays where it is */ }
    }

    progetto_titolo();
    form_mostra();
    prop_mostra();
    dico(g_prog_dir[0] ? "progetto aperto"
                       : "File > Nuovo progetto per cominciare");

    principale_ridisegna();

    while (ex_get_message(&m)) { auto_controlla(); ex_dispatch(&m); }
    return 0;
}
