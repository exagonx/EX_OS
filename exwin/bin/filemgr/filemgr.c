/* =============================================================================
 * exwin/bin/filemgr/filemgr.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Il file manager, a due aree
 *
 *     /exwin/bin/filemgr [DIRECTORY]
 *
 *     +---------------------------------------------------------------+
 *     | File   Comandi   Info                                         |
 *     +----------------+----------------------------------------------+
 *     | Cartelle       |[Nome ^][Tipo][Dimensione][Data]              |
 *     +----------------+----------------------------------------------+
 *     | - /            | bin         <DIR>          -  2026-09-16 18:10|
 *     |   + bin        | dev         <DIR>          -  2026-09-16 18:10|
 *     |   - exwin      | leggimi.txt <FILE>      1024  2026-09-14 09:02|
 *     |     + bin      |                                              |
 *     +----------------+----------------------------------------------+
 *     | /exwin  -  4 voci                                             |
 *     +---------------------------------------------------------------+
 *
 * ! LE COLONNE SI ORDINANO CLICCANDO L'INTESTAZIONE. Un clic sceglie la
 * colonna, un secondo clic sulla stessa rovescia il verso, e la freccia
 * nell'etichetta dice qual e' — perche' «per che cosa e' ordinato» e «in che
 * verso» sono due domande, e la seconda senza indizi si risponde indovinando.
 *
 * ! E IL VERSO SE LO RICORDA OGNI COLONNA PER CONTO SUO. Chi ordina per data
 * vuole il piu' recente in cima, chi ordina per nome vuole la A: un verso solo
 * per tutte costringerebbe a due clic ogni volta che si cambia colonna.
 *
 * ! LA DATA E' QUELLA DI MODIFICA, e quella di creazione non c'e'. Non e' una
 * scelta di questo programma: la voce di directory che FAT, ext2 e ISO 9660
 * consegnano al VFS tiene UNA coppia data/ora, e `struct stat` infatti pone
 * st_ctime e st_atime uguali a st_mtime, dichiarandolo. Mostrare lo stesso
 * numero sotto due intestazioni diverse sarebbe peggio che mostrarne uno.
 *
 * ! A SINISTRA C'E' DOVE SI E', A DESTRA COSA C'E'. Con una lista sola le due
 * domande si rispondono a turno: per sapere dov'e' un file bisogna risalire, e
 * risalendo si perde di vista il file. E' la ragione per cui ogni file manager
 * mai scritto ha due aree, e non e' una questione di gusto.
 *
 * ! L'ALBERO NON E' UN CONTROLLO NUOVO DEL TOOLKIT, E' UNA LISTA CON DENTRO
 * L'INDENTAZIONE. Un «controllo albero» vorrebbe dire nodi, figli, un modello
 * da tenere aggiornato e un disegno tutto suo dentro exwin.so — cioe' un pezzo
 * di toolkit che UNA sola applicazione usa. Qui l'albero e' un vettore di nodi
 * in ORDINE DI VISUALIZZAZIONE: espandere vuol dire infilare i figli subito
 * dopo il padre, chiudere vuol dire toglierli. La lista non sa che sia un
 * albero, e non deve saperlo.
 *
 * ! I FILE SI SEGNANO CON LA BARRA SPAZIATRICE, e un comando agisce sui
 * segnati — o, se non ce n'e' nessuno, sulla riga dove sta il cursore. E'
 * UNA regola sola, non due modi di lavorare: chi non ha mai premuto la barra
 * continua a usare il programma come prima senza accorgersi che e' cambiato.
 *
 * ! E IL SEGNO NON E' UN CONTROLLO NUOVO DEL TOOLKIT. Una lista che sappia
 * tenere piu' righe scelte vorrebbe dire un modello di selezione, un disegno
 * suo e un'ABI in piu' da tenere ferma dentro exwin.so, per una cosa che UNA
 * sola applicazione usa. Qui il segno e' un carattere nella colonna 0 della
 * riga — che la riga la impagina gia' questo programma. Stessa scelta
 * dell'albero, che e' una lista con dentro l'indentazione.
 *
 * ! E IL PERCORSO DI UN NODO SI RICOSTRUISCE ALL'INDIETRO, senza puntatori al
 * padre. Con l'inserimento e la rimozione in mezzo al vettore, un indice del
 * padre sarebbe da correggere in tutti i nodi ogni volta — cioe' il difetto
 * che aspetta. Il livello, invece, non cambia mai: risalire cercando il primo
 * nodo di livello minore e' O(n) e non si puo' sbagliare.
 * ============================================================================= */

#include "libc.h"
#include "exwin.h"
#include "exdlg.h"
#include "exinfo.h"
#include "kbd_proto.h"
#include "sys/statvfs.h"

/* +0.001 a ogni modifica: `filemgr -version` la stampa. Vedi EX_VERSIONE in libc.h. */
#define VERSIONE_APP "0.020"   /* 0.020: lo spazio dei dischi scelti nella barra in basso (voce 156); 0.019: la cartella dell'albero sotto le righe trascinate si accende (voce 127); selezione col rettangolo dal vuoto e dalle colonne Tipo, Dimensione, Data (voce 129); 0.018: Esegui ed Esegui nella shell nel tasto destro (voce 146) */
EX_VERSIONE("filemgr", VERSIONE_APP);

#define VOCI_INIZIO 512     /* rows of a folder: the first, then doubling (0.014) */
#define NODI_MAX    128
#define PERC_MAX    192
#define PROFONDITA  8       /* quanto in giu' vanno copia ricorsiva e ricerca */

#define FIN_W       740
#define FIN_H       466     /* 0.019: +26 for the tool bar, the lists as tall as before */
#define MENU_H      20
/* (0.019, voce 128) the tool bar under the menu: the areas start under both */
#define BARRA_H     26
#define CIMA        (MENU_H + BARRA_H)
/* (0.020, voce 156) a second line under the status for the disks, only
 * when some are chosen: one line held the folder and one disk at 740 px */
#define BASSO       (g_dischi_n ? 42 : 24)
/* ! LA LARGHEZZA DELL'ALBERO E' UNA VARIABILE (9 ottobre 2026): il separatore
 * fra le due aree si trascina. ALBERO_W resta il nome che tutto il file usa -
 * intestazione compresa - cosi' chi sposta il separatore sposta anche quella.
 * Si salva in $HOME/.exwin/config/filemgr.cfg. */
#define ALBERO_W0     210
#define ALBERO_W_MIN  100
#define ELENCO_W_MIN  220
#define SEPARA_W      6       /* la fessura fra le due liste: la presa */
static int g_albero_w = ALBERO_W0;
#define ALBERO_W    g_albero_w
#define INTEST_H     18     /* la fascia dei pulsanti sopra le due aree */

/* =============================================================================
 * LE COLONNE DELL'ELENCO, IN CARATTERI
 *
 * ! SONO L'UNICA DEFINIZIONE DEL FORMATO, e da loro discendono SIA la riga SIA
 * i pulsanti dell'intestazione. Scritte due volte — una nello sprintf e una
 * nelle coordinate dei pulsanti — si scollerebbero alla prima colonna
 * allargata, e il sintomo sarebbe un'intestazione che indica la colonna
 * sbagliata: cioe' una bugia, non un disallineamento estetico.
 *
 * ! LA LISTA DEL TOOLKIT DISEGNA A PASSO FISSO di 8 pixel (LISTA_CAR_W in
 * lib/exwin/exwin.c) e tiene 64 byte per riga (LISTA_TESTO_MAX). Il totale qui
 * sotto e' 62 caratteri piu' lo zero: ci sta, e non di misura per caso —
 * FIN_W e ALBERO_W sono stati scelti perche' ci stesse.
 *
 *     ' ' nome(24) ' ' tipo(6) ' ' dimensione(12) ' ' data(10) ' ' ora(5)
 *
 * ! LA COLONNA «dimensione» E' PIU' LARGA DEL NUMERO PIU' LUNGO, e non per il
 * numero: e' per l'INTESTAZIONE. Con dieci caratteri il pulsante era largo
 * esattamente quanto «Dimensione», e la freccia del verso — due caratteri in
 * piu' — finiva tagliata. L'indicazione del verso spariva proprio sulla
 * colonna appena scelta.
 * ============================================================================= */
/* ! LA COLONNA 0 E' IL SEGNO, ED ERA GIA' LI' A NON FAR NIENTE: la riga
 * comincia con uno spazio (C_NOME_X vale 1) perche' il nome non tocchi il
 * bordo. Il segno ci sta dentro senza spostare niente, senza togliere un
 * carattere al nome e senza che l'intestazione debba saperlo. */
#define C_SEGNO_X    0
#define C_NOME_X     1
#define C_NOME_W    24
#define C_TIPO_X    26
#define C_TIPO_W     6
#define C_DIM_X     33
#define C_DIM_W     12
#define C_DATA_X    46
#define C_DATA_W    10
#define C_ORA_X     57
#define C_ORA_W      5
#define RIGA_CAR    (C_ORA_X + C_ORA_W)     /* 62 */

/* Quanto e' larga l'area dell'elenco, in pixel, perche' le 62 colonne ci
 * stiano: due margini da 4 come li mette la lista, piu' il testo. */
#define ELENCO_W    (RIGA_CAR * 8 + 8 + LISTA_ICONE_W)

/* ! LO SPAZIO DELLE ICONE SI RISERVA SEMPRE, anche quando le icone non ci
 * sono. La corsia della lista e' larga due caratteri (lib/exwin: le righe si
 * indentano solo se almeno una ha l'icona), e l'elenco deve poter mostrare le
 * sue sessantadue colonne in tutt'e due i casi: senza questi sedici pixel, il
 * giorno che le icone vengono installate l'ultima colonna finirebbe fuori dal
 * bordo. Sedici pixel di margine a destra quando non servono si notano meno. */
#define LISTA_ICONE_W  16

/* ! LE COORDINATE DELL'INTESTAZIONE ESCONO DALLE STESSE COSTANTI DELLE RIGHE,
 * e stanno qui perche' servono in DUE posti: a crearla e a spostarla quando la
 * lista apre la corsia delle icone. C_NOME_X e compagni sono in caratteri; la
 * lista disegna a passo di 8 pixel e lascia 4 pixel di margine a sinistra.
 *
 * `dal` e' il carattere dove comincia la colonna, `al` quello dove comincia la
 * prossima (RIGA_CAR per l'ultima): cosi' i pulsanti si toccano senza
 * sovrapporsi e senza lasciare buchi. */
#define INT_T0          (ALBERO_W + 10 + 4)
#define INT_X(dal)      (INT_T0 + ((dal) - 1) * 8)
#define INT_W(dal, al)  (((al) - (dal) + 1) * 8)
#define INT_Y           (CIMA + 3)

#define ID_ALBERO    1
#define ID_ELENCO    2

#define ID_APRI      10
#define ID_SU        11
#define ID_AGGIORNA  12
#define ID_ESCI      13
#define ID_SHELL     14   /* 0.017: a shell in the folder shown */

/* ! «Copia» E «Copia directory» ERANO DUE VOCI E ADESSO SONO UNA. Con i segni
 * un gruppo puo' contenere file E cartelle insieme: due comandi che si
 * rifiutano a vicenda («e' una directory: usa l'altro») non avrebbero saputo
 * cosa fare di un gruppo misto. Copia guarda cosa ha davanti, voce per voce. */
#define ID_COPIA     20
#define ID_SPOSTA    21
#define ID_CERCA     22
#define ID_CANCELLA  23
#define ID_SEGNA     24
#define ID_SEGNA_TUTTI  25
#define ID_SEGNA_NIENTE 26
#define ID_NUOVA_DIR    27
#define ID_RINOMINA     28

#define ID_ISTRUZIONI 30
#define ID_INFO       31

/* I pulsanti dell'intestazione: uno per colonna ordinabile. */
#define ID_ORD_NOME   40
#define ID_ORD_TIPO   41
#define ID_ORD_DIM    42
#define ID_ORD_DATA   43

/* Opzioni > Visualizzazione (0.016, voce 114) */
/* (0.019, voce 128) the tool bar */
#define ID_BT_TAGLIA  60
#define ID_BT_COPIA   61
#define ID_BT_INCOLLA 62
#define ID_BT_CANC    63
#define ID_BT_FILE    64
#define ID_BT_DIR     65
#define ID_BT_CERCA   66
#define ID_INDIETRO   67      /* also Alt+Sinistra */
#define ID_AVANTI     68      /* also Alt+Destra */

#define ID_VISUALIZZA 50
#define ID_VIS_NASC   51
#define ID_VIS_EST    52
#define ID_VIS_OK     53
#define ID_VIS_NO     54
#define ID_VISTA_RIGHE   55   /* (0.019, voce 145) the view: details */
#define ID_VISTA_GRANDI  56   /* big icons, 48 px */
#define ID_VISTA_PICCOLE 57   /* small icons, 16 px */
#define ID_DISCHI     70      /* (0.020, voce 156) Opzioni > Spazio dei dischi... */
#define ID_DSC_LISTA  71
#define ID_DSC_TESTO  72
#define ID_DSC_AGG    73
#define ID_DSC_TOGLI  74
#define ID_DSC_QUI    75
#define ID_DSC_OK     76
#define ID_DSC_NO     77
#define DISCHI_MS     5000    /* a CD put in or taken out shows within 5 s */

/* ! WHAT THE USER SEES, NOT WHAT IS THERE: the two choices change only the
 * rows shown. Copy, move and delete of a folder still take its hidden files,
 * and a name keeps its extension on the disk. Both on by default: until
 * 0.015 everything was shown, and nobody loses a file from sight by updating. */
static int g_vedi_nascosti  = 1;    /* names beginning with "." */
static int g_vedi_estensione = 1;   /* "nota.txt" or "nota" */
/* (0.019, voce 145; the user: one view for the whole file manager) 0 =
 * details in columns, 48 = big icons, 16 = small icons; `vista` in
 * filemgr.cfg */
static int g_vista = 0;

/* A name to leave out of the rows: "." always, ".x" when hidden are hidden.
 * ".." stays: it is the way up. */
static int da_nascondere(const char *n)
{
    if (n[0] != '.') return 0;
    if (n[1] == '\0') return 1;
    if (n[1] == '.' && n[2] == '\0') return 0;
    return !g_vedi_nascosti;
}

#define ORD_NOME  0
#define ORD_TIPO  1
#define ORD_DIM   2
#define ORD_DATA  3

/* -----------------------------------------------------------------------------
 * L'albero, a sinistra
 *
 * ! IL VETTORE E' GIA' L'ORDINE IN CUI SI VEDE. Non c'e' una struttura ad
 * albero da percorrere per disegnarla: c'e' l'elenco delle righe visibili, e
 * il livello di ognuna. E' la stessa rappresentazione che usa la lista del
 * toolkit — una riga di testo per riga — quindi fra il modello e cio' che si
 * vede non c'e' niente da tenere d'accordo.
 * --------------------------------------------------------------------------- */
typedef struct {
    char          nome[DIRENT_NAME_MAX];
    unsigned char liv;          /* 0 = la radice */
    unsigned char aperto;       /* 1 = i figli sono qui sotto */
} Nodo;

static Nodo         g_nodo[NODI_MAX];
static unsigned int g_nodi = 0;

/* =============================================================================
 * L'elenco di destra
 *
 * ! ADESSO SI TIENE TUTTO, NON PIU' SOLO IL FLAG DI DIRECTORY. Prima qui
 * c'erano il nome e «e' una cartella?», e la dimensione viveva in uno `static`
 * dentro leggi(): bastava, perche' la riga si costruiva una volta sola e poi
 * era la lista del toolkit a possederla. Da quando le colonne si possono
 * RIORDINARE cliccando, l'elenco va ricostruito senza tornare sul disco — e
 * per farlo i dati devono stare da qualche parte che non sia la stringa gia'
 * impaginata. Rileggere la directory a ogni clic sarebbe un accesso al disco
 * per un'operazione che non cambia niente di quel che c'e' sul disco.
 * ============================================================================= */
/* ! AS MANY ROWS AS THE FOLDER HAS (filemgr 0.014). Up to 0.013 there were
 * 512, and a folder with more files showed the first 512 without saying so:
 * the others could not be opened, copied or deleted from here. The five
 * columns grow together (voci_posto), doubling. */
static unsigned char  *g_dir_flag = 0;
static char          (*g_nome)[DIRENT_NAME_MAX] = 0;
static unsigned int   *g_dim = 0;
static unsigned int   *g_modo = 0;      /* (0.019, voce 145) st_mode: the icon's type */
static time_t         *g_data = 0;
static unsigned int    g_voci = 0, g_voci_posti = 0;

/* La colonna su cui si ordina, e in che verso. Il verso e' per COLONNA e non
 * uno solo per tutte: chi ordina per data si aspetta il piu' recente in cima,
 * chi ordina per nome si aspetta la A — e ricordarsi il verso di ognuna
 * significa che tornare su una colonna la ritrova come la si era lasciata. */
static int g_ord = ORD_NOME;
static int g_giu[4] = { 0, 0, 0, 1 };   /* 1 = dal piu' grande al piu' piccolo */

static ExWindow g_int_nome, g_int_tipo, g_int_dim, g_int_data;

/* Di quanto l'intestazione e' gia' spostata: vedi intestazione_incolonna(). */
static unsigned int g_int_margine = 0;

static void intestazione_incolonna(void);

/* ! DOPO UNA RICERCA I NOMI SONO PERCORSI INTERI, e va segnato: senza questo
 * l'Invio su un risultato cercherebbe il file dentro la directory corrente,
 * che e' proprio quella in cui non sta. */
static int g_da_ricerca = 0;

/* I segni, uno per voce. Vedi la testata: e' un carattere nella riga, non un
 * controllo nuovo del toolkit. */
static unsigned char *g_segno = 0;

/* The selection being worked on (see set_costruisci), as many as the rows. */
static unsigned int *g_set = 0;
static unsigned int  g_set_n = 0;

/* Room for row n (0-based): every column doubles together. 0 = no memory,
 * and the caller stops there - and says so (g_avviso). */
static int voci_posto(unsigned int n)
{
    unsigned int   posti;
    unsigned char *df, *sg;
    char         (*nm)[DIRENT_NAME_MAX];
    unsigned int  *dm, *st, *md;
    time_t        *dt;

    if (n < g_voci_posti) return 1;
    posti = g_voci_posti ? g_voci_posti * 2u : VOCI_INIZIO;
    while (posti <= n) posti *= 2u;

    /* each realloc keeps its old block if it fails: nothing is lost, and the
     * table size changes only when all of them succeeded */
    df = (unsigned char *)realloc(g_dir_flag, posti);           if (df) g_dir_flag = df;
    sg = (unsigned char *)realloc(g_segno, posti);              if (sg) g_segno = sg;
    nm = (char (*)[DIRENT_NAME_MAX])realloc(g_nome, (size_t)posti * DIRENT_NAME_MAX);
    if (nm) g_nome = nm;
    dm = (unsigned int *)realloc(g_dim, posti * sizeof(unsigned int));  if (dm) g_dim = dm;
    dt = (time_t *)realloc(g_data, posti * sizeof(time_t));            if (dt) g_data = dt;
    st = (unsigned int *)realloc(g_set, posti * sizeof(unsigned int)); if (st) g_set = st;
    md = (unsigned int *)realloc(g_modo, posti * sizeof(unsigned int)); if (md) g_modo = md;
    if (!df || !sg || !nm || !dm || !dt || !st || !md) return 0;

    memset(g_segno + g_voci_posti, 0, posti - g_voci_posti);
    g_voci_posti = posti;
    return 1;
}

static char       g_dir[PERC_MAX] = "/";
static ExWindow g_f, g_stato, g_albero, g_elenco, g_menu;
static ExWindow g_dischi_et;     /* (0.020) the disks' line */
static unsigned int g_dischi_n;  /* how many disks are chosen (voce 156) */
static char       g_avviso[120] = "";

/* =============================================================================
 * I percorsi
 *
 * ! UNA FUNZIONE SOLA CHE ATTACCA UN NOME A UNA DIRECTORY, e non uno strcat
 * scritto a mano ogni volta. Le due cose da sbagliare sono sempre le stesse —
 * la barra doppia quando la directory e' «/», e il traboccamento — e scritte
 * in sei punti si sbagliano in almeno uno.
 * ============================================================================= */
/* =============================================================================
 * Una riga a colonne
 *
 * ! SI SCRIVE DENTRO UNA RIGA GIA' PIENA DI SPAZI, invece di concatenare pezzi.
 * Concatenando, una colonna piu' larga del previsto spinge a destra tutte
 * quelle dopo — cioe' rompe l'allineamento con l'intestazione proprio nella
 * riga dove il dato e' interessante. Scrivendo a POSIZIONE, una colonna che
 * sfora si tronca e le altre restano dove l'intestazione promette.
 *
 * `a_destra` allinea a destra dentro la colonna: e' per i numeri, dove le
 * unita' incolonnate sono l'unico modo di confrontare due misure con l'occhio.
 *
 * ! E TRONCA, NON TRABOCCA, ed e' una lezione gia' pagata da questo file: qui
 * c'era uno `sprintf(riga, "[%s]", nome)` su un buffer di 80 byte, e un nome
 * di file puo' essere lungo 255. Scriveva oltre la fine dello stack. Non e'
 * mai successo perche' i nomi di prova sono corti — che e' il modo in cui
 * questi difetti restano nascosti per mesi. Il `[nome]` fra quadre e' sparito
 * con la colonna «tipo», che dice `<DIR>` a lettere; il limite di lunghezza,
 * che era il vero difetto, adesso lo impone la colonna.
 * ============================================================================= */
static void campo(char *riga, int x, int w, const char *testo, int a_destra)
{
    int l = (int)strlen(testo);
    int i, da = 0;

    if (l > w) l = w;
    if (a_destra) da = w - l;
    for (i = 0; i < l; i++) riga[x + da + i] = testo[i];
}

/* ! DI UN PERCORSO SI TIENE LA CODA, NON LA TESTA. Nei risultati di una
 * ricerca il nome E' il percorso intero, e i primi ventisei caratteri di
 * «/exwin/bin/...» sono uguali per tutti: troncare da destra darebbe una
 * colonna di righe identiche. Quel che distingue sta in fondo. */
static const char *coda(const char *s, int w)
{
    int l = (int)strlen(s);

    return (l > w) ? s + (l - w) : s;
}

/* "AAAA-MM-GG" e "HH:MM", o dei trattini. Stessa regola di /bin/ls, e per la
 * stessa ragione: un filesystem che non tiene le date darebbe 1970-01-01, che
 * sembra una data vera e non lo e'. */
static void data_ora(char *gg, unsigned int ng, char *hh, unsigned int nh,
                     time_t t)
{
    struct tm *tm = (t != 0) ? localtime(&t) : 0;

    if (tm == 0 || strftime(gg, ng, "%Y-%m-%d", tm) == 0) {
        strncpy(gg, "----------", ng - 1); gg[ng - 1] = '\0';
        strncpy(hh, "--:--",      nh - 1); hh[nh - 1] = '\0';
        return;
    }
    if (strftime(hh, nh, "%H:%M", tm) == 0) {
        strncpy(hh, "--:--", nh - 1); hh[nh - 1] = '\0';
    }
}

static void unisci(char *out, unsigned int max, const char *dir, const char *nome)
{
    unsigned int l;

    strncpy(out, dir, max - 1);
    out[max - 1] = '\0';
    l = (unsigned int)strlen(out);

    if (l == 0 || out[l - 1] != '/') {
        if (l + 1 < max) { out[l] = '/'; out[l + 1] = '\0'; }
    }
    strncat(out, nome, max - strlen(out) - 1);
}

static void percorso_nodo(int i, char *out, unsigned int max)
{
    int catena[NODI_MAX];
    int n = 0, k;
    int liv;

    out[0] = '\0';
    if (i < 0 || i >= (int)g_nodi) { strcpy(out, "/"); return; }

    /* ! SI RISALE CERCANDO IL PRIMO NODO DI LIVELLO MINORE, all'indietro. E'
     * corretto perche' i figli stanno SEMPRE subito dopo il padre: il primo
     * nodo di livello n-1 che si incontra tornando indietro e' per forza il
     * padre, e non ci sono puntatori da tenere aggiornati. */
    liv = (int)g_nodo[i].liv;
    catena[n++] = i;
    for (k = i - 1; k >= 0 && liv > 0 && n < NODI_MAX; k--)
        if ((int)g_nodo[k].liv == liv - 1) { catena[n++] = k; liv--; }

    for (k = n - 1; k >= 0; k--) {
        if (g_nodo[catena[k]].nome[0] == '\0') continue;   /* la radice */
        unisci(out, max, out, g_nodo[catena[k]].nome);
    }
    if (out[0] == '\0') strcpy(out, "/");
}

/* =============================================================================
 * Espandere e chiudere
 * ============================================================================= */
static void albero_chiudi(int i)
{
    int j = i + 1;

    if (i < 0 || i >= (int)g_nodi) return;

    while (j < (int)g_nodi && g_nodo[j].liv > g_nodo[i].liv) j++;
    if (j > i + 1) {
        memmove(&g_nodo[i + 1], &g_nodo[j],
                (unsigned int)((int)g_nodi - j) * sizeof(Nodo));
        g_nodi -= (unsigned int)(j - i - 1);
    }
    g_nodo[i].aperto = 0;
}

static void albero_espandi(int i)
{
    char      perc[PERC_MAX];
    DirEntry  v[8];
    int       start = 0, n, k, ins;
    unsigned char liv;

    if (i < 0 || i >= (int)g_nodi || g_nodo[i].aperto) return;

    percorso_nodo(i, perc, sizeof(perc));
    liv = (unsigned char)(g_nodo[i].liv + 1);
    ins = i + 1;

    /* ! IL BLOCCO E' DA OTTO, NON DA SEDICI. Un DirEntry sono 264 byte: un
     * blocco da sedici sono 4 KB di stack per chiamata, e questa funzione la
     * chiama anche chi copia una directory intera scendendo di livello in
     * livello. Otto bastano e costano la meta'. */
    while ((n = listdir_from(perc, v, 8, start)) > 0) {
        for (k = 0; k < n && g_nodi < NODI_MAX; k++) {
            if (!v[k].is_dir) continue;
            if (v[k].name[0] == '.' &&
                (v[k].name[1] == '\0' ||
                 (v[k].name[1] == '.' && v[k].name[2] == '\0'))) continue;
            if (da_nascondere(v[k].name)) continue;

            memmove(&g_nodo[ins + 1], &g_nodo[ins],
                    (g_nodi - (unsigned int)ins) * sizeof(Nodo));
            g_nodi++;

            memset(&g_nodo[ins], 0, sizeof(Nodo));
            strncpy(g_nodo[ins].nome, v[k].name, DIRENT_NAME_MAX - 1);
            g_nodo[ins].nome[DIRENT_NAME_MAX - 1] = '\0';
            g_nodo[ins].liv = liv;
            ins++;
        }
        start += n;
        if (n < 8) break;
    }
    g_nodo[i].aperto = 1;
}

/* Riempie la lista di sinistra con i nodi, indentati. */
static void albero_mostra(void)
{
    unsigned int i;
    unsigned int scelta = ex_list_get_selected(g_albero);

    ex_list_clear(g_albero);

    for (i = 0; i < g_nodi; i++) {
        char riga[80];
        unsigned int k, p = 0;

        for (k = 0; k < g_nodo[i].liv && p + 2 < sizeof(riga); k++) {
            riga[p++] = ' '; riga[p++] = ' ';
        }
        /* ! IL SEGNO DICE SE C'E' ALTRO SOTTO, e non se il nodo E' una
         * directory: sono tutte directory. «+» vuol dire «non l'ho ancora
         * guardata dentro», «-» vuol dire «e' aperta». Chi apre una directory
         * vuota vede il segno cambiare e nessun figlio comparire, che e'
         * l'unica risposta onesta: era vuota. */
        if (p + 2 < sizeof(riga)) {
            riga[p++] = g_nodo[i].aperto ? '-' : '+';
            riga[p++] = ' ';
        }
        riga[p] = '\0';
        strncat(riga, g_nodo[i].nome[0] ? g_nodo[i].nome : "/",
                sizeof(riga) - strlen(riga) - 1);
        ex_list_add(g_albero, riga);
    }

    if (scelta < g_nodi) ex_list_select(g_albero, scelta);
}

/* =============================================================================
 * L'elenco di destra
 * ============================================================================= */
/* Due voci si scambiano di posto: tutte e quattro le colonne insieme, o le
 * righe si mescolano fra loro.
 *
 * ! E IL SEGNO VIAGGIA CON LA RIGA, che e' la ragione per cui sta scritto qui
 * e non in un elenco a parte. Un segno legato alla POSIZIONE si sposterebbe da
 * solo al primo clic sull'intestazione: si segnano tre file, si ordina per
 * data, e sono segnati altri tre — senza che niente lo dica. */
static void scambia(unsigned int a, unsigned int b)
{
    char         n[DIRENT_NAME_MAX];
    unsigned int d;
    time_t       t;
    unsigned char f;

    strcpy(n, g_nome[a]); strcpy(g_nome[a], g_nome[b]); strcpy(g_nome[b], n);
    d = g_dim[a];      g_dim[a]      = g_dim[b];      g_dim[b]      = d;
    d = g_modo[a];     g_modo[a]     = g_modo[b];     g_modo[b]     = d;
    t = g_data[a];     g_data[a]     = g_data[b];     g_data[b]     = t;
    f = g_dir_flag[a]; g_dir_flag[a] = g_dir_flag[b]; g_dir_flag[b] = f;
    f = g_segno[a];    g_segno[a]    = g_segno[b];    g_segno[b]    = f;
}

/* Confronto di nomi che non guarda maiuscole e minuscole.
 *
 * ! SERVE DAVVERO, E NON E' UN VEZZO: su FAT i nomi corti arrivano in
 * MAIUSCOLO e su ext2 come sono stati scritti. Con uno strcmp nudo, in una
 * directory mista tutti i nomi maiuscoli finirebbero prima di tutti i
 * minuscoli — un ordine alfabetico che alfabetico non e', e che cambia secondo
 * il filesystem invece che secondo i nomi. */
static int nome_cmp(const char *a, const char *b)
{
    while (*a && *b) {
        int ca = (*a >= 'a' && *a <= 'z') ? *a - 32 : *a;
        int cb = (*b >= 'a' && *b <= 'z') ? *b - 32 : *b;

        if (ca != cb) return ca - cb;
        a++; b++;
    }
    return (int)((unsigned char)*a) - (int)((unsigned char)*b);
}

/* Rende <0 se `a` va prima di `b` secondo la colonna scelta. */
static int prima_di(unsigned int a, unsigned int b)
{
    int r = 0;

    /* ! LE DIRECTORY RESTANO SEMPRE IN CIMA, qualunque colonna si scelga, e
     * non e' l'ordinamento a deciderlo: e' la ragione per cui esistono le due
     * aree. A sinistra c'e' dove si e', a destra cosa c'e' — e le cartelle in
     * cui si puo' ENTRARE sono una terza cosa, che sparsa fra cento file non
     * si trova piu'. L'unica colonna che le mescola e' «Tipo», dove separarle
     * e' esattamente quel che si e' chiesto cliccando. */
    if (g_dir_flag[a] != g_dir_flag[b])
        return g_giu[ORD_TIPO] && g_ord == ORD_TIPO
               ? (int)g_dir_flag[a] - (int)g_dir_flag[b]
               : (int)g_dir_flag[b] - (int)g_dir_flag[a];

    switch (g_ord) {
    case ORD_DIM:
        /* ! FRA DUE DIRECTORY NON SI ORDINA PER DIMENSIONE, ed e' una
         * conseguenza di averla nascosta. La colonna mostra un trattino —
         * perche' il numero che i filesystem tengono li' non e' quanto pesa il
         * contenuto — ma il numero c'e' lo stesso, e ordinandoci sopra le
         * cartelle uscivano in un ordine che chi guarda non puo' spiegare:
         * dieci righe con lo stesso trattino, mescolate. Fra due trattini si
         * ordina per nome, che e' l'unica cosa che si vede. */
        if (g_dir_flag[a] && g_dir_flag[b]) { r = 0; break; }
        r = (g_dim[a] < g_dim[b]) ? -1 : (g_dim[a] > g_dim[b]) ? 1 : 0;
        break;
    case ORD_DATA:
        r = (g_data[a] < g_data[b]) ? -1 : (g_data[a] > g_data[b]) ? 1 : 0;
        break;
    default:
        break;
    }

    /* ! A PARITA' DI COLONNA SI ORDINA PER NOME, e non e' un di piu': in /bin
     * decine di file hanno la stessa data al minuto, perche' li ha scritti la
     * stessa `make`. Senza questo, due elenchi della stessa directory
     * potrebbero uscire in ordine diverso — e un elenco che cambia da solo fa
     * credere che sia cambiato il disco. */
    if (r == 0 && g_ord != ORD_NOME) {
        int n = nome_cmp(g_nome[a], g_nome[b]);

        if (n != 0) return n;           /* ! il verso NON si applica qui */
    }
    if (g_ord == ORD_NOME || r == 0) r = nome_cmp(g_nome[a], g_nome[b]);

    return g_giu[g_ord] ? -r : r;
}

/* ! HEAPSORT, IN PLACE, WITH THE SAME TWO OPERATIONS (filemgr 0.014). Up to
 * 0.013 it was a selection sort, fine for at most 512 rows (a quarter of a
 * million comparisons); with no ceiling a folder of 20000 files would be 200
 * million. Heapsort needs only prima_di() and scambia(), no extra memory,
 * and n log n. It is not stable, and it does not need to be: prima_di()
 * breaks ties by name. */
static void giu_nel_mucchio(unsigned int i, unsigned int n)
{
    for (;;) {
        unsigned int f = 2u * i + 1u, m = i;

        if (f < n && prima_di(m, f) < 0) m = f;
        if (f + 1u < n && prima_di(m, f + 1u) < 0) m = f + 1u;
        if (m == i) return;
        scambia(i, m);
        i = m;
    }
}

static void ordina(void)
{
    unsigned int i;

    if (g_voci < 2) return;
    for (i = g_voci / 2u; i-- > 0; ) giu_nel_mucchio(i, g_voci);
    for (i = g_voci - 1u; i > 0; i--) {
        scambia(0, i);
        giu_nel_mucchio(0, i);
    }
}

/* Dai vettori alla lista del toolkit. La chiamano leggi(), la ricerca e ogni
 * clic sull'intestazione: e' l'unico posto dove una riga si impagina. */
/* Sposta i quattro pulsanti dell'intestazione di quanto la lista tiene per le
 * icone.
 *
 * ! SI CHIEDE ALLA LISTA, NON SI SA. Quanto sia larga una corsia di icone e'
 * roba del toolkit: scriverlo qui vorrebbe dire una costante copiata, e una
 * copia sbagliata il giorno che cambia. ex_list_margin() rende 0 quando
 * nessuna riga ha un'icona — cioe' quando i file delle icone non sono
 * installati — e allora l'intestazione resta dov'e' sempre stata.
 *
 * ! E SI SPOSTA SOLO QUANDO CAMBIA. Questa funzione la chiama ogni riempimento
 * dell'elenco: muovere quattro controlli a ogni cambio di directory
 * vorrebbe dire quattro ridisegni per niente. */
static void intestazione_incolonna(void)
{
    unsigned int m = ex_list_margin(g_elenco);
    int          d;

    if (m == g_int_margine) return;
    g_int_margine = m;
    d = (int)m;

    if (g_int_nome) ex_move(g_int_nome, INT_X(C_NOME_X) + d, INT_Y);
    if (g_int_tipo) ex_move(g_int_tipo, INT_X(C_TIPO_X) + d, INT_Y);
    if (g_int_dim)  ex_move(g_int_dim,  INT_X(C_DIM_X)  + d, INT_Y);
    if (g_int_data) ex_move(g_int_data, INT_X(C_DATA_X) + d, INT_Y);
}

/* =============================================================================
 * LE ICONE PER TIPO DI FILE
 *
 * ! IL TIPO SI DECIDE DAL NOME, E NON E' UN BUON MODO — e' l'unico che ci sia
 * senza aprire ogni file dell'elenco. Aprire cento file per decidere cento
 * icone vorrebbe dire cento letture a ogni cambio di directory, e su un
 * dischetto si sentirebbe. L'estensione mente (un .txt puo' contenere un PNG),
 * ma mente su un'ICONA: il danno e' un disegno sbagliato, non un file aperto
 * male.
 *
 * ! I FILE DELLE ICONE LI METTE CHI LI DISEGNA, in /exwin/icon/tipi/, col nome
 * che si legge qui sotto. Se non ci sono, l'elenco resta com'e' sempre stato:
 * il file manager deve funzionare anche il giorno prima che le icone esistano.
 * E' la stessa regola del pannello di exide.
 * ============================================================================= */
/* (0.019, voce 145) THE TYPES ARE DATA NOW, in exwin.so: ex_file_icon reads
 * /boot/tipi-icone.cfg and /exwin/lib/tipi-icone.txt, so a type added in
 * Impostazioni > Applicazioni shows here too. The seven names fixed in this
 * file, and the guess "a program is what lives in /bin", are gone: the x
 * bit of stat says it. The rows take the 16 px icon, the big view the 48. */
static ExIcon icona_di(unsigned int i)
{
    return ex_file_icon(g_nome[i], g_modo[i], g_vista >= 32 ? 48 : 16);
}

static void elenco_mostra(void)
{
    unsigned int i;

    ex_list_clear(g_elenco);

    for (i = 0; i < g_voci; i++) {
        char riga[RIGA_CAR + 1];
        char gg[16], hh[8], dim[16];
        int  k;

        for (k = 0; k < RIGA_CAR; k++) riga[k] = ' ';
        riga[RIGA_CAR] = '\0';

        if (g_segno[i]) riga[C_SEGNO_X] = '*';

        {
            /* without the extension: "nota.txt" -> "nota"; ".profilo" and
             * the folders stay as they are */
            char        senza[DIRENT_NAME_MAX];
            const char *n = g_nome[i], *pt = strrchr(n, '.');

            if (!g_vedi_estensione && !g_dir_flag[i] && pt && pt != n && pt[-1] != '/') {
                size_t l = (size_t)(pt - n);

                if (l >= sizeof(senza)) l = sizeof(senza) - 1;
                memcpy(senza, n, l); senza[l] = '\0';
                n = senza;
            }
            /* (0.019, voce 145) the icons have the name alone, a mark
             * before it */
            if (g_vista) {
                char rv[DIRENT_NAME_MAX + 4];

                snprintf(rv, sizeof(rv), "%s%s", g_segno[i] ? "* " : "", n);
                if (ex_list_add(g_elenco, rv))
                    ex_list_set_icon(g_elenco, i, icona_di(i));
                continue;
            }
            campo(riga, C_NOME_X, C_NOME_W, g_da_ricerca ? coda(n, C_NOME_W) : n, 0);
        }
        campo(riga, C_TIPO_X, C_TIPO_W,
              g_dir_flag[i] ? "<DIR>" : "<FILE>", 0);

        /* ! UNA DIRECTORY NON HA UNA DIMENSIONE DA MOSTRARE. Il numero che i
         * filesystem tengono li' e' la misura della voce sul disco — zero su
         * FAT — non quanto pesa il contenuto. Un trattino dice «la domanda non
         * si applica»; uno zero direbbe il falso. Stessa scelta di /bin/ls. */
        if (g_dir_flag[i]) strcpy(dim, "-");
        else               sprintf(dim, "%u", g_dim[i]);
        campo(riga, C_DIM_X, C_DIM_W, dim, 1);

        data_ora(gg, sizeof(gg), hh, sizeof(hh), g_data[i]);
        campo(riga, C_DATA_X, C_DATA_W, gg, 0);
        campo(riga, C_ORA_X,  C_ORA_W,  hh, 0);

        if (ex_list_add(g_elenco, riga))
            ex_list_set_icon(g_elenco, i, icona_di(i));
    }

    /* ! L'INTESTAZIONE SEGUE LE RIGHE. Se c'e' almeno un'icona la lista
     * indenta tutte le righe di due caratteri, e quattro pulsanti che
     * restassero fermi indicherebbero la colonna sbagliata. Si chiede alla
     * lista quanto ha tenuto: cosi' vale sia con le icone sia senza. */
    intestazione_incolonna();
}

static void leggi(const char *percorso)
{
    DirEntry v[8];
    int start = 0, n, i;
    unsigned int quante = 0;

    g_da_ricerca = 0;

    /* ! I SEGNI SONO DI QUESTE RIGHE, e queste righe stanno per essere
     * sostituite. Tenerli vorrebbe dire che entrando in un'altra directory
     * restano segnate le posizioni 2 e 5 — cioe' due file che nessuno ha mai
     * scelto, e su cui il prossimo comando agirebbe. */
    if (g_voci_posti) memset(g_segno, 0, g_voci_posti);

    while ((n = listdir_from(percorso, v, 8, start)) > 0) {
        for (i = 0; i < n; i++) {
            char        perc[PERC_MAX];
            struct stat st;

            if (da_nascondere(v[i].name)) continue;
            if (!voci_posto(quante)) {
                strcpy(g_avviso, "memoria finita: la cartella e' mostrata solo in parte");
                break;
            }
            strncpy(g_nome[quante], v[i].name, DIRENT_NAME_MAX - 1);
            g_nome[quante][DIRENT_NAME_MAX - 1] = '\0';
            g_dim[quante]      = v[i].size;
            g_dir_flag[quante] = v[i].is_dir;

            /* ! LA DATA COSTA UNA stat() PER VOCE, e la voce di directory non
             * la porta: DirEntry ha nome, misura e «e' una cartella», e
             * basta. Allargarla vorrebbe dire toccare una struttura che
             * attraversa l'ABI della syscall ed e' duplicata a mano in tre
             * posti — cioe' ricostruire il bersaglio per una colonna. Qui il
             * prezzo si puo' pagare: una directory si legge quando qualcuno
             * ci entra, non in un ciclo.
             *
             * ! E SE stat() FALLISCE LA VOCE RESTA. Ce l'ha appena data la
             * directory: farla sparire perche' non se ne conosce la data
             * farebbe credere che il file non ci sia. La data diventa zero, e
             * zero si stampa con dei trattini. */
            unisci(perc, sizeof(perc), percorso, v[i].name);
            if (stat(perc, &st) == 0) { g_data[quante] = st.st_mtime; g_modo[quante] = (unsigned int)st.st_mode; }
            else { g_data[quante] = 0; g_modo[quante] = v[i].is_dir ? S_IFDIR : 0; }

            quante++;
        }
        if (i < n) break;                   /* out of memory: stop reading */
        start += n;
        if (n < 8) break;
    }

    g_voci = quante;
    ordina();
    elenco_mostra();
}

/* Ridisegna la finestra intera. Definita piu' sotto, insieme allo stato: qui
 * serve perche' un'etichetta cambiata non si ridisegna da sola. */
static void ridisegna(void);

/* =============================================================================
 * L'intestazione cliccabile
 *
 * ! SONO QUATTRO PULSANTI, NON UN CONTROLLO NUOVO DEL TOOLKIT. E' la stessa
 * scelta dell'albero a sinistra, che e' «una lista con dentro l'indentazione»
 * e non un controllo albero: un'intestazione di colonne dentro exwin.so
 * vorrebbe dire un modello di colonne, un disegno suo, e la larghezza da
 * tenere d'accordo con la lista — cioe' un pezzo di toolkit che UNA sola
 * applicazione usa. Quattro pulsanti allineati alle colonne fanno la stessa
 * cosa con quel che c'e' gia', e un pulsante si sa gia' che si preme.
 *
 * ! E LA FRECCIA STA NELL'ETICHETTA, non in un disegno accanto. Chi guarda un
 * elenco ordinato deve poter rispondere a due domande — «per che cosa?» e «in
 * che verso?» — e la seconda senza indizi si risponde solo leggendo i dati e
 * indovinando. La freccia costa due caratteri.
 * ============================================================================= */
static void intestazione_aggiorna(void)
{
    static const char *nomi[4] = { "Nome", "Tipo", "Dimensione", "Data" };
    ExWindow         q[4];
    int                i;

    q[0] = g_int_nome; q[1] = g_int_tipo; q[2] = g_int_dim; q[3] = g_int_data;

    for (i = 0; i < 4; i++) {
        char t[24];

        if (!q[i]) continue;
        if (i == g_ord) sprintf(t, "%s %s", nomi[i], g_giu[i] ? "v" : "^");
        else            sprintf(t, "%s", nomi[i]);
        ex_set_text(q[i], t);
    }
}

/* Un clic sull'intestazione. Sulla colonna gia' scelta ROVESCIA il verso; su
 * un'altra ci si sposta tenendo il verso che quella colonna aveva.
 *
 * ! IL RIDISEGNO ALLA FINE NON E' DI TROPPO, ED E' COSTATO UNA PROVA. La lista
 * si riempie da se' — ex_list_clear() e ex_list_add() ridisegnano — ma
 * ex_set_text() su un CONTROLLO cambia solo la stringa: e' ex_set_title(), che
 * avvisa il server soltanto per una finestra di primo livello. Senza questa
 * riga l'elenco si riordinava davvero e la freccia restava dov'era: cioe' la
 * cosa peggiore, un'indicazione che dice il falso invece di non dire niente.
 * (E' lo stesso contratto che stato_aggiorna() seguiva gia', chiamata da
 * dentro ridisegna() e mai da sola.) */
static void ordina_per(int colonna)
{
    if (colonna == g_ord) g_giu[colonna] = !g_giu[colonna];
    else                  g_ord = colonna;

    intestazione_aggiorna();
    ordina();
    elenco_mostra();
    ridisegna();
}

/* Definita piu' sotto, insieme al gruppo su cui agiscono i comandi. */
static unsigned int quanti_segnati(void);
static void barra_aggiorna(void);

/* =============================================================================
 * THE ROOM ON THE DISKS (0.020, voce 156; the user: "inserendo / e /cdrom mi
 * dara' lo spazio del disco che tiene la root con spazio libero e nel
 * secondo path la dimensione del cdrom"): the folders chosen in Opzioni >
 * Spazio dei dischi, kept as "disco = PATH" lines in filemgr.cfg, / by
 * default. Each one says its volume's free and total space (statvfs).
 * ! A FOLDER THAT IS NOT A MOUNT POINT SAYS WHOSE VOLUME IT IS: "/disk/casa:
 * 30 GB" would read as a disk of its own. So "/disk/casa (su /disk): ..." -
 * the mount points are read from /proc/mounts. A missing folder: "assente",
 * and so /cdrom without a CD (EX-OS mount points exist only while mounted;
 * a /cdrom made by hand would say "(su /)", never the root's space as the
 * CD's).
 * ============================================================================= */
static char       **g_dischi;       /* no fixed cap: doubles */
static unsigned int g_dischi_posti;
static int          g_dischi_letti; /* 1 = filemgr.cfg had disco lines (or none wanted) */
static char        *g_dischi_testo; /* the last text shown, to redraw only on a change */

static void dischi_svuota(void)
{
    unsigned int i;

    for (i = 0; i < g_dischi_n; i++) free(g_dischi[i]);
    g_dischi_n = 0;
}

static int dischi_aggiungi(const char *p)
{
    unsigned int i;
    size_t       l;
    char        *c;

    while (*p == ' ' || *p == '\t') p++;
    l = strlen(p);
    while (l > 1 && (p[l - 1] == ' ' || p[l - 1] == '\t' || p[l - 1] == '\r' || p[l - 1] == '/')) l--;
    if (l == 0 || p[0] != '/') return 0;
    for (i = 0; i < g_dischi_n; i++)
        if (strlen(g_dischi[i]) == l && strncmp(g_dischi[i], p, l) == 0) return 0;
    if (g_dischi_n == g_dischi_posti) {
        unsigned int posti = g_dischi_posti ? g_dischi_posti * 2 : 8;
        char **n = (char **)realloc(g_dischi, posti * sizeof(char *));

        if (!n) return 0;
        g_dischi = n;
        g_dischi_posti = posti;
    }
    c = (char *)malloc(l + 1);
    if (!c) return 0;
    memcpy(c, p, l);
    c[l] = '\0';
    g_dischi[g_dischi_n++] = c;
    return 1;
}

/* "12,3 GB" from a count of KB: one decimal, the comma as Italian writes it.
 * ! SHIFTS, NOT DIVISIONS: at 32 bit a 64-bit division wants __udivdi3 from
 * libgcc, and the programs link without it. The units are powers of 1024. */
static void dischi_misura(char *o, size_t max, unsigned long long kb)
{
    static const char *const u[] = { "KB", "MB", "GB", "TB", "PB" };
    unsigned int k = 0, dec;

    while (k < 4 && (kb >> (10 * (k + 1))) != 0) k++;
    if (k == 0) { snprintf(o, max, "%u KB", (unsigned int)kb); return; }
    dec = (unsigned int)((kb * 10ull + (1ull << (10 * k - 1))) >> (10 * k));
    snprintf(o, max, "%u,%u %s", dec / 10u, dec % 10u, u[k]);
}

/* blocks of b bytes in KB, by shifts (b is a power of two on every volume) */
static unsigned long long dischi_kb(unsigned long blocchi, unsigned long b)
{
    unsigned int l = 0;

    while ((1ul << (l + 1)) <= b && l < 30) l++;
    return l >= 10 ? (unsigned long long)blocchi << (l - 10)
                   : (unsigned long long)blocchi >> (10 - l);
}

/* the mount point holding `p`: the longest one of /proc/mounts that is a
 * prefix of it; "/" when /proc says nothing */
static void dischi_montaggio(const char *p, char *o, size_t max)
{
    char  *t = 0, *r;
    size_t lung = 0, posti = 0, migliore = 0;
    int    fd = open("/proc/mounts", O_RDONLY);

    snprintf(o, max, "/");
    if (fd < 0) return;
    for (;;) {
        int n;

        if (posti - lung < 512) {
            char *nt = (char *)realloc(t, posti + 4096);
            if (!nt) break;
            t = nt;
            posti += 4096;
        }
        n = (int)read(fd, t + lung, (unsigned int)(posti - lung - 1));
        if (n <= 0) break;
        lung += (size_t)n;
    }
    close(fd);
    if (!t) return;
    t[lung] = '\0';
    for (r = t; r && *r; r = strchr(r, '\n'), r = r ? r + 1 : 0) {
        const char *m = strchr(r, ' ');
        size_t      l = 0;

        if (!m) break;
        m++;
        while (m[l] && m[l] != ' ' && m[l] != '\n') l++;
        if (l == 0 || l < migliore) continue;
        if (strncmp(p, m, l) != 0) continue;
        if (!(l == 1 || p[l] == '\0' || p[l] == '/')) continue;
        migliore = l;
        snprintf(o, max, "%.*s", (int)l, m);
    }
    free(t);
}

/* the whole text of the disks, in a malloc'd string (0 = none chosen) */
static char *dischi_testo(void)
{
    char        *o = 0;
    size_t       lung = 0;
    unsigned int i;

    for (i = 0; i < g_dischi_n; i++) {
        char           pezzo[PERC_MAX * 2 + 96], lib[32], tot[32], mnt[PERC_MAX], su[PERC_MAX + 8];
        struct statvfs v;
        unsigned long  b;
        size_t         l;
        char          *n;

        su[0] = '\0';
        if (statvfs(g_dischi[i], &v) != 0) {
            snprintf(pezzo, sizeof(pezzo), "%s: assente", g_dischi[i]);
        } else {
            dischi_montaggio(g_dischi[i], mnt, sizeof(mnt));
            if (strcmp(mnt, g_dischi[i]) != 0) snprintf(su, sizeof(su), " (su %s)", mnt);
            b = v.f_frsize ? v.f_frsize : v.f_bsize;
            dischi_misura(lib, sizeof(lib), dischi_kb(v.f_bavail, b));
            dischi_misura(tot, sizeof(tot), dischi_kb(v.f_blocks, b));
            if (v.f_blocks == 0)
                snprintf(pezzo, sizeof(pezzo), "%s%s: spazio sconosciuto", g_dischi[i], su);
            else if (v.f_flag & ST_RDONLY)
                snprintf(pezzo, sizeof(pezzo), "%s%s: %s, sola lettura", g_dischi[i], su, tot);
            else
                snprintf(pezzo, sizeof(pezzo), "%s%s: %s liberi di %s", g_dischi[i], su, lib, tot);
        }
        l = strlen(pezzo);
        n = (char *)realloc(o, lung + l + 4);
        if (!n) break;
        o = n;
        if (lung) { memcpy(o + lung, "   ", 3); lung += 3; }
        memcpy(o + lung, pezzo, l + 1);
        lung += l;
    }
    return o;
}

/* the timer: only when the text changed, and only the status line */
static void stato_aggiorna(void);
static void ridisegna(void);
static void dischi_guarda(void)
{
    char *t = dischi_testo();
    int   uguale = (!t && !g_dischi_testo) ||
                   (t && g_dischi_testo && strcmp(t, g_dischi_testo) == 0);

    free(t);
    if (uguale) return;
    stato_aggiorna();
    if (!g_dischi_et || !ex_redraw(g_dischi_et)) ridisegna();
}

static void stato_aggiorna(void)
{
    char s[220];
    char *dt;
    unsigned int segnati = quanti_segnati();

    /* the space-bar marks are ours: the list must know them for the sheet
     * it shows while the rows are dragged (exwin.so 0.027) */
    ex_list_set_drag_count(g_elenco, segnati);

    /* ! QUANTE VOCI SONO SEGNATE VA SCRITTO, e non basta l'asterisco nella
     * riga: un segno messo in cima a un elenco lungo, dopo aver scorso, non
     * si vede piu'. E il comando dopo agisce su quello, non su cio' che si
     * ha davanti agli occhi. */
    if (g_avviso[0])   sprintf(s, "%s  -  %s", g_dir, g_avviso);
    else if (segnati)  sprintf(s, "%s  -  %u voci, %u segnate",
                               g_dir, g_voci, segnati);
    else               sprintf(s, "%s  -  %u voci", g_dir, g_voci);

    /* (0.020, voce 156) the disks on the line under it, recomputed at
     * every update: after a copy or a delete the room is the new one */
    dt = dischi_testo();
    free(g_dischi_testo);
    g_dischi_testo = dt;
    ex_set_text(g_stato, s);
    if (g_dischi_et) ex_set_text(g_dischi_et, dt ? dt : "");
    barra_aggiorna();
}

static void ridisegna(void)
{
    stato_aggiorna();
    ex_default_proc(g_f, EXM_PAINT, 0, 0);
    ex_update(g_f);
}

/* =============================================================================
 * Andare da qualche parte
 *
 * ! UNA SOLA FUNZIONE PER \xabADESSO SIAMO QUI\xbb, chiamata dall'albero, dall'elenco
 * e da «Su». Tre strade che portano nello stesso posto e non passano dalla
 * stessa funzione si scollegano appena una delle tre cambia — e la prima a
 * cambiare sara' quella che qualcuno usa meno, quindi il difetto si vedra' per
 * ultimo.
 * ============================================================================= */
/* (0.019, voce 128 D13) Indietro and Avanti: where we have been, as a
 * browser. Two lists that grow as needed; a new place clears Avanti. */
typedef struct { char **v; unsigned int n, posti; } Storia;
static Storia g_indietro, g_avanti;
static int    g_storia_salto = 0;     /* vai() called by Indietro/Avanti */

static void storia_metti(Storia *s, const char *p)
{
    if (s->n == s->posti) {
        unsigned int nuovi = s->posti ? s->posti * 2 : 16;
        char **v = realloc(s->v, nuovi * sizeof(char *));

        if (!v) return;
        s->v = v;
        s->posti = nuovi;
    }
    s->v[s->n] = strdup(p);
    if (s->v[s->n]) s->n++;
}

static void storia_svuota(Storia *s)
{
    while (s->n) free(s->v[--s->n]);
}

static void vai(const char *percorso)
{
    if (!g_storia_salto && strcmp(percorso, g_dir) != 0) {
        storia_metti(&g_indietro, g_dir);
        storia_svuota(&g_avanti);
    }
    strncpy(g_dir, percorso, PERC_MAX - 1);
    g_dir[PERC_MAX - 1] = '\0';
    leggi(g_dir);
}

/* Trova nell'albero il nodo che corrisponde a `perc`, espandendo per strada.
 * Rende -1 se non ci si arriva. */
static int albero_apri_fino_a(const char *perc)
{
    int  i = 0;                 /* si parte dalla radice */
    char pezzo[DIRENT_NAME_MAX];
    unsigned int p = 0, k;

    while (perc[p] == '/') p++;

    while (perc[p]) {
        unsigned int q = 0;

        while (perc[p] && perc[p] != '/' && q < sizeof(pezzo) - 1)
            pezzo[q++] = perc[p++];
        pezzo[q] = '\0';
        while (perc[p] == '/') p++;
        if (!pezzo[0]) break;

        albero_espandi(i);

        /* Fra i figli diretti di `i` si cerca quello che si chiama cosi'. */
        {
            int trovato = -1;

            for (k = (unsigned int)i + 1; k < g_nodi; k++) {
                if (g_nodo[k].liv <= g_nodo[i].liv) break;
                if (g_nodo[k].liv == g_nodo[i].liv + 1 &&
                    strcmp(g_nodo[k].nome, pezzo) == 0) { trovato = (int)k; break; }
            }
            if (trovato < 0) return -1;
            i = trovato;
        }
    }
    return i;
}

/* =============================================================================
 * Aprire un file: col programma che /exwin/lib/tipi.txt associa alla sua
 * estensione, e con l'editor se non ce n'e' uno (@IMMAGINI, 28 settembre 2026)
 *
 * ! LA REGOLA STA IN UN FILE DEL SISTEMA, NON QUI: e' la parte del compito che
 * «puo' crescere», perche' riguarda anche la scrivania e il navigatore. Qui
 * la si legge e basta. Senza il file, o senza una riga per quell'estensione,
 * si fa quel che si e' sempre fatto: l'editor.
 *
 * ! SI CERCA IN DUE POSTI, E L'ORDINE CONTA: su un sistema installato l'albero
 * sta in /exwin, avviando dal CD sta sotto /cdrom. Stessa regola del program
 * manager, per la stessa ragione — e vale per tipi.txt come per i programmi.
 * ============================================================================= */

/* ! LA REGOLA LA LEGGE IL TOOLKIT (29 settembre 2026, @ASSOCIAZIONI):
 * ex_open_file e' la stessa per il file manager, la scrivania e gli altri. */
static void apri_file(const char *percorso)
{
    char prog[200];
    const char *b;

    if (ex_open_file(percorso, prog, sizeof(prog)) >= 0) {
        b = strrchr(prog, '/');
        snprintf(g_avviso, sizeof(g_avviso), "aperto con %s: %s", b ? b + 1 : prog, percorso);
    } else {
        snprintf(g_avviso, sizeof(g_avviso), "non si trova il programma: %s", prog);
    }
}

/* =============================================================================
 * Copiare
 *
 * ! IL BUFFER E' UNO SOLO E STA QUI FUORI, non nello stack: copia_albero()
 * scende di livello in livello, e un buffer da un kilobyte per chiamata
 * sarebbe un kilobyte per ogni directory di profondita'. Non e' rientrante, e
 * non deve esserlo: qui c'e' un solo copiatore per volta.
 * ============================================================================= */
static char g_buf[1024];

static int copia_file(const char *da, const char *a)
{
    int fa, fb, n;

    fa = open(da, O_RDONLY, 0);
    if (fa < 0) return 0;

    fb = open(a, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fb < 0) { close(fa); return 0; }

    while ((n = (int)read(fa, g_buf, sizeof(g_buf))) > 0)
        if ((int)write(fb, g_buf, (unsigned int)n) != n) {
            close(fa); close(fb);
            return 0;
        }

    close(fa);
    close(fb);
    return 1;
}

/* Rende quanti file ha copiato, o -1 se qualcosa e' andato storto. */
static int copia_albero(const char *da, const char *a, int giu)
{
    DirEntry v[8];
    int start = 0, n, i, fatti = 0;

    /* ! IL TETTO ALLA PROFONDITA' NON E' PRUDENZA ESAGERATA. Questa funzione
     * ricorre, e ogni livello si porta dietro il suo blocco di DirEntry: senza
     * un tetto, una directory profonda o — peggio — un anello nel filesystem
     * finirebbe lo stack. Fermarsi dicendolo e' meglio che morire. */
    if (giu > PROFONDITA) return -1;

    if (mkdir(a, 0755) < 0 && errno != EEXIST) return -1;

    while ((n = listdir_from(da, v, 8, start)) > 0) {
        for (i = 0; i < n; i++) {
            char sorg[PERC_MAX], dest[PERC_MAX];
            int r;

            if (v[i].name[0] == '.' &&
                (v[i].name[1] == '\0' ||
                 (v[i].name[1] == '.' && v[i].name[2] == '\0'))) continue;

            unisci(sorg, sizeof(sorg), da, v[i].name);
            unisci(dest, sizeof(dest), a,  v[i].name);

            if (v[i].is_dir) {
                r = copia_albero(sorg, dest, giu + 1);
                if (r < 0) return -1;
                fatti += r;
            } else {
                if (!copia_file(sorg, dest)) return -1;
                fatti++;
            }
        }
        start += n;
        if (n < 8) break;
    }
    return fatti;
}

/* =============================================================================
 * IL GRUPPO SU CUI AGISCE UN COMANDO
 *
 * ! LA REGOLA E' UNA SOLA: i segnati, e se non c'e' nessun segno la riga dove
 * sta il cursore. Non sono due modi di lavorare da tenere a mente — «con la
 * selezione» e «senza» — ma uno che degenera bene nell'altro: chi non preme
 * mai la barra spaziatrice trova il programma di ieri.
 * ============================================================================= */

/* Il percorso intero della voce i. Dopo una ricerca il nome E' gia' il
 * percorso: vedi g_da_ricerca. */
static int voce_percorso(unsigned int i, char *out, unsigned int max)
{
    if (i >= g_voci) return 0;

    if (g_da_ricerca) {
        strncpy(out, g_nome[i], max - 1);
        out[max - 1] = '\0';
    } else {
        unisci(out, max, g_dir, g_nome[i]);
    }
    return 1;
}

/* L'ultimo pezzo di un percorso: e' il nome che la voce prende nella
 * destinazione. Serve per i risultati di una ricerca, dove il nome e' un
 * percorso intero e copiarlo cosi' com'e' darebbe una destinazione assurda. */
static const char *base(const char *perc)
{
    const char *b = perc;

    while (*perc) { if (*perc == '/') b = perc + 1; perc++; }
    return b;
}

static unsigned int quanti_segnati(void)
{
    unsigned int i, n = 0;

    for (i = 0; i < g_voci; i++) if (g_segno[i]) n++;
    return n;
}

static void set_costruisci(void)
{
    unsigned int i, s;

    g_set_n = 0;
    for (i = 0; i < g_voci; i++)
        if (g_segno[i]) g_set[g_set_n++] = i;
    if (g_set_n > 0) return;

    /* ! LE RIGHE SCELTE COL MOUSE (29 settembre 2026, @LISTA-MULTI): con
     * Ctrl+clic e Shift+clic se ne sceglie piu' d'una, e valgono come i segni
     * della barra. Senza nessuna delle due, la riga corrente. */
    {
        static unsigned int *righe = 0;
        static unsigned int  righe_posti = 0;
        int k, n;

        if (righe_posti < g_voci_posti) {
            unsigned int *r = (unsigned int *)realloc(righe, g_voci_posti * sizeof(unsigned int));

            if (!r) return;
            righe = r;
            righe_posti = g_voci_posti;
        }
        if (!righe) return;
        n = ex_list_get_selection(g_elenco, righe, (int)righe_posti);
        if (n > (int)righe_posti) n = (int)righe_posti;
        for (k = 0; k < n; k++) if (righe[k] < g_voci) g_set[g_set_n++] = righe[k];
    }
    (void)s;
}

/* =============================================================================
 * Le tre domande che una copia ricorsiva fa e una copia singola no
 * ============================================================================= */

/* ! «DENTRO SE STESSO» SI GUARDA PRIMA DI COMINCIARE, NON A META'. Copiare /a
 * dentro /a/b vuol dire creare /a/b/a, poi /a/b/a/b, e avanti cosi' finche' il
 * disco non e' pieno: il tetto di PROFONDITA' ferma la ricorsione, ma intanto
 * i file sono gia' stati scritti e vanno tolti a mano. Il controllo costa uno
 * strncmp e si fa quando non e' ancora successo niente. */
static int e_dentro(const char *fuori, const char *dentro)
{
    unsigned int l = (unsigned int)strlen(fuori);

    if (strncmp(fuori, dentro, l) != 0) return 0;
    return dentro[l] == '/' || dentro[l] == '\0';
}

/* Quanti file e quanti byte c'e' sotto un percorso. ! LA DOMANDA PRIMA DI
 * CANCELLARE LA FA QUESTA: «sei sicuro?» non e' una domanda — chi la legge sa
 * gia' di aver premuto Canc, e quel che non sa e' che dietro una directory
 * chiusa ci sono centoquaranta file.
 *
 * ! SOTTO PROFONDITA' LIVELLI IL CONTO E' PER DIFETTO, e lo e' per la stessa
 * ragione per cui la cancellazione li' si ferma dicendolo: la funzione ricorre
 * e lo stack ha una fine. Un conto per difetto davanti a una domanda e' meno
 * grave di uno stack finito in mezzo a una cancellazione. */
static void conta(const char *perc, int e_dir, int giu,
                  unsigned int *nfile, unsigned int *nbyte)
{
    DirEntry v[8];
    int start = 0, n, i;

    if (!e_dir) {
        struct stat st;

        (*nfile)++;
        if (stat(perc, &st) == 0) *nbyte += (unsigned int)st.st_size;
        return;
    }
    if (giu > PROFONDITA) return;

    while ((n = listdir_from(perc, v, 8, start)) > 0) {
        for (i = 0; i < n; i++) {
            char sotto[PERC_MAX];

            if (v[i].name[0] == '.' &&
                (v[i].name[1] == '\0' ||
                 (v[i].name[1] == '.' && v[i].name[2] == '\0'))) continue;

            unisci(sotto, sizeof(sotto), perc, v[i].name);
            conta(sotto, v[i].is_dir, giu + 1, nfile, nbyte);
        }
        start += n;
        if (n < 8) break;
    }
}

/* What the last cancella_albero could not remove: how many, and the first */
static unsigned int g_canc_fermi;
static char         g_canc_primo[PERC_MAX];

static void canc_fermo(const char *perc)
{
    if (g_canc_fermi++ == 0) snprintf(g_canc_primo, sizeof(g_canc_primo), "%s", perc);
}

/* Cancella un file, o una directory con tutto quel che ha dentro. Rende
 * quante voci ha tolto; quelle rimaste le conta g_canc_fermi, che azzera chi
 * comincia.
 *
 * ! NON SI FERMA AL PRIMO ERRORE (voce 38, 30 ottobre 2026). Un profilo di
 * Firefox cancellato con Firefox vivo restava a meta': il database aperto non
 * va via, rmdir della sua cartella falliva, e un `return -1` risaliva e
 * lasciava tutte le voci dopo, con un avviso nella sola riga di stato. Si
 * toglie tutto quello che si puo' e si dice cosa e' rimasto.
 *
 * ! SI RILEGGE DA salta, e non e' spreco: `listdir_from` ha un indice di
 * partenza, e cancellare una voce fa scalare tutte quelle dopo. Quelle che
 * restano (., .. e le voci che non vanno via) stanno in testa, quindi si
 * riparte dopo di loro: ripartire da zero non finirebbe mai.
 *
 * ! ~EXV E' UN FILE CANCELLATO MENTRE ERA APERTO (la silly rename del VFS).
 * Se e' ancora aperto, cancellarlo lo rinomina soltanto e torna in elenco:
 * senza un tetto questo ciclo non finirebbe. Chiuso, va via al primo colpo.
 * Per questo si contano a parte: quelle rinomine non sono voci tolte. */
static int cancella_albero(const char *perc, int e_dir, int giu)
{
    DirEntry v[8];
    int n, i, tolti = 0, salta = 0, exv = 0, tolti_exv = 0;
    unsigned int entrata = g_canc_fermi;

    if (!e_dir) {
        if (unlink(perc) == 0) return 1;
        canc_fermo(perc);
        return 0;
    }
    if (giu > PROFONDITA) { canc_fermo(perc); return 0; }

    for (;;) {
        n = listdir_from(perc, v, 8, salta);
        if (n <= 0) break;

        for (i = 0; i < n; i++) {
            char         sotto[PERC_MAX];
            unsigned int prima = g_canc_fermi;

            if (v[i].name[0] == '.' &&
                (v[i].name[1] == '\0' ||
                 (v[i].name[1] == '.' && v[i].name[2] == '\0'))) {
                salta++;
                continue;
            }

            unisci(sotto, sizeof(sotto), perc, v[i].name);
            if (strncmp(v[i].name, "~EXV", 4) == 0 && exv++ >= 8) {
                canc_fermo(sotto);
                salta++;
                continue;
            }
            if (strncmp(v[i].name, "~EXV", 4) == 0)
                tolti_exv += cancella_albero(sotto, v[i].is_dir, giu + 1);
            else
                tolti += cancella_albero(sotto, v[i].is_dir, giu + 1);
            /* still there: a folder with something left, a refused unlink */
            if (g_canc_fermi != prima) salta++;
        }
    }

    if (exv <= 8) tolti += tolti_exv;

    if (rmdir(perc) != 0) {
        if (g_canc_fermi == entrata) canc_fermo(perc);
        return tolti;
    }
    return tolti + 1;
}

/* =============================================================================
 * Copiare sopra un file che c'e' gia'
 *
 * ! IL VFS TRONCA LA DESTINAZIONE QUANDO L'APRE, e questa e' una lezione gia'
 * pagata altrove: una copia che fallisce a meta' su un file che esisteva non
 * lascia il vecchio file, lascia mezzo file nuovo. Cioe' il caso in cui si
 * perde qualcosa e' proprio quello in cui si aveva gia' una copia buona.
 *
 * Quindi si scrive accanto, con un nome temporaneo, e solo quando la copia e'
 * finita per intero si sostituisce. ! E LA SOSTITUZIONE E' unlink PIU' rename,
 * non rename da solo: la nostra rename() NON sovrascrive la destinazione
 * (EEXIST, vedi libc.h), e non e' un capriccio — e' il prezzo della garanzia
 * che i blocchi non si spostino.
 *
 * ! IL TEMPORANEO E' IN OTTO PUNTO TRE E MAIUSCOLO, e sta nella STESSA
 * directory della destinazione. Nella stessa perche' rename() non attraversa
 * i montaggi; in otto punto tre perche' su FAT i nomi lunghi, da noi, sono in
 * sola lettura — un temporaneo che non si puo' creare renderebbe impossibile
 * copiare proprio sui dischetti.
 * ============================================================================= */
static int copia_file_sicura(const char *da, const char *a, int *mezzo)
{
    struct stat st;
    char tmp[PERC_MAX];
    int  i;

    *mezzo = 0;

    /* Se la destinazione non c'e', non c'e' niente da proteggere. */
    if (stat(a, &st) != 0) return copia_file(da, a);

    strncpy(tmp, a, PERC_MAX - 1);
    tmp[PERC_MAX - 1] = '\0';
    i = (int)strlen(tmp);
    while (i > 0 && tmp[i - 1] != '/') i--;
    if ((unsigned int)i + 10 >= PERC_MAX) return 0;
    tmp[i] = '\0';
    strcat(tmp, "FMTMP.TMP");

    if (!copia_file(da, tmp)) { unlink(tmp); return 0; }
    if (unlink(a) != 0)       { unlink(tmp); return 0; }
    if (rename(tmp, a) != 0) {
        /* ! QUI IL VECCHIO NON C'E' PIU' E IL NUOVO HA UN ALTRO NOME. E' la
         * sola finestra in cui questa strada e' peggio di una scrittura
         * diretta, ed e' larga una rename() dentro la stessa directory. Chi
         * lo legge sa dove sono i suoi byte, che e' il minimo dovuto. */
        *mezzo = 1;
        return 0;
    }
    return 1;
}

/* =============================================================================
 * Copiare e spostare
 * ============================================================================= */
/* Rende 1 se ha fatto, 0 se non c'era niente da fare, e un numero negativo se
 * e' andata storta: -1 la copia, -2 dentro se stesso, -3 copiato ma non
 * tolto, -4 la sostituzione lasciata a meta'. */
static int fai_uno(const char *sorg, int e_dir, const char *dest, int sposta,
                   unsigned int *nfile)
{
    int r, mezzo = 0;

    if (strcmp(sorg, dest) == 0) return 0;
    if (e_dir && e_dentro(sorg, dest)) return -2;

    /* ! SPOSTARE DENTRO LA STESSA DIRECTORY NON MUOVE UN BYTE, e provarlo per
     * primo non e' un'ottimizzazione: rename() non sposta i blocchi, quindi
     * non puo' fallire a meta' lasciando due copie mezze scritte. Fuori dalla
     * directory la nostra rename() rende ENOSYS (vedi libc.h) e allora non
     * resta che copiare e cancellare — che e' un'altra cosa, e infatti puo'
     * fallire in mezzo. */
    if (sposta && rename(sorg, dest) == 0) { (*nfile)++; return 1; }

    if (e_dir) {
        r = copia_albero(sorg, dest, 0);
        if (r < 0) return -1;
        *nfile += (unsigned int)r;
    } else {
        if (!copia_file_sicura(sorg, dest, &mezzo)) return mezzo ? -4 : -1;
        (*nfile)++;
    }

    /* ! L'ORIGINALE SI TOGLIE SOLO A COPIA FINITA. Uno spostamento e' una
     * copia piu' una cancellazione, e l'ordine fra le due e' tutta la
     * differenza fra «e' andata male» e «l'ho perso». */
    if (sposta) {
        g_canc_fermi = 0;
        (void)cancella_albero(sorg, e_dir, 0);
        if (g_canc_fermi) return -3;
    }

    return 1;
}

/* La destinazione di una voce del gruppo: il percorso battuto quando la voce
 * e' una sola, altrimenti quel percorso piu' il nome della voce. */
static void destinazione_di(unsigned int i, const char *dest, int uno_solo,
                            char *out, unsigned int max)
{
    if (uno_solo) {
        strncpy(out, dest, max - 1);
        out[max - 1] = '\0';
    } else {
        unisci(out, max, dest, base(g_nome[i]));
    }
}

/* La destinazione gia' decisa (un trascinamento su una cartella dell'albero):
 * allora non si chiede. 0 = si chiede col dialogo, come sempre. */
static const char *g_dest_fissa = 0;

static void comando_copia(int sposta)
{
    char dest[PERC_MAX], sorg[PERC_MAX], d[PERC_MAX];
    struct stat st;
    unsigned int i, nfile = 0, esistono = 0, fatte = 0;
    int uno_solo, falliti = 0, saltati = 0;

    set_costruisci();
    if (g_set_n == 0) {
        strcpy(g_avviso, "non c'e' niente di scelto a destra");
        return;
    }
    uno_solo = (g_set_n == 1);

    /* ! LA DESTINAZIONE ARRIVA GIA' SCRITTA. Con una voce sola si parte dal
     * suo percorso, perche' quasi sempre si vuole lo stesso nome in un'altra
     * directory e riscrivere un nome lungo e' il modo piu' facile di
     * sbagliarlo. Con piu' voci quel nome non esiste: si parte da dove si e'.
     *
     * ! E CON PIU' VOCI LA DESTINAZIONE E' UNA DIRECTORY CHE ESISTE. Dieci
     * file non possono diventare un file solo, e creare la directory per conto
     * nostro vorrebbe dire indovinare cosa si e' battuto — un nome nuovo o un
     * nome sbagliato. Meglio dirlo. */
    if (uno_solo) voce_percorso(g_set[0], dest, sizeof(dest));
    else {
        strncpy(dest, g_dir, PERC_MAX - 1);
        dest[PERC_MAX - 1] = '\0';
    }

    if (g_dest_fissa) {
        strncpy(dest, g_dest_fissa, PERC_MAX - 1);
        dest[PERC_MAX - 1] = '\0';
    } else if (!ex_dlg_salva(dest, PERC_MAX)) {
        strcpy(g_avviso, sposta ? "spostamento annullato" : "copia annullata");
        return;
    }

    /* ! UNA VOCE SOLA SU UNA DIRECTORY CHE ESISTE VUOL DIRE «DENTRO», come su
     * ogni cp da cinquant'anni: chi sceglie /tmp nel dialogo non sta chiedendo
     * di sostituire /tmp con il suo file — cosa che oltretutto non si puo'
     * fare. Da qui in giu' e' un gruppo come un altro. */
    if (uno_solo && stat(dest, &st) == 0 && S_ISDIR(st.st_mode)) uno_solo = 0;

    if (!uno_solo && (stat(dest, &st) != 0 || !S_ISDIR(st.st_mode))) {
        sprintf(g_avviso, "%u voci vogliono una directory che esiste, e %s non lo e'",
                g_set_n, dest);
        return;
    }

    /* ! SI CHIEDE UNA VOLTA SOLA, PRIMA, E NON UNA PER FILE. Con venti file
     * una domanda per ognuno e' una domanda a cui si risponde senza leggere —
     * cioe' peggio di non chiedere. Il conto si fa con una stat per voce, che
     * costa quanto leggere la directory. */
    for (i = 0; i < g_set_n; i++) {
        destinazione_di(g_set[i], dest, uno_solo, d, sizeof(d));
        if (stat(d, &st) == 0) esistono++;
    }
    if (esistono > 0) {
        char t[200];

        sprintf(t, "Nella destinazione %u voci esistono gia'.  "
                   "Le sostituisco con quelle scelte?", esistono);
        if (!ex_dlg_conferma("Esiste gia'", t, "Sostituisci", "Annulla")) {
            strcpy(g_avviso, "annullato: non ho toccato niente");
            return;
        }
    }

    for (i = 0; i < g_set_n; i++) {
        int r;

        voce_percorso(g_set[i], sorg, sizeof(sorg));
        destinazione_di(g_set[i], dest, uno_solo, d, sizeof(d));

        r = fai_uno(sorg, g_dir_flag[g_set[i]], d, sposta, &nfile);
        if (r == 1) { fatte++; continue; }
        if (r == 0) { saltati++; continue; }
        if (r == -2) {
            sprintf(g_avviso, "%s sta dentro se stesso: non la tocco", sorg);
            falliti++;
            continue;
        }
        if (r == -3) {
            sprintf(g_avviso, "copiato %s ma l'originale non si cancella: %s",
                    sorg, strerror(errno));
            falliti++;
            continue;
        }
        if (r == -4) {
            sprintf(g_avviso, "ATTENZIONE: %s e' nel file FMTMP.TMP accanto "
                              "alla destinazione", sorg);
            falliti++;
            continue;
        }
        if (r < 0) falliti++;
    }

    /* ! SPOSTANDO SI CONTANO LE VOCI, COPIANDO I FILE, e non e' pignoleria:
     * uno spostamento dentro la stessa directory e' una rename(), che di file
     * non ne tocca nessuno — «spostati 0 file» sarebbe una bugia su un lavoro
     * riuscito. Le voci sono quel che l'utente ha scelto, e quelle si contano
     * in tutt'e due i casi. */
    if (falliti == 0 && saltati == 0) {
        if (sposta) sprintf(g_avviso, "spostate %u voci in %s", fatte, dest);
        else        sprintf(g_avviso, "copiati %u file in %s", nfile, dest);
    } else if (!g_avviso[0]) {
        sprintf(g_avviso, "%s: %u voci fatte, %d non riuscite, %d saltate",
                sposta ? "spostamento" : "copia", fatte, falliti, saltati);
    }

    leggi(g_dir);
}

/* =============================================================================
 * Cancellare
 * ============================================================================= */
static void comando_cancella(void)
{
    char perc[PERC_MAX], t[220], resta[PERC_MAX + 120];
    unsigned int i, nfile = 0, nbyte = 0, tolti = 0;

    set_costruisci();
    if (g_set_n == 0) {
        strcpy(g_avviso, "non c'e' niente di scelto a destra");
        return;
    }

    for (i = 0; i < g_set_n; i++) {
        voce_percorso(g_set[i], perc, sizeof(perc));
        conta(perc, g_dir_flag[g_set[i]], 0, &nfile, &nbyte);
    }

    /* ! LA DOMANDA DICE QUANTI E QUANTO, e con una voce sola dice anche QUALE.
     * Un conto senza nome davanti a un file solo fa fermare a chiedersi
     * «quale?», ed e' proprio il momento in cui si preme Invio per scoprirlo. */
    if (g_set_n == 1) {
        voce_percorso(g_set[0], perc, sizeof(perc));
        sprintf(t, "Cancello %s: %u file, %u byte.  Non si torna indietro.",
                base(perc), nfile, nbyte);
    } else {
        sprintf(t, "Cancello %u voci scelte: %u file, %u byte.  "
                   "Non si torna indietro.", g_set_n, nfile, nbyte);
    }

    if (!ex_dlg_conferma("Cancella", t, "Cancella", "Annulla")) {
        strcpy(g_avviso, "cancellazione annullata");
        return;
    }

    g_canc_fermi = 0;
    for (i = 0; i < g_set_n; i++) {
        voce_percorso(g_set[i], perc, sizeof(perc));
        tolti += (unsigned int)cancella_albero(perc, g_dir_flag[g_set[i]], 0);
    }

    if (g_canc_fermi == 0) {
        sprintf(g_avviso, "cancellate %u voci", tolti);
    } else {
        /* ! IN A WINDOW: half a folder gone is what spoilt Firefox's profiles,
         * and a line in the status bar is not read. */
        snprintf(resta, sizeof(resta), "Cancellate %u voci, %u restano. La prima: %s. "
                 "Forse un programma le sta usando: chiudilo e riprova.",
                 tolti, g_canc_fermi, g_canc_primo);
        sprintf(g_avviso, "cancellate %u voci, %u restano", tolti, g_canc_fermi);
        ex_dlg_avviso("Cancella", resta);
    }

    leggi(g_dir);
}

/* =============================================================================
 * A new directory
 *
 * ! IT IS BORN UNDER THE ONE PICKED IN THE TREE, NOT UNDER THE ONE SHOWN ON THE
 * RIGHT, and it was asked for that way for a reason that only shows when the
 * two differ: after a search the list on the right shows hits scattered all
 * over the disk, and "in here" no longer means anything. The tree, instead,
 * always points at ONE place.
 *
 * ! AND THE PLACE IS WRITTEN IN THE QUESTION. Creating a directory is about to
 * change the disk: seeing the path in the window, before typing the name, is
 * the difference between creating it where you meant to and finding out later.
 *
 * ! THE DIALOG IS NOT NEW: ex_dlg_riga is exactly this window - title,
 * question, one box, two buttons - and it is the one "Cerca" uses.
 * ============================================================================= */
static void comando_nuova_dir(void)
{
    unsigned int s = ex_list_get_selected(g_albero);
    char  dove[PERC_MAX], perc[PERC_MAX], domanda[PERC_MAX + 64];
    static char nome[DIRENT_NAME_MAX] = "";

    if (s >= g_nodi) {
        strcpy(g_avviso, "scegli prima una cartella nell'albero a sinistra");
        return;
    }
    percorso_nodo((int)s, dove, sizeof(dove));

    sprintf(domanda, "Il nome della cartella nuova, dentro %s:", dove);
    /* ! AND THE BUTTON SAYS "CREA", not "Va bene". On 22 September 2026 it said
     * "Va bene" because the captions of ex_dlg_riga were fixed, and it was
     * written here that this would change the day that file was touched for
     * something else: that day came (ex_dlg_chiedi). A button that names the
     * action is read without re-reading the question. */
    if (!ex_dlg_chiedi("Nuova directory", domanda, "Crea",
                       nome, sizeof(nome))) {
        strcpy(g_avviso, "non ho creato niente");
        return;
    }
    if (!nome[0]) {
        strcpy(g_avviso, "non hai scritto nessun nome");
        return;
    }

    unisci(perc, sizeof(perc), dove, nome);

    if (mkdir(perc, 0755) != 0) {
        /* ! "IT ALREADY EXISTS" IS SAID, NOT SWALLOWED: whoever typed a name
         * that is taken wants to know at once, not when they walk into it. */
        sprintf(g_avviso, "non creata: %s", strerror(errno));
        return;
    }

    sprintf(g_avviso, "creata %s", perc);

    /* The tree has one child more: that node is closed and reopened, which is
     * the shortest way to read it again. And the list on the right is reread
     * only if it is looking at that very directory. */
    if (g_nodo[s].aperto) { albero_chiudi((int)s); albero_espandi((int)s); }
    albero_mostra();
    ex_list_select(g_albero, s);

    if (strcmp(dove, g_dir) == 0) leggi(g_dir);
}

/* =============================================================================
 * Rename (@FILEMGR-OPS, 27 September 2026)
 *
 * Moving within the same directory already renamed, but through a «save as»
 * dialog: the long way to change two letters. This asks for the name alone,
 * with the old one already in the box.
 *
 * ! THE ROW WITH THE CURSOR, NOT THE MARKED ONES: a new name belongs to one
 * thing. And a «/» in the name is refused — that is a move, and Sposta is
 * there for it.
 * ============================================================================= */
static void comando_rinomina(void)
{
    unsigned int s = ex_list_get_selected(g_elenco);
    char  da[PERC_MAX], a[PERC_MAX], dir[PERC_MAX], domanda[PERC_MAX + 32];
    char  nome[DIRENT_NAME_MAX];
    char *u;
    int   e_dir;
    unsigned int i;

    if (s >= g_voci || !voce_percorso(s, da, sizeof(da))) {
        strcpy(g_avviso, "scegli prima una riga a destra");
        return;
    }
    e_dir = g_dir_flag[s];
    strncpy(nome, base(da), sizeof(nome) - 1);
    nome[sizeof(nome) - 1] = '\0';

    sprintf(domanda, "Il nome nuovo di %s:", nome);
    if (!ex_dlg_chiedi("Rinomina", domanda, "Rinomina", nome, sizeof(nome)) ||
        !nome[0] || strcmp(nome, base(da)) == 0) {
        strcpy(g_avviso, "nome lasciato com'era");
        return;
    }
    if (strchr(nome, '/')) {
        strcpy(g_avviso, "un nome non contiene \"/\": per spostare c'e' Sposta");
        return;
    }

    strncpy(dir, da, sizeof(dir) - 1);
    dir[sizeof(dir) - 1] = '\0';
    u = strrchr(dir, '/');
    if (u == dir) dir[1] = '\0'; else if (u) *u = '\0';
    unisci(a, sizeof(a), dir, nome);

    if (access(a, 0) == 0) {
        sprintf(g_avviso, "%s esiste gia': non l'ho toccato", nome);
        return;
    }
    if (rename(da, a) != 0) {
        sprintf(g_avviso, "non rinominato: %s", strerror(errno));
        return;
    }
    sprintf(g_avviso, "%s ora si chiama %s", base(da), nome);

    /* A directory is also in the tree: its parent node is read again. */
    if (e_dir)
        for (i = 0; i < g_nodi; i++) {
            char p[PERC_MAX];

            percorso_nodo((int)i, p, sizeof(p));
            if (strcmp(p, dir) == 0 && g_nodo[i].aperto) {
                albero_chiudi((int)i);
                albero_espandi((int)i);
                albero_mostra();
                break;
            }
        }
    if (g_da_ricerca) strcpy(g_nome[s], a);   /* the hit keeps its full path */
    else              leggi(g_dir);
}

/* =============================================================================
 * I segni
 * ============================================================================= */
static void segna_toggle(void)
{
    unsigned int s = ex_list_get_selected(g_elenco);

    if (s >= g_voci) return;

    g_segno[s] = (unsigned char)!g_segno[s];
    elenco_mostra();

    /* ! E IL CURSORE SCENDE DI UNA RIGA, come su ogni file manager da
     * trent'anni: segnare dieci file di fila dev'essere un gesto ripetuto
     * dieci volte, non dieci gesti da due tasti. */
    ex_list_select(g_elenco, (s + 1 < g_voci) ? s + 1 : s);
}

static void segna_tutti(int si)
{
    unsigned int s = ex_list_get_selected(g_elenco);
    unsigned int i;

    for (i = 0; i < g_voci; i++) g_segno[i] = (unsigned char)(si ? 1 : 0);

    /* elenco_mostra() svuota la lista, e con lei la riga scelta: si rimette
     * dov'era, o il cursore salterebbe in cima a ogni «segna tutto». */
    elenco_mostra();
    if (s < g_voci) ex_list_select(g_elenco, s);
}

/* =============================================================================
 * Cercare
 *
 * ! I RISULTATI VANNO NELL'AREA DI DESTRA, non in una finestra nuova. Un
 * elenco di risultati e' un elenco di file: farne un posto a parte vorrebbe
 * dire un secondo modo di aprirli, di copiarli e di guardarli. Cosi' invece un
 * risultato si apre con l'Invio come qualunque altra voce — e per far tornare
 * l'elenco vero basta scegliere una directory a sinistra.
 * ============================================================================= */
static void cerca_giu(const char *dir, const char *pezzo, int giu,
                      unsigned int *quanti)
{
    DirEntry v[8];
    int start = 0, n, i;

    if (giu > PROFONDITA) return;

    while ((n = listdir_from(dir, v, 8, start)) > 0) {
        for (i = 0; i < n; i++) {
            char perc[PERC_MAX];

            if (v[i].name[0] == '.' &&
                (v[i].name[1] == '\0' ||
                 (v[i].name[1] == '.' && v[i].name[2] == '\0'))) continue;

            unisci(perc, sizeof(perc), dir, v[i].name);

            if (strstr(v[i].name, pezzo) != 0) {
                struct stat st;

                if (!voci_posto(*quanti)) {
                    strcpy(g_avviso, "memoria finita: non tutti i risultati");
                    return;
                }
                strncpy(g_nome[*quanti], perc, DIRENT_NAME_MAX - 1);
                g_nome[*quanti][DIRENT_NAME_MAX - 1] = '\0';
                g_dir_flag[*quanti] = v[i].is_dir;
                g_dim[*quanti]      = v[i].size;
                if (stat(perc, &st) == 0) { g_data[*quanti] = st.st_mtime; g_modo[*quanti] = (unsigned int)st.st_mode; }
                else { g_data[*quanti] = 0; g_modo[*quanti] = v[i].is_dir ? S_IFDIR : 0; }
                (*quanti)++;
            }

            if (v[i].is_dir) cerca_giu(perc, pezzo, giu + 1, quanti);
        }
        start += n;
        if (n < 8) break;
    }
}

static void comando_cerca(void)
{
    static char pezzo[64] = "";
    unsigned int quanti = 0;

    if (!ex_dlg_riga("Cerca", "Parte del nome da cercare, qui sotto:",
                     pezzo, sizeof(pezzo))) {
        strcpy(g_avviso, "ricerca annullata");
        return;
    }
    if (!pezzo[0]) {
        strcpy(g_avviso, "non hai scritto niente da cercare");
        return;
    }

    /* Stessa ragione di leggi(): i segni sono delle righe che c'erano, e
     * queste sono righe nuove. */
    if (g_voci_posti) memset(g_segno, 0, g_voci_posti);

    cerca_giu(g_dir, pezzo, 0, &quanti);

    g_voci = quanti;
    g_da_ricerca = 1;

    /* ! I RISULTATI SI ORDINANO COME L'ELENCO, con la colonna che l'utente ha
     * scelto: una ricerca che rende quaranta file non e' meno bisognosa di
     * ordine di una directory che ne ha quaranta. E le cartelle restano in
     * cima anche qui, perche' li' si puo' entrare. */
    ordina();
    elenco_mostra();
    sprintf(g_avviso, "%s: %u trovati sotto %s", pezzo, quanti, g_dir);
}

/* =============================================================================
 * Le scelte
 * ============================================================================= */
/* ! IL SEGNO STA IN UNA COLONNA CHE SI SA CONTARE. La riga la costruisce
 * albero_mostra(): due spazi per livello, poi «+» o «-», poi uno spazio, poi
 * il nome. Quindi il segno di un nodo di livello n e' nella colonna 2n, e lo
 * spazio subito dopo nella 2n+1 — che si accetta anche lui, perche' un bersaglio
 * di otto pixel si manca. Se albero_mostra() cambiasse indentazione, questa
 * dovrebbe cambiare con lei: sono le due meta' della stessa convenzione. */
static int sul_segno(unsigned int nodo, int col)
{
    int c;

    if (col < 0 || nodo >= g_nodi) return 0;      /* -1 = venuto da tastiera */
    c = (int)g_nodo[nodo].liv * 2;
    return col == c || col == c + 1;
}

/* `apri` = si e' chiesto di aprire (Invio o doppio clic); `col` = la colonna
 * del clic dentro la riga, -1 se il comando viene dalla tastiera. */
static void scegli_albero(int apri, int col)
{
    unsigned int s = ex_list_get_selected(g_albero);
    char perc[PERC_MAX];
    int  segno;

    if (s >= g_nodi) return;

    segno = sul_segno(s, col);

    percorso_nodo((int)s, perc, sizeof(perc));
    vai(perc);

    /* ! IL CLIC MOSTRA, L'APERTURA ESPANDE. Sono due desideri diversi e vanno
     * distinti: chi scorre l'albero con le frecce vuole vedere il contenuto
     * cambiare a destra senza che l'albero gli si apra sotto le mani, e chi
     * batte Invio o fa doppio clic ha chiesto proprio di scendere.
     *
     * ! E IL SEGNO E' LA TERZA VIA, quella che ci si aspetta guardandolo. Un
     * «+» disegnato accanto a una directory dice «qui sotto c'e' dell'altro»:
     * chi ce lo vede lo preme, e prima di oggi non succedeva niente — il segno
     * era un disegno e basta. Premerlo apre SENZA doppio clic, che e' il senso
     * di averlo messo li'. */
    if (!apri && !segno) return;

    if (g_nodo[s].aperto) albero_chiudi((int)s);
    else                  albero_espandi((int)s);
    albero_mostra();
    ex_list_select(g_albero, s);
}

static void scegli_elenco(int apri)
{
    char         perc[PERC_MAX];
    unsigned int s = ex_list_get_selected(g_elenco);

    if (!apri) return;
    if (!voce_percorso(s, perc, sizeof(perc))) return;

    if (!g_dir_flag[s]) { apri_file(perc); return; }

    /* Una directory scelta a destra si apre a destra E si apre a sinistra:
     * sono la stessa directory, e vederla in un posto solo vorrebbe dire un
     * albero che dice una cosa e un elenco che ne dice un'altra. */
    vai(perc);
    {
        int nodo = albero_apri_fino_a(perc);

        if (nodo >= 0) {
            albero_espandi(nodo);
            albero_mostra();
            ex_list_select(g_albero, (unsigned int)nodo);
        } else {
            albero_mostra();
        }
    }
}

/* =============================================================================
 * La disposizione, che cambia con la finestra
 * ============================================================================= */
static int      g_fin_w = FIN_W, g_fin_h = FIN_H;   /* l'ultima misura nota */
static int      g_separa = 0;                       /* 1 = lo si sta trascinando */
static ExWindow g_et_cartelle;

/* Dove sta scritta la larghezza scelta; fai = 1 crea le directory. */
static int separatore_cfg(char *out, int max, int fai)
{
    const char *casa = getenv("HOME");
    char d[PERC_MAX];

    if (!casa || !casa[0] || strcmp(casa, "/") == 0) casa = "/root";
    if (fai) {
        snprintf(d, sizeof(d), "%s/.exwin", casa);        mkdir(d, 0700);
        snprintf(d, sizeof(d), "%s/.exwin/config", casa); mkdir(d, 0700);
    }
    return snprintf(out, (size_t)max, "%s/.exwin/config/filemgr.cfg", casa) < max;
}

/* "chiave = N" at the start of a line, or -1 */
static int cfg_numero(const char *t, const char *chiave)
{
    size_t      l = strlen(chiave);
    const char *q = t;

    for (; q && *q; q = strchr(q, '\n'), q = q ? q + 1 : 0) {
        const char *r = q;

        if (strncmp(r, chiave, l) != 0) continue;
        r += l;
        while (*r == ' ') r++;
        if (*r != '=') continue;
        return atoi(r + 1);
    }
    return -1;
}

static void separatore_leggi(void)
{
    char   p[PERC_MAX], *t = 0, *r;
    size_t lung = 0, posti = 0;
    int    fd, n;

    if (!separatore_cfg(p, sizeof(p), 0)) return;
    fd = open(p, O_RDONLY);
    if (fd < 0) return;
    /* (0.020) the whole file: the disco lines have no cap */
    for (;;) {
        if (posti - lung < 512) {
            char *nt = (char *)realloc(t, posti + 2048);
            if (!nt) break;
            t = nt;
            posti += 2048;
        }
        n = (int)read(fd, t + lung, (unsigned int)(posti - lung - 1));
        if (n <= 0) break;
        lung += (size_t)n;
    }
    close(fd);
    if (!t) return;
    t[lung] = '\0';
    /* (0.020, voce 156) "disco = PATH" lines; "dischi = 0" = none wanted */
    for (r = t; r && *r; r = strchr(r, '\n'), r = r ? r + 1 : 0) {
        char riga[PERC_MAX];
        const char *q;
        size_t l = 0;

        if (strncmp(r, "disco", 5) != 0 || r[5] == 'i') continue;
        q = r + 5;
        while (*q == ' ') q++;
        if (*q != '=') continue;
        q++;
        while (q[l] && q[l] != '\n' && l < sizeof(riga) - 1) l++;
        memcpy(riga, q, l);
        riga[l] = '\0';
        if (!g_dischi_letti) { dischi_svuota(); g_dischi_letti = 1; }
        dischi_aggiungi(riga);
    }
    if (cfg_numero(t, "dischi") == 0) { dischi_svuota(); g_dischi_letti = 1; }
    n = cfg_numero(t, "albero");
    if (n >= ALBERO_W_MIN && n <= 1600) g_albero_w = n;
    n = cfg_numero(t, "nascosti");
    if (n == 0 || n == 1) g_vedi_nascosti = n;
    n = cfg_numero(t, "estensione");
    if (n == 0 || n == 1) g_vedi_estensione = n;
    n = cfg_numero(t, "vista");
    if (n == 0 || n == 16 || n == 48) g_vista = n;
    free(t);
}

static void separatore_salva(void)
{
    char p[PERC_MAX], t[192];
    int  fd, n;

    if (!separatore_cfg(p, sizeof(p), 1)) return;
    fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;         /* sistema in sola lettura: vale fino alla chiusura */
    n = snprintf(t, sizeof(t), "# filemgr: lo riscrive il file manager.\nalbero = %d\n"
                 "nascosti = %d\nestensione = %d\nvista = %d\n", g_albero_w, g_vedi_nascosti,
                 g_vedi_estensione, g_vista);
    write(fd, t, (unsigned int)n);
    /* (0.020) the disks; with none chosen a line says so, or / would come
     * back by default at the next start */
    {
        unsigned int i;

        if (g_dischi_n == 0) write(fd, "dischi = 0\n", 11);
        for (i = 0; i < g_dischi_n; i++) {
            write(fd, "disco = ", 8);
            write(fd, g_dischi[i], (unsigned int)strlen(g_dischi[i]));
            write(fd, "\n", 1);
        }
    }
    close(fd);
}

static void disponi(int w, int h);

/* Il separatore a x (coordinate della finestra): tutto il resto segue. */
static void separatore_metti(int x)
{
    int nuovo = x - 4 - SEPARA_W / 2;

    if (nuovo > g_fin_w - 14 - ELENCO_W_MIN) nuovo = g_fin_w - 14 - ELENCO_W_MIN;
    if (nuovo < ALBERO_W_MIN) nuovo = ALBERO_W_MIN;
    if (nuovo == g_albero_w) return;
    g_albero_w = nuovo;
    disponi(g_fin_w, g_fin_h);
}

static void disponi(int w, int h)
{
    /* ! SOTTO L'INTESTAZIONE, COME ALLA NASCITA. Qui mancava INTEST_H: al
     * primo ridimensionamento le due liste salivano sopra «Cartelle» e sopra
     * i pulsanti delle colonne, e non si poteva piu' ordinare. Si e' visto
     * col pulsante «a tutto schermo» (10 ottobre 2026); con la presa
     * nell'angolo succedeva da sempre. */
    int alt = h - CIMA - 4 - INTEST_H - BASSO;

    if (alt < 40) alt = 40;
    g_fin_w = w;
    g_fin_h = h;
    /* Una finestra stretta non deve lasciare l'elenco senza posto. */
    if (g_albero_w > w - 14 - ELENCO_W_MIN) g_albero_w = w - 14 - ELENCO_W_MIN;
    if (g_albero_w < ALBERO_W_MIN) g_albero_w = ALBERO_W_MIN;

    ex_move(g_albero, 4, CIMA + 4 + INTEST_H);
    ex_resize(g_albero, ALBERO_W, alt);

    ex_move(g_elenco, ALBERO_W + 10, CIMA + 4 + INTEST_H);
    ex_resize(g_elenco, w - ALBERO_W - 14, alt);

    ex_move(g_stato, 6, h - BASSO + 2);
    ex_resize(g_stato, w - 12, 16);
    if (g_dischi_et) {
        ex_move(g_dischi_et, 6, g_dischi_n ? h - 22 : h + 10);   /* none: out of sight */
        ex_resize(g_dischi_et, w - 12, 16);
    }

    /* L'intestazione sta sopra le colonne dell'elenco, e l'elenco si e'
     * mosso: il margine «ricordato» si dimentica, cosi' si rimette. */
    if (g_et_cartelle) ex_resize(g_et_cartelle, ALBERO_W - 8, 14);
    g_int_margine = (unsigned int)-1;
    intestazione_incolonna();
}

/* =============================================================================
 * Opzioni > Visualizzazione (0.016, voce 114): hidden files and extensions
 * ============================================================================= */
static int      g_vis_fatto;                /* 0 open, 1 saved, -1 cancelled */

static long vis_proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    if (msg == EXM_COMMAND && wp == ID_VIS_OK) { g_vis_fatto = 1;  return 0; }
    if (msg == EXM_COMMAND && wp == ID_VIS_NO) { g_vis_fatto = -1; return 0; }
    if (msg == EXM_CLOSE)                      { g_vis_fatto = -1; return 0; }
    if (msg == EXM_KEY && (wp & KBD_KEY_MASK) == 27) { g_vis_fatto = -1; return 0; }
    return ex_default_proc(f, msg, wp, lp);
}

static void separatore_salva(void);

/* (0.019, voce 145) details, big or small icons: at once, and saved */
static void vista_cambia(int v)
{
    if (v == g_vista) return;
    g_vista = v;
    ex_list_set_view(g_elenco, v);
    elenco_mostra();
    separatore_salva();
    ridisegna();
}

static void visualizzazione(void)
{
    ExWindow     f, c_nasc, c_est;
    ExMsg        m;
    unsigned int sw = 0, sh = 0;
    int          w = 420, h = 150;

    ex_screen_size(&sw, &sh);
    g_vis_fatto = 0;
    f = ex_create("window", "Visualizzazione",
                  EX_CAPTION | EX_BORDER | EX_CLOSEBOX | EX_TOPMOST | EX_MODAL,
                  ((int)sw - w) / 2, ((int)sh - h) / 2, w, h, 0, 0, vis_proc);
    if (!f) return;
    c_nasc = ex_create("checkbox", "Mostra i file e le cartelle nascosti (.nome)",
                       EX_CHILD, 16, 16, w - 32, 22, f, ID_VIS_NASC, 0);
    c_est  = ex_create("checkbox", "Mostra l'estensione dei file (nota.txt, non nota)",
                       EX_CHILD, 16, 46, w - 32, 22, f, ID_VIS_EST, 0);
    ex_set_checked(c_nasc, g_vedi_nascosti);
    ex_set_checked(c_est, g_vedi_estensione);
    ex_create("button", "Salva",   EX_CHILD, w - 196, h - 40, 84, 26, f, ID_VIS_OK, 0);
    ex_create("button", "Annulla", EX_CHILD, w - 104, h - 40, 84, 26, f, ID_VIS_NO, 0);
    ex_set_focus(c_nasc);
    ex_default_proc(f, EXM_PAINT, 0, 0);
    ex_update(f);
    while (g_vis_fatto == 0 && ex_get_message(&m)) ex_dispatch(&m);

    if (g_vis_fatto == 1) {
        int nasc = ex_is_checked(c_nasc) ? 1 : 0, cambia_albero = nasc != g_vedi_nascosti;

        g_vedi_nascosti   = nasc;
        g_vedi_estensione = ex_is_checked(c_est) ? 1 : 0;
        separatore_salva();
        ex_destroy(f);
        if (cambia_albero) {
            /* the tree again from the root, open down to where we are */
            albero_chiudi(0);
            albero_espandi(0);
            albero_apri_fino_a(g_dir);
            albero_mostra();
        }
        leggi(g_dir);
        ridisegna();
        return;
    }
    ex_destroy(f);
}

/* =============================================================================
 * Opzioni > Spazio dei dischi... (0.020, voce 156): the folders whose volume
 * the status line shows. A path typed in the box, or Questa cartella.
 * ============================================================================= */
static int      g_dsc_fatto;                /* 0 open, 1 saved, -1 cancelled */
static ExWindow g_dsc_lista, g_dsc_testo;
static char   **g_dsc;                      /* the copy being edited */
static unsigned int g_dsc_n;

static void dsc_mostra(void)
{
    unsigned int i;

    ex_list_clear(g_dsc_lista);
    for (i = 0; i < g_dsc_n; i++) ex_list_add(g_dsc_lista, g_dsc[i]);
}

static long dsc_proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    if (msg == EXM_COMMAND) {
        if (wp == ID_DSC_OK) { g_dsc_fatto = 1;  return 0; }
        if (wp == ID_DSC_NO) { g_dsc_fatto = -1; return 0; }
        if (wp == ID_DSC_AGG || wp == ID_DSC_QUI ||
            (wp == ID_DSC_TESTO && EX_IS_OPEN(lp))) {
            const char *t = wp == ID_DSC_QUI ? g_dir : ex_get_text(g_dsc_testo);

            if (!t || !t[0]) return 0;      /* nothing typed: nothing to add */
            if (t[0] != '/') {
                ex_dlg_avviso("Spazio dei dischi",
                              "Scrivi un percorso che comincia con /, per esempio /cdrom.");
                return 0;
            }
            if (dischi_aggiungi(t)) {
                g_dsc = g_dischi;
                g_dsc_n = g_dischi_n;
                dsc_mostra();
            }
            ex_set_text(g_dsc_testo, "");
            ex_default_proc(f, EXM_PAINT, 0, 0);
            ex_update(f);
            return 0;
        }
        if (wp == ID_DSC_TOGLI && g_dischi_n) {
            unsigned int k = ex_list_get_selected(g_dsc_lista);

            if (k < g_dischi_n) {
                free(g_dischi[k]);
                memmove(&g_dischi[k], &g_dischi[k + 1], (g_dischi_n - k - 1) * sizeof(char *));
                g_dischi_n--;
                g_dsc_n = g_dischi_n;
                dsc_mostra();
                if (g_dischi_n) ex_list_select(g_dsc_lista, k < g_dischi_n ? k : g_dischi_n - 1);
            }
            return 0;
        }
    }
    if (msg == EXM_CLOSE)                      { g_dsc_fatto = -1; return 0; }
    if (msg == EXM_KEY && (wp & KBD_KEY_MASK) == 27) { g_dsc_fatto = -1; return 0; }
    return ex_default_proc(f, msg, wp, lp);
}

static void spazio_dischi(void)
{
    ExWindow     f;
    ExMsg        m;
    unsigned int sw = 0, sh = 0, i, prima_n = g_dischi_n;
    char       **prima = 0;
    int          w = 460, h = 300;

    /* the list is edited in place, a copy kept for Annulla */
    if (prima_n) {
        prima = (char **)malloc(prima_n * sizeof(char *));
        if (!prima) return;
        for (i = 0; i < prima_n; i++) prima[i] = strdup(g_dischi[i]);
    }
    ex_screen_size(&sw, &sh);
    g_dsc_fatto = 0;
    f = ex_create("window", "Spazio dei dischi",
                  EX_CAPTION | EX_BORDER | EX_CLOSEBOX | EX_TOPMOST | EX_MODAL,
                  ((int)sw - w) / 2, ((int)sh - h) / 2, w, h, 0, 0, dsc_proc);
    if (!f) goto fine;
    ex_create("label", "Cartelle di cui la barra in basso mostra lo spazio del disco:",
              EX_CHILD, 16, 10, w - 32, 16, f, 0, 0);
    /* the buttons as wide as "Questa cartella" (15 characters of 8 px) */
    g_dsc_lista = ex_create("list", "", EX_CHILD, 16, 30, w - 172, 150, f, ID_DSC_LISTA, 0);
    ex_create("button", "Togli",           EX_CHILD, w - 148, 30, 132, 26, f, ID_DSC_TOGLI, 0);
    ex_create("button", "Questa cartella", EX_CHILD, w - 148, 62, 132, 26, f, ID_DSC_QUI, 0);
    g_dsc_testo = ex_create("textbox", "", EX_CHILD, 16, 190, w - 172, 24, f, ID_DSC_TESTO, 0);
    ex_create("button", "Aggiungi", EX_CHILD, w - 148, 190, 132, 26, f, ID_DSC_AGG, 0);
    ex_create("label", "Esempio: / e /cdrom. Si aggiorna ogni 5 secondi.",
              EX_CHILD, 16, 222, w - 32, 16, f, 0, 0);
    ex_create("button", "Salva",   EX_CHILD, w - 196, h - 40, 84, 26, f, ID_DSC_OK, 0);
    ex_create("button", "Annulla", EX_CHILD, w - 104, h - 40, 84, 26, f, ID_DSC_NO, 0);
    g_dsc = g_dischi;
    g_dsc_n = g_dischi_n;
    dsc_mostra();
    ex_set_focus(g_dsc_testo);
    ex_default_proc(f, EXM_PAINT, 0, 0);
    ex_update(f);
    while (g_dsc_fatto == 0 && ex_get_message(&m)) ex_dispatch(&m);
    ex_destroy(f);

    if (g_dsc_fatto == 1) {
        g_dischi_letti = 1;
        separatore_salva();
    } else {
        dischi_svuota();
        for (i = 0; i < prima_n; i++) if (prima[i]) dischi_aggiungi(prima[i]);
    }
    disponi(g_fin_w, g_fin_h);      /* the second line comes or goes */
    ridisegna();
fine:
    for (i = 0; i < prima_n; i++) free(prima[i]);
    free(prima);
}

static void istruzioni(void)
{
    ex_dlg_avviso("Istruzioni",
                  "A sinistra l'albero, a destra il contenuto.  Le frecce "
                  "scelgono, Tab passa da un'area all'altra, Invio o doppio "
                  "clic espande una directory o apre un file.  Il segno + "
                  "dell'albero si preme con un clic solo.  F10 apre i menu.  "
                  "LA BARRA SPAZIATRICE SEGNA la riga e scende di una: Copia "
                  "(Ctrl+C), Sposta (Ctrl+X) e Cancella (Canc) agiscono su "
                  "tutte le righe segnate, e se non ce n'e' nessuna sulla "
                  "riga dov'e' il cursore.  Vale per i file e per le cartelle "
                  "intere.  Rinomina (F2) chiede il nome nuovo della riga "
                  "dov'e' il cursore.  Con piu' di una voce la destinazione dev'essere "
                  "una directory che esiste.  Prima di sostituire e prima di "
                  "cancellare si viene avvisati, con quanti file e quanti "
                  "byte.  Cerca guarda sotto la directory corrente.  "
                  "L'elenco ha quattro colonne - nome, tipo, dimensione e "
                  "data - e la fascia di pulsanti sopra le ordina: un clic "
                  "sceglie la colonna, un secondo clic sulla stessa rovescia "
                  "il verso, e la freccia nell'etichetta dice qual e'.  Le "
                  "cartelle restano in cima qualunque colonna si scelga, "
                  "tranne quando si ordina per Tipo.  La data e' quella di "
                  "MODIFICA: quella di creazione i filesystem non la tengono.  "
                  "Opzioni > Dettagli, Icone grandi, Icone piccole cambiano la "
                  "vista per tutte le cartelle, e il file manager la ricorda.  "
                  "Fra le icone le frecce si muovono nella griglia e il "
                  "rettangolo parte dallo spazio fra un'icona e l'altra.  Le "
                  "icone dei tipi si scelgono in Impostazioni > Applicazioni, "
                  "Nuovo tipo.  Opzioni > Spazio dei dischi sceglie le "
                  "cartelle (per esempio / e /cdrom) di cui la barra in "
                  "basso dice lo spazio libero e quello totale; una cartella "
                  "che non e' un punto di montaggio dice anche su quale disco "
                  "sta, cosi' /cdrom senza CD non passa per il CD.");
}

static void informazioni(void)
{
    char t[640];

    exinfo_testo(t, sizeof(t), "File manager", VERSIONE_APP,
                 "Il file manager di EX-OS, sul toolkit ExWin.  L'albero non "
                 "e' un controllo nuovo: e' una lista con dentro "
                 "l'indentazione, e i nodi stanno in un vettore nell'ordine "
                 "in cui si vedono.  E l'intestazione delle colonne non e' un "
                 "controllo nuovo: sono quattro pulsanti allineati alle "
                 "colonne della riga, che escono dalle stesse costanti.");
    ex_dlg_avviso("Informazioni su", t);
}

/* =============================================================================
 * La procedura
 * ============================================================================= */
/* =============================================================================
 * IL TASTO DESTRO, GLI APPUNTI E IL TRASCINARE (29 settembre 2026: @FM-MENU,
 * @FM-TRASCINA, chiesti)
 *
 * ! GLI APPUNTI DEI FILE SONO DEL FILE MANAGER, non del sistema: gli appunti
 * del sistema portano solo testo. «Copia» e «Taglia» ricordano i percorsi,
 * «Incolla» li copia (o li sposta) nella cartella mostrata, con fai_uno —
 * la stessa strada di Copia e Sposta, e quindi con i suoi controlli (dentro
 * se stesso, originale tolto solo a copia finita).
 * ============================================================================= */
/* As many paths as were chosen (0.014; they were 64, and the 65th was left
 * out of Copy without a word). */
static char          (*g_app)[PERC_MAX] = 0;
static unsigned char  *g_app_dir = 0;
static int             g_app_n = 0, g_app_taglia = 0, g_app_posti = 0;

static void appunti_prendi(int taglia)
{
    unsigned int i;

    set_costruisci();
    g_app_n = 0;
    if ((int)g_set_n > g_app_posti) {
        char         (*a)[PERC_MAX] = (char (*)[PERC_MAX])realloc(g_app, (size_t)g_set_n * PERC_MAX);
        unsigned char *d;

        if (a) g_app = a;
        d = (unsigned char *)realloc(g_app_dir, g_set_n);
        if (d) g_app_dir = d;
        if (!a || !d) { strcpy(g_avviso, "memoria finita: niente negli appunti"); return; }
        g_app_posti = (int)g_set_n;
    }
    for (i = 0; i < g_set_n; i++) {
        voce_percorso(g_set[i], g_app[g_app_n], PERC_MAX);
        g_app_dir[g_app_n] = g_dir_flag[g_set[i]];
        g_app_n++;
    }
    g_app_taglia = taglia;
    sprintf(g_avviso, "%d voci %s: Incolla le mette nella cartella che mostri",
            g_app_n, taglia ? "da spostare" : "da copiare");
}

static void appunti_incolla(void)
{
    char        d[PERC_MAX];
    struct stat st;
    unsigned int nfile = 0;
    int         i, esistono = 0, fatte = 0, falliti = 0;

    if (g_app_n == 0) { strcpy(g_avviso, "gli appunti sono vuoti: prima Copia o Taglia"); return; }
    for (i = 0; i < g_app_n; i++) {
        unisci(d, sizeof(d), g_dir, base(g_app[i]));
        if (stat(d, &st) == 0) esistono++;
    }
    if (esistono > 0) {
        char t[200];
        sprintf(t, "Qui %d voci esistono gia'.  Le sostituisco?", esistono);
        if (!ex_dlg_conferma("Esiste gia'", t, "Sostituisci", "Annulla")) {
            strcpy(g_avviso, "annullato: non ho toccato niente");
            return;
        }
    }
    for (i = 0; i < g_app_n; i++) {
        unisci(d, sizeof(d), g_dir, base(g_app[i]));
        if (fai_uno(g_app[i], g_app_dir[i], d, g_app_taglia, &nfile) == 1) fatte++;
        else falliti++;
    }
    sprintf(g_avviso, "%s %d voci in %s%s", g_app_taglia ? "spostate" : "copiate",
            fatte, g_dir, falliti ? " (alcune non riuscite)" : "");
    if (g_app_taglia && falliti == 0) g_app_n = 0;   /* spostate: non ci sono piu' */
    leggi(g_dir);
}

static void comando_nuovo_file(void)
{
    static char nome[DIRENT_NAME_MAX] = "";
    char perc[PERC_MAX], dom[PERC_MAX + 48];
    int  fd;

    snprintf(dom, sizeof(dom), "Il nome del file nuovo in %s:", g_dir);
    if (!ex_dlg_chiedi("Nuovo file", dom, "Crea", nome, sizeof(nome)) || !nome[0]) {
        strcpy(g_avviso, "annullato");
        return;
    }
    unisci(perc, sizeof(perc), g_dir, nome);
    /* ! UN FILE CHE C'E' GIA' NON SI TOCCA: la libc non ha O_EXCL, quindi si
     * guarda prima, e si apre senza O_TRUNC — anche nel caso peggiore un file
     * esistente non si svuota. */
    {
        struct stat st;
        if (stat(perc, &st) == 0) { sprintf(g_avviso, "%s esiste gia'", perc); return; }
    }
    fd = open(perc, O_WRONLY | O_CREAT, 0644);
    if (fd < 0) { sprintf(g_avviso, "non riesco a creare %s: %s", perc, strerror(errno)); return; }
    close(fd);
    sprintf(g_avviso, "creato %s", perc);
    leggi(g_dir);
}

/* =============================================================================
 * A SHELL IN THE FOLDER SHOWN (0.017; the user, 26/11/2026: "eseguire una
 * shell nella directory in focus", from the right button and from File)
 *
 * The terminal (/exwin/bin/term, its shell /bin/sh) inherits the folder of
 * whoever starts it: the file manager goes there for the instant of the
 * spawn and comes back, so its own folder does not drift.
 * ============================================================================= */
static void comando_shell(void)
{
    static const char *const dove[2] = { "/exwin/bin/term", "/cdrom/exwin/bin/term" };
    char  prima[PERC_MAX];
    char *av[2];
    int   i, pid = -1;

    if (!getcwd(prima, sizeof(prima))) strcpy(prima, "/");
    if (chdir(g_dir) != 0) {
        snprintf(g_avviso, sizeof(g_avviso), "non entro in %s: %s", g_dir, strerror(errno));
        return;
    }
    for (i = 0; i < 2 && pid < 0; i++) {
        if (access(dove[i], F_OK) != 0) continue;
        av[0] = (char *)dove[i];
        av[1] = 0;
        pid = ex_spawn_program(av[0], av, "Terminale");
    }
    if (chdir(prima) != 0) { /* the next spawn chdirs again anyway */ }
    if (pid < 0) strcpy(g_avviso, "non trovo /exwin/bin/term");
    else         snprintf(g_avviso, sizeof(g_avviso), "una shell in %s", g_dir);
}

/* =============================================================================
 * RUN A FILE (0.018, voce 146; the user: "esegui in shell e esegui cosi che
 * se si tratta di script .sh o un file eseguibile programma posso aprirli
 * direttamente dal file manager")
 *
 * A file can be run when it has an x bit, ends in .sh, or is an ELF. An ELF
 * starts by itself, anything else goes to /bin/sh. Both start in the file's
 * own folder, as comando_shell does with the folder shown.
 *   "Esegui"              the program alone: a window program opens its
 *                         windows, a text one runs unseen
 *   "Esegui nella shell"  a Terminale that runs it and stays open with a
 *                         shell, to read what it wrote (term with arguments,
 *                         ex_terminal_create of exwin.so 0.037)
 * ============================================================================= */
static int file_elf(const char *perc)
{
    unsigned char m[4];
    int fd = open(perc, O_RDONLY), n;

    if (fd < 0) return 0;
    n = (int)read(fd, m, 4);
    close(fd);
    return n == 4 && m[0] == 0x7f && m[1] == 'E' && m[2] == 'L' && m[3] == 'F';
}

static int file_eseguibile(const char *perc)
{
    struct stat st;
    size_t      l = strlen(perc);

    if (stat(perc, &st) != 0 || S_ISDIR(st.st_mode)) return 0;
    if (st.st_mode & 0111) return 1;
    if (l > 3 && strcmp(perc + l - 3, ".sh") == 0) return 1;
    return file_elf(perc);
}

static void comando_esegui(int in_shell)
{
    static const char *const dove[2] = { "/exwin/bin/term", "/cdrom/exwin/bin/term" };
    char  perc[PERC_MAX], cartella[PERC_MAX], prima[PERC_MAX], riga[PERC_MAX + 64];
    char *av[6];
    char *barra;
    int   elf, i, pid = -1;
    unsigned int s = ex_list_get_selected(g_elenco);

    if (!voce_percorso(s, perc, sizeof(perc)) || g_dir_flag[s]) return;
    if (!file_eseguibile(perc)) {
        snprintf(g_avviso, sizeof(g_avviso), "%s non si puo' eseguire", perc);
        return;
    }
    elf = file_elf(perc);
    /* the folder of the file: g_dir, or the path's own for a search result */
    strcpy(cartella, perc);
    barra = strrchr(cartella, '/');
    if (barra == cartella) cartella[1] = '\0';
    else if (barra)        *barra = '\0';
    else                   strcpy(cartella, g_dir);

    if (in_shell && strchr(perc, '\'')) {
        /* the sh line quotes the path with ' and sh has no escape inside it */
        snprintf(g_avviso, sizeof(g_avviso), "il nome contiene un apice: usa Esegui");
        return;
    }
    if (!getcwd(prima, sizeof(prima))) strcpy(prima, "/");
    if (chdir(cartella) != 0) {
        snprintf(g_avviso, sizeof(g_avviso), "non entro in %s: %s", cartella, strerror(errno));
        return;
    }
    if (!in_shell) {
        if (elf) { av[0] = perc; av[1] = 0; }
        else     { av[0] = (char *)"/bin/sh"; av[1] = perc; av[2] = 0; }
        pid = ex_spawn_program(av[0], av, base(perc));
    } else {
        /* the program, a line with how it ended, then an interactive shell
         * in the same window: exec sh keeps the Terminale open */
        snprintf(riga, sizeof(riga), "%s'%s'; echo; echo \"-- fine, codice $? --\"; exec sh",
                 elf ? "" : "/bin/sh ", perc);
        for (i = 0; i < 2 && pid < 0; i++) {
            if (access(dove[i], F_OK) != 0) continue;
            av[0] = (char *)dove[i];
            av[1] = (char *)"/bin/sh";
            av[2] = (char *)"-c";
            av[3] = riga;
            av[4] = 0;
            pid = ex_spawn_program(av[0], av, "Terminale");
        }
    }
    if (chdir(prima) != 0) { /* the next spawn chdirs again anyway */ }
    if (pid < 0) snprintf(g_avviso, sizeof(g_avviso), "non riesco ad avviare %s", perc);
    else         snprintf(g_avviso, sizeof(g_avviso), "%s %s", in_shell ? "nella shell:" : "avviato", perc);
}

/* =============================================================================
 * THE TOOL BAR (0.019, voce 128; the user: "un pannello strumenti a icone per
 * il taglia, copia, incolla, elimina, nuovo file, nuova directory, cerca dove
 * agiscono su uno o piu file e directory selezionate")
 *
 * Each button calls the command the menus and the right button already call,
 * so it works on the same rows: the marked ones, the ones chosen with the
 * mouse, or the row of the cursor. Pictures from /exwin/icon/strumenti
 * (tools/exeditor-icone.py, the same set as ExEditor's); without them a
 * letter. The name comes in a hint when the pointer rests on a button.
 * Dimmed when there is nothing to do: no rows for cut, copy, delete; nothing
 * taken for paste.
 * ============================================================================= */
#define BT_N 12
/* gruppo: 1 = a gap before it */
static const struct { unsigned int id; const char *icona, *lettera, *nome; int gruppo; } BT[BT_N] = {
    { ID_INDIETRO,   "indietro",       "<", "Indietro (Alt+Sinistra)", 0 },
    { ID_AVANTI,     "avanti",         ">", "Avanti (Alt+Destra)",     0 },
    { ID_SU,         "su",             "^", "Su",                      0 },
    { ID_BT_TAGLIA,  "taglia",         "X", "Taglia",                  1 },
    { ID_BT_COPIA,   "copia",          "C", "Copia",                   0 },
    { ID_BT_INCOLLA, "incolla",        "V", "Incolla qui",             0 },
    { ID_BT_CANC,    "cancella",       "D", "Cancella (Canc)",         1 },
    { ID_RINOMINA,   "rinomina",       "R", "Rinomina (F2)",           0 },
    { ID_BT_FILE,    "nuovo",          "F", "Nuovo file",              1 },
    { ID_BT_DIR,     "nuova_cartella", "+", "Nuova cartella",          0 },
    { ID_BT_CERCA,   "cerca",          "?", "Cerca (Ctrl+F)",          1 },
    { ID_SHELL,      "shell",          "$", "Apri una shell qui",      0 },
};
/* index of each button whose state changes */
enum { BI_INDIETRO = 0, BI_AVANTI = 1, BI_TAGLIA = 3, BI_COPIA = 4, BI_INCOLLA = 5,
       BI_CANC = 6, BI_RINOMINA = 7 };
static ExWindow g_bt[BT_N];

static void barra_crea(void)
{
    int i, x = 4;

    for (i = 0; i < BT_N; i++) {
        char   p[96];
        ExIcon ic;

        if (BT[i].gruppo) x += 8;
        snprintf(p, sizeof(p), "/exwin/icon/strumenti/%s.ico", BT[i].icona);
        ic = ex_icon_open(p);
        g_bt[i] = ex_create("button", ic ? "" : BT[i].lettera, EX_CHILD,
                            x, MENU_H + 2, 26, 22, g_f, BT[i].id, 0);
        if (ic && g_bt[i]) ex_set_icon(g_bt[i], ic, 16);
        x += 27;
    }
    ex_track_mouse_hover(g_f, 1);
}

static void barra_aggiorna(void)
{
    int righe = g_voci > 0;

    if (!g_bt[0]) return;
    ex_set_enabled(g_bt[BI_INDIETRO], g_indietro.n > 0);
    ex_set_enabled(g_bt[BI_AVANTI],   g_avanti.n > 0);
    ex_set_enabled(g_bt[BI_TAGLIA],   righe);
    ex_set_enabled(g_bt[BI_COPIA],    righe);
    ex_set_enabled(g_bt[BI_INCOLLA],  g_app_n > 0);
    ex_set_enabled(g_bt[BI_CANC],     righe);
    ex_set_enabled(g_bt[BI_RINOMINA], righe);
}

/* the hint of the button the pointer rests on; 1 if it was one of ours */
static int barra_suggerisci(unsigned int id)
{
    int i;

    for (i = 0; i < BT_N; i++)
        if (BT[i].id == id) { ex_show_popup_pointer(BT[i].nome, 0, 0, 0); return 1; }
    return 0;
}

/* Indietro / Avanti: one list gives, the other takes where we are */
static void storia_salta(Storia *da, Storia *a)
{
    char *p;

    if (!da->n) return;
    p = da->v[--da->n];
    storia_metti(a, g_dir);
    g_storia_salto = 1;
    vai(p);
    g_storia_salto = 0;
    {
        int nodo = albero_apri_fino_a(p);

        if (nodo >= 0) ex_list_select(g_albero, (unsigned int)nodo);
    }
    free(p);
}

static int barra_comando(unsigned int id)
{
    g_avviso[0] = '\0';
    switch (id) {
    case ID_BT_TAGLIA:  appunti_prendi(1);     break;
    case ID_BT_COPIA:   appunti_prendi(0);     break;
    case ID_BT_INCOLLA: appunti_incolla();     break;
    case ID_BT_CANC:    comando_cancella();    break;
    case ID_BT_FILE:    comando_nuovo_file();  break;
    case ID_BT_DIR:     comando_nuova_dir();   break;
    case ID_BT_CERCA:   comando_cerca();       break;
    case ID_INDIETRO:   storia_salta(&g_indietro, &g_avanti); break;
    case ID_AVANTI:     storia_salta(&g_avanti, &g_indietro); break;
    default: return 0;
    }
    ex_clear_focus(g_f);        /* the keys go back to the lists */
    ex_set_focus(g_elenco);
    return 1;
}

static void menu_destro(ExWindow c, int x, int y)
{
    static const char *const V[] = {
        "Apri", "-", "Nuova cartella", "Nuovo file", "-",
        "Rinomina", "Copia", "Taglia", "Incolla", "-", "Cancella",
        "-", "Apri una shell qui"
    };
    static const char *const VA[] = { "Nuova cartella", "Nuovo file", "Incolla",
                                      "-", "Apri una shell qui" };
    int k;

    /* nell'albero: si va nella cartella cliccata, e li' si crea o si incolla */
    if (c == g_albero) {
        scegli_albero(0, -1);
        k = ex_popup_menu(g_f, x, y, VA, 5);
        if (k == 0) comando_nuova_dir();
        else if (k == 1) comando_nuovo_file();
        else if (k == 2) appunti_incolla();
        else if (k == 4) comando_shell();
        return;
    }
    /* on a file that can be run, Esegui and Esegui nella shell after Apri */
    {
        static const char *const VE[] = {
            "Apri", "Esegui", "Esegui nella shell", "-", "Nuova cartella", "Nuovo file", "-",
            "Rinomina", "Copia", "Taglia", "Incolla", "-", "Cancella",
            "-", "Apri una shell qui"
        };
        char         perc[PERC_MAX];
        unsigned int s = ex_list_get_selected(g_elenco);

        if (voce_percorso(s, perc, sizeof(perc)) && !g_dir_flag[s] && file_eseguibile(perc)) {
            k = ex_popup_menu(g_f, x, y, VE, 15);
            if (k == 1 || k == 2) { comando_esegui(k == 2); return; }
            if (k > 2) k -= 2;      /* the same items as V from here */
        } else {
            k = ex_popup_menu(g_f, x, y, V, 13);
        }
    }
    switch (k) {
    case 0:  scegli_elenco(1); break;
    case 2:  comando_nuova_dir(); break;
    case 3:  comando_nuovo_file(); break;
    case 5:  comando_rinomina(); break;
    case 6:  appunti_prendi(0); break;
    case 7:  appunti_prendi(1); break;
    case 8:  appunti_incolla(); break;
    case 10: comando_cancella(); break;
    case 12: comando_shell(); break;
    default: break;
    }
}

/* Delle righe dell'elenco lasciate su una cartella dell'albero: si chiede
 * se copiarle o spostarle, e poi si fa con comando_copia verso quella
 * cartella (senza il dialogo della destinazione). */
static void lasciato(unsigned int da, unsigned int a, int y)
{
    static const char *const R[] = { "Copia", "Sposta", "Annulla" };
    char dest[PERC_MAX], t[PERC_MAX + 80];
    int  riga, k;
    unsigned int i;

    if (da != ID_ELENCO || a != ID_ALBERO) return;
    riga = ex_list_row_at(g_albero, y);
    if (riga < 0 || (unsigned int)riga >= g_nodi) return;
    percorso_nodo(riga, dest, sizeof(dest));
    /* Dropped back on the folder it came from: nothing to ask. */
    if (strcmp(dest, g_dir) == 0) { strcpy(g_avviso, "sono gia' qui"); return; }
    set_costruisci();
    if (g_set_n == 0) return;

    /* ! A FOLDER NEVER GOES INSIDE ITSELF: copied, it would copy its own copy
     * until PROFONDITA; moved, rename() would hang it under itself, out of
     * reach of any path. */
    for (i = 0; i < g_set_n; i++) {
        char v[PERC_MAX];
        size_t l;

        if (!voce_percorso(g_set[i], v, sizeof(v))) continue;
        l = strlen(v);
        if (strncmp(dest, v, l) == 0 && (dest[l] == '\0' || dest[l] == '/')) {
            sprintf(g_avviso, "%s non puo' andare dentro se stessa", base(v));
            return;
        }
    }
    if (g_set_n == 1 && voce_percorso(g_set[0], t, sizeof(t))) {
        char n1[DIRENT_NAME_MAX];
        strncpy(n1, base(t), sizeof(n1) - 1);
        n1[sizeof(n1) - 1] = '\0';
        snprintf(t, sizeof(t), "Copiare o spostare %s in %s?", n1, dest);
    } else
        snprintf(t, sizeof(t), "Copiare o spostare %u voci in %s?", g_set_n, dest);
    k = ex_dlg_scegli("Trascina", t, R, 3);
    if (k != 0 && k != 1) { strcpy(g_avviso, "annullato: non ho toccato niente"); return; }
    g_dest_fissa = dest;
    comando_copia(k == 1);
    g_dest_fissa = 0;
}

static long proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    switch (msg) {
    case EXM_COMMAND:
        g_avviso[0] = '\0';

        /* ! DALLE LISTE ARRIVA ANCHE COME, non solo COSA: lp dice se si e'
         * chiesto di APRIRE — Invio o doppio clic — e in quale COLONNA della
         * riga e' caduto il clic. Senza il primo, un clic per guardare e un
         * Invio per entrare sarebbero indistinguibili, e l'albero si aprirebbe
         * sotto le dita di chi voleva solo dare un'occhiata; senza la seconda,
         * il «+» dell'albero resterebbe un disegno da guardare. */
        if (wp == ID_ALBERO) { scegli_albero(EX_IS_OPEN(lp), EX_COLUMN(lp)); break; }
        if (wp == ID_ELENCO) { scegli_elenco(EX_IS_OPEN(lp)); break; }

        if (wp == ID_APRI)     { scegli_elenco(1); break; }
        if (wp == ID_AGGIORNA) { leggi(g_dir);     break; }
        if (wp == ID_SHELL)    { comando_shell(); stato_aggiorna(); break; }
        if (wp == ID_ESCI)     { ex_quit(0); return 0; }
        if (wp == ID_SU) {
            char su[PERC_MAX];
            int i = (int)strlen(g_dir);

            strncpy(su, g_dir, PERC_MAX - 1);
            su[PERC_MAX - 1] = '\0';
            while (i > 1 && su[i - 1] != '/') i--;
            if (i > 1) i--;
            if (i == 0) i = 1;
            su[i] = '\0';
            vai(su);
            {
                int nodo = albero_apri_fino_a(su);
                if (nodo >= 0) ex_list_select(g_albero, (unsigned int)nodo);
            }
            break;
        }

        if (wp == ID_COPIA)    { comando_copia(0);    break; }
        if (wp == ID_SPOSTA)   { comando_copia(1);    break; }
        if (wp == ID_CANCELLA) { comando_cancella();  break; }
        if (wp == ID_CERCA)    { comando_cerca();     break; }

        if (wp == ID_SEGNA)        { segna_toggle();  break; }
        if (wp == ID_SEGNA_TUTTI)  { segna_tutti(1);  break; }
        if (wp == ID_SEGNA_NIENTE) { segna_tutti(0);  break; }
        if (wp == ID_NUOVA_DIR)    { comando_nuova_dir(); break; }
        if (wp == ID_RINOMINA)     { comando_rinomina();  break; }

        if (wp == ID_ORD_NOME) { ordina_per(ORD_NOME); break; }
        if (wp == ID_ORD_TIPO) { ordina_per(ORD_TIPO); break; }
        if (wp == ID_ORD_DIM)  { ordina_per(ORD_DIM);  break; }
        if (wp == ID_ORD_DATA) { ordina_per(ORD_DATA); break; }

        if (barra_comando(wp))   { stato_aggiorna(); break; }   /* 0.019 */
        if (wp == ID_ISTRUZIONI) { istruzioni();   break; }
        if (wp == ID_VISUALIZZA) { visualizzazione(); break; }
        if (wp == ID_DISCHI)     { spazio_dischi();   break; }
        if (wp == ID_VISTA_RIGHE || wp == ID_VISTA_GRANDI || wp == ID_VISTA_PICCOLE) {
            vista_cambia(wp == ID_VISTA_GRANDI ? 48 : wp == ID_VISTA_PICCOLE ? 16 : 0);
            break;
        }
        if (wp == ID_INFO)       { informazioni(); break; }
        return 0;

    case EXM_KEY:
        /* ! Tab PASSA DA UN'AREA ALL'ALTRA, e lo fa gia' il toolkit: qui non
         * c'e' niente da scrivere. Resta questo ramo perche' le scorciatoie
         * dei comandi sono dell'applicazione — un menu non cattura i tasti. */
        if (wp & KBD_MOD_CTRL) {
            unsigned int c = wp & KBD_KEY_MASK;

            if (c == 'c' || c == 'C') { comando_copia(0); break; }
            if (c == 'x' || c == 'X') { comando_copia(1); break; }
            if (c == 'f' || c == 'F') { comando_cerca();  break; }
            if (c == 'q' || c == 'Q') { ex_quit(0); return 0; }
        }
        /* (0.019) Alt+Sinistra / Alt+Destra: Indietro / Avanti, as a browser */
        if ((wp & KBD_MOD_ALT) && (wp & KBD_KEY_MASK) == KBD_K_LEFT) {
            barra_comando(ID_INDIETRO); stato_aggiorna(); break;
        }
        if ((wp & KBD_MOD_ALT) && (wp & KBD_KEY_MASK) == KBD_K_RIGHT) {
            barra_comando(ID_AVANTI); stato_aggiorna(); break;
        }

        /* ! LA BARRA E IL TASTO CANC VALGONO SOLO SE IL FUOCO E' SULL'ELENCO.
         * Nell'albero non c'e' niente da segnare e non c'e' niente da
         * cancellare: rubare li' due tasti vorrebbe dire che la barra, che in
         * una lista scorre, smette di farlo in meta' finestra e nessuno sa
         * perche'. */
        if (ex_get_focus(g_f) == g_elenco) {
            unsigned int c = wp & KBD_KEY_MASK;

            if (c == ' ')       { segna_toggle();    break; }
            if (c == KBD_K_DEL) { comando_cancella(); break; }
            if (c == KBD_K_F(2)) { comando_rinomina(); break; }
        }
        return ex_default_proc(f, msg, wp, lp);

    /* (0.019, D12) rows dragged and resting a second on a closed folder of
     * the tree: it opens, as in Windows, so a deep folder is reached without
     * letting go */
    case EXM_DROP_HOVER:
        if (wp == ID_ALBERO && lp >= 0 && (unsigned int)lp < g_nodi && !g_nodo[lp].aperto) {
            albero_espandi((int)lp);
            albero_mostra();
            return 0;
        }
        return EX_NO_REDRAW;

    /* (0.019) the tool bar's hints; the pointer passing is not a redraw */
    case EXM_MOUSE_OVER:
        /* ! the hint shows at the redraw after the handler: 0, not
         * EX_NO_REDRAW, when one was set (as exide's _MouseOver) */
        return barra_suggerisci(wp) ? 0 : EX_NO_REDRAW;
    case EXM_MOUSE_ENTER:
    case EXM_MOUSE_LEAVE:
        return EX_NO_REDRAW;

    case EXM_RIGHT_CLICK:
        g_avviso[0] = '\0';
        menu_destro((ExWindow)wp, EX_X(lp), EX_Y(lp));
        break;

    case EXM_DROP:
        g_avviso[0] = '\0';
        lasciato(EX_FROM(wp), EX_TO(wp), EX_Y(lp));
        break;

    case EXM_SIZE:
        disponi(EX_X(lp), EX_Y(lp));
        break;

    /* (0.020, voce 156) a CD put in or taken out, another program writing */
    case EXM_TIMER:
        dischi_guarda();
        return EX_NO_REDRAW;

    /* ! IL SEPARATORE: la fessura fra le due liste e' della finestra, non di
     * un controllo, quindi il bottone premuto li' arriva qui. Finche' resta
     * giu' i movimenti arrivano a chi l'ha ricevuto (vedi EXM_MOUSE_MOVE in
     * exwin.h): si sposta mentre si trascina e si salva al rilascio. */
    case EXM_MOUSE_DOWN:
        if (EX_X(lp) >= 4 + ALBERO_W - 1 && EX_X(lp) <= 4 + ALBERO_W + SEPARA_W &&
            EX_Y(lp) >= CIMA + INTEST_H) {
            g_separa = 1;
            return 0;
        }
        return ex_default_proc(f, msg, wp, lp);

    case EXM_MOUSE_MOVE:
        if (!g_separa) return ex_default_proc(f, msg, wp, lp);
        separatore_metti(EX_X(lp));
        break;

    case EXM_MOUSE_UP:
        if (!g_separa) return ex_default_proc(f, msg, wp, lp);
        g_separa = 0;
        separatore_metti(EX_X(lp));
        separatore_salva();
        break;

    case EXM_CLOSE:
        ex_quit(0);
        return 0;

    default:
        return ex_default_proc(f, msg, wp, lp);
    }

    ridisegna();
    return 0;
}

int main(int argc, char **argv)
{
    ExMsg m;

    if (argc >= 2) {
        strncpy(g_dir, argv[1], PERC_MAX - 1);
        g_dir[PERC_MAX - 1] = '\0';
    } else {
        /* (0.017) with no folder asked, the user's profile: pinco sees
         * /home/pinco, not / (the user, 26/11/2026) */
        const char *casa = getenv("HOME");

        if (!casa || !casa[0] || strcmp(casa, "/") == 0) casa = "/root";
        strncpy(g_dir, casa, PERC_MAX - 1);
        g_dir[PERC_MAX - 1] = '\0';
    }

    separatore_leggi();
    if (!g_dischi_letti) dischi_aggiungi("/");   /* (0.020) the root by default */

    g_f = ex_create("window", "File manager",
                  EX_CAPTION | EX_BORDER | EX_CLOSEBOX | EX_RESIZABLE,
                  EX_AUTO, EX_AUTO, FIN_W, FIN_H, 0, 0, proc);
    if (!g_f) {
        printf("filemgr: il server a finestre non risponde.\n");
        printf("         Avvialo con:  exwin\n");
        return 1;
    }

    g_menu = ex_menu_bar(g_f);
    ex_menu_add_item(g_menu, "File", "Apri\tInvio",   ID_APRI);
    ex_menu_add_item(g_menu, "File", "Su",            ID_SU);
    ex_menu_add_item(g_menu, "File", "Aggiorna",      ID_AGGIORNA);
    ex_menu_add_item(g_menu, "File", "Apri una shell qui", ID_SHELL);
    ex_menu_add_item(g_menu, "File", "-",             0);
    ex_menu_add_item(g_menu, "File", "Esci\tCtrl+Q",  ID_ESCI);

    ex_menu_add_item(g_menu, "Comandi", "Nuova directory",  ID_NUOVA_DIR);
    ex_menu_add_item(g_menu, "Comandi", "-",                0);
    ex_menu_add_item(g_menu, "Comandi", "Copia\tCtrl+C",    ID_COPIA);
    ex_menu_add_item(g_menu, "Comandi", "Sposta\tCtrl+X",   ID_SPOSTA);
    ex_menu_add_item(g_menu, "Comandi", "Cancella\tCanc",   ID_CANCELLA);
    ex_menu_add_item(g_menu, "Comandi", "Rinomina\tF2",     ID_RINOMINA);
    ex_menu_add_item(g_menu, "Comandi", "-",                0);
    ex_menu_add_item(g_menu, "Comandi", "Segna\tSpazio",    ID_SEGNA);
    ex_menu_add_item(g_menu, "Comandi", "Segna tutto",      ID_SEGNA_TUTTI);
    ex_menu_add_item(g_menu, "Comandi", "Nessun segno",     ID_SEGNA_NIENTE);
    ex_menu_add_item(g_menu, "Comandi", "-",                0);
    ex_menu_add_item(g_menu, "Comandi", "Cerca\tCtrl+F",    ID_CERCA);

    ex_menu_add_item(g_menu, "Opzioni", "Dettagli",       ID_VISTA_RIGHE);
    ex_menu_add_item(g_menu, "Opzioni", "Icone grandi",   ID_VISTA_GRANDI);
    ex_menu_add_item(g_menu, "Opzioni", "Icone piccole",  ID_VISTA_PICCOLE);
    ex_menu_add_item(g_menu, "Opzioni", "-",              0);
    ex_menu_add_item(g_menu, "Opzioni", "Visualizzazione...", ID_VISUALIZZA);
    ex_menu_add_item(g_menu, "Opzioni", "Spazio dei dischi...", ID_DISCHI);

    ex_menu_add_item(g_menu, "Info", "Istruzioni",      ID_ISTRUZIONI);
    ex_menu_add_item(g_menu, "Info", "Informazioni su", ID_INFO);
    barra_crea();

    {
        /* ! LE COORDINATE DEI PULSANTI ESCONO DALLE STESSE COSTANTI DELLA
         * RIGA. C_NOME_X e compagni sono in caratteri; la lista disegna a
         * passo di 8 pixel e lascia 4 pixel di margine a sinistra. Moltiplicare
         * qui e' l'unico modo perche' l'intestazione indichi davvero la colonna
         * che nomina: due serie di numeri si scollano alla prima modifica. */
        const int y = INT_Y;

        g_et_cartelle = ex_create("label", "Cartelle", EX_CHILD,
                8, y + 2, ALBERO_W - 8, 14, g_f, 0, 0);

        g_int_nome = ex_create("button", "Nome", EX_CHILD,
                             INT_X(C_NOME_X), y,
                             INT_W(C_NOME_X, C_TIPO_X), INTEST_H,
                             g_f, ID_ORD_NOME, 0);
        g_int_tipo = ex_create("button", "Tipo", EX_CHILD,
                             INT_X(C_TIPO_X), y,
                             INT_W(C_TIPO_X, C_DIM_X), INTEST_H,
                             g_f, ID_ORD_TIPO, 0);
        g_int_dim  = ex_create("button", "Dimensione", EX_CHILD,
                             INT_X(C_DIM_X), y,
                             INT_W(C_DIM_X, C_DATA_X), INTEST_H,
                             g_f, ID_ORD_DIM, 0);
        /* ! DATA E ORA SONO DUE COLONNE E UN PULSANTE SOLO: sono lo stesso
         * numero scritto in due pezzi, e chi ordina «per ora» senza la data
         * mescolerebbe due giorni diversi. */
        g_int_data = ex_create("button", "Data", EX_CHILD,
                             INT_X(C_DATA_X), y,
                             INT_W(C_DATA_X, RIGA_CAR), INTEST_H,
                             g_f, ID_ORD_DATA, 0);
    }

    g_albero = ex_create("list", "", EX_CHILD,
                       4, CIMA + 4 + INTEST_H, ALBERO_W,
                       FIN_H - CIMA - 4 - INTEST_H - BASSO,
                       g_f, ID_ALBERO, 0);
    g_elenco = ex_create("list", "", EX_CHILD,
                       ALBERO_W + 10, CIMA + 4 + INTEST_H, ELENCO_W,
                       FIN_H - CIMA - 4 - INTEST_H - BASSO,
                       g_f, ID_ELENCO, 0);
    ex_list_set_multiselect(g_elenco, 1);   /* Ctrl+clic e Shift+clic (@LISTA-MULTI) */
    /* (0.019, voce 129; the user: "basta che ci sia uno spazio vuoto dove il
     * mouse puo iniziare oppure dalla dimensione o data") the rubber band from
     * the empty space and from Tipo on; the name drags the rows */
    ex_list_set_rubber_column(g_elenco, C_TIPO_X);
    /* (0.019, voce 127) rows dragged onto the tree light the folder under the
     * pointer, so it is clear where they will go */
    ex_list_set_drop_target(g_albero, 1);
    ex_list_set_view(g_elenco, g_vista);    /* (0.019, voce 145) the one saved */
    if (!g_albero || !g_elenco) {
        printf("filemgr: non riesco a creare le due aree\n");
        return 1;
    }
    intestazione_aggiorna();

    g_stato = ex_create("label", "", EX_CHILD,
                      6, FIN_H - 22, FIN_W - 12, 16, g_f, 0, 0);
    /* (0.020) the disks' line, created last: ex_redraw draws it alone */
    g_dischi_et = ex_create("label", "", EX_CHILD | EX_NOWRAP,
                            6, FIN_H - 22, FIN_W - 12, 16, g_f, 0, 0);
    /* Una larghezza salvata diversa da quella di nascita: si rimette tutto
     * al suo posto prima che la finestra si veda. (0.020: and the second
     * line of the disks, so always) */
    if (g_albero && g_elenco) disponi(FIN_W, FIN_H);

    /* La radice: il nodo senza nome, da cui discende ogni percorso. */
    memset(&g_nodo[0], 0, sizeof(Nodo));
    g_nodi = 1;
    albero_espandi(0);

    {
        int nodo = albero_apri_fino_a(g_dir);

        albero_mostra();
        if (nodo >= 0) ex_list_select(g_albero, (unsigned int)nodo);
    }

    leggi(g_dir);

    /* ! IL FUOCO ALL'ALBERO, ESPLICITAMENTE. Senza andrebbe al primo controllo
     * creato che lo accetta — che e' comunque l'albero, ma per caso: il giorno
     * che si aggiunge un pulsante prima, le frecce smetterebbero di muovere
     * qualcosa senza che nessuno abbia toccato l'albero. */
    ex_set_focus(g_albero);

    ridisegna();
    ex_set_timer(g_f, DISCHI_MS);   /* (0.020, voce 156) */
    printf("filemgr: %s, %u voci\n", g_dir, g_voci);

    while (ex_get_message(&m)) ex_dispatch(&m);
    return 0;
}

/* =============================================================================
 * QUELLO CHE MANCA, DICHIARATO
 *
 * ! NIENTE RINOMINA. Spostare dentro la stessa directory con un altro nome
 * e' gia' una rinomina — fai_uno() prova rename() per primo proprio per
 * questo — ma passa da un dialogo di salvataggio, che per cambiare due
 * lettere a un nome e' la strada lunga. Una voce «Rinomina» che chieda il
 * solo nome e' mezz'ora di lavoro, ed e' l'unica delle quattro che manca.
 *
 * ! NON SI TORNA INDIETRO DA UNA CANCELLAZIONE. Non c'e' cestino, e la difesa
 * e' tutta nella domanda che si fa prima: percio' la domanda dice quanti file
 * e quanti byte, e non «sei sicuro?».
 *
 * ! NON SI VEDE A CHE PUNTO E'. Copiando, spostando o cancellando una
 * directory grossa la finestra resta ferma finche' non ha finito: il ciclo dei
 * messaggi e' fermo dentro la ricorsione. Per farlo si dovrebbe lavorare un
 * pezzo per giro del ciclo, e allora servirebbe uno stato del lavoro in corso
 * — cioe' l'unica parte di questo compito che e' davvero un lavoro grosso.
 *
 * ! E IL CONTO DAVANTI ALLA DOMANDA SI FERMA A PROFONDITA' LIVELLI, come la
 * cancellazione: sotto, il numero e' per difetto. Un conto per difetto davanti
 * a una domanda e' meno grave di uno stack finito in mezzo a un lavoro.
 *
 * ! LA RICERCA SCENDE AL MASSIMO DI OTTO LIVELLI e si ferma a 512 risultati.
 * Sono due tetti dichiarati, non due limiti scoperti dopo: la funzione ricorre
 * e ogni livello si porta dietro il suo blocco di DirEntry.
 *
 * ! E L'ALBERO TIENE 128 NODI IN TUTTO, aperti insieme. Espandendo mezzo disco
 * si smette di aggiungerne: e' un vettore, non una lista, e un vettore ha una
 * fine.
 * ============================================================================= */
