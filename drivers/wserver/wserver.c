/* =============================================================================
 * drivers/wserver/wserver.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Il server a finestre — gradino 1 di DIREZIONE.md
 *
 *     /exwin/bin/wserver        compone le finestre, muove il puntatore
 *     /exwin/bin/wserver -v     dice tutto quello che fa
 *
 * ! GIRA IN RING 3, ED E' IL PUNTO. La direttiva 2 di DIREZIONE.md dice che
 * la grafica sta in spazio utente: quando questo processo muore, muore lui.
 * Kernel, scheduler, console seriale e tastiera restano vivi, e lo schermo si
 * rimette con /bin/testo — che si digita alla cieca ed e' la rete di
 * sicurezza costruita apposta prima di scrivere questo file.
 *
 * ! NON E' UN DRIVER, E DAL 19 AGOSTO 2026 NON LO SEMBRA NEMMENO PIU'. Si
 * chiamava /dev/wserver.drv per una ragione sola — mmio_map() e' riservata
 * agli eseguibili caricati da un file *.drv — e quella ragione e' caduta il 17
 * agosto, quando il framebuffer ha smesso di passare da mmio_map: adesso c'e'
 * fb_map(), che non prende argomenti, mappa SOLO il framebuffer e non chiede
 * nessun privilegio. Questo file non guida nessuna periferica e non registra
 * un servizio di driver: il nome era un lasciapassare, non una descrizione.
 *
 * ! ED E' QUEL NOME CHE TENEVA LA GRAFICA FUORI DALLA MULTIUTENZA. /dev e' di
 * root, quindi un utente normale non poteva eseguire il server — e il nome di
 * servizio PER UTENTE qui accanto in win_proto.h («root registra wserver,
 * chiunque altro <uid>:wserver») descriveva una situazione che non si poteva
 * verificare. Misurato il 19 agosto, con un utente vero:
 *
 *     uid=1000(tizio)
 *     exwin
 *     ELF: '/dev/wserver.drv' non eseguibile da questo utente (err=-13)
 *
 * ! E LA RIPARAZIONE SBAGLIATA ERA A PORTATA DI MANO: allargare i permessi di
 * quel file. Avrebbe dato a chiunque `is_driver`, cioe' ioport_bind e
 * dma_alloc — la capacita' larga al posto di quella stretta. Si e' tolto il
 * nome, non la barriera.
 *
 * -----------------------------------------------------------------------------
 * ! NON DISEGNA IL CONTENUTO DELLE FINESTRE, LO COMPONE
 *
 * Ogni finestra e' una zona di memoria condivisa che il CLIENT riempie di
 * pixel. Qui dentro si mette il bordo, la barra del titolo, si impilano nel
 * giusto ordine e si copia nel framebuffer. Le tre ragioni stanno in testa a
 * win_proto.h, e la piu' importante e' che un client che sbaglia a disegnare
 * rovina la propria finestra e non lo schermo.
 *
 * ! ED E' ANCHE PERCHE' I FORMATI DI IMMAGINE NON SONO QUI. Un
 * decodificatore JPG o PNG e' migliaia di righe che leggono dati venuti da
 * fuori: nel server sarebbe un difetto di tutte le applicazioni insieme. Sta
 * nella libreria del client, che disegna nella propria zona — e il server non
 * sa nemmeno che esistano le immagini.
 * ============================================================================= */

#include "libc.h"

/* Un bit nel tipo di ipc_send: una casella piena rende subito -EBUSY invece di
 * riprovare per dieci secondi. DUPLICATO A MANO da kernel/include/ipc.h, dove
 * sta la spiegazione intera. Un kernel piu' vecchio di questo non lo conosce:
 * il bit gli arriva dentro il tipo, e il messaggio non e' riconosciuto — per
 * questo wserver e kernel vanno aggiornati insieme. */
#ifndef IPC_SENZA_ATTESA
#define IPC_SENZA_ATTESA  0x80000000u
#endif
#include "kbd_proto.h"
#include "win_proto.h"
#include "accel_proto.h"
#include "video_proto.h"
#include "cursori/ex_cursor.h"   /* the crystal pointers (voce 139) */

/* +0.001 a ogni modifica: `wserver -version` la stampa. Vedi
 * EX_VERSIONE in libc.h. */
EX_VERSIONE("wserver", "0.036");   /* 0.036: a press in a submenu no longer closes the menu it came from (voce 190), and the held keys are nobody's while a text console is shown (voce 191); 0.035: WIN_MSG_TASTI_GIU, the keys held down to the program under the focused window (FreeBASIC's MULTIKEY in the Terminale, libexwin.so, D54); 0.034: WIN_MSG_SCHERMO_MODO 0x0 = the boot mode, for a driver that stops (voce 184 step A); 0.033: the 2D service looked for every 2 s: one started after the desktop is used, one that stops leaves the drawing to the server (voce 184 step C); 0.032: WIN_MSG_SCHERMO_MODO, the screen's mode changes while the desktop runs, the windows laid again, WIN_EV_SCHERMO to every window (voce 184); 0.031: WIN_MSG_ATTENZIONE, a window asks for attention and its taskbar entry blinks until it gets the keyboard (exirc, voce 166); WIN_MSG_MASSIMIZZA, a window that draws its own title bar maximizes and restores through the server (GTK, voce 168); 0.030: WIN_MSG_MUOVI, the server drags or resizes a window that draws its own title bar (GTK's headerbar, voce 168); a frameless window (WIN_TELAIO_NUDO) stays in the taskbar; 0.029: WIN_MSG_CHIUDI, the X button of one window or of every window of a process (Gestione risorse, voce 143 D7); 0.028: WIN_MSG_FUOCO, a window told when it gets and loses the focus (WIN_EV_FUOCO: Qt's caret); 0.027: the rectangles shown go to a card that shows only what it is told (ACC_MSG_MOSTRA, SCHERMO: vmsvga.drv, voce 155); 0.026: WIN_PUNT_NESSUNO, no pointer over a window that asks (the screensaver); 0.025: -resta, the screen stays in graphics when the server ends: the graphical login starts the next one (voce 150); 0.024: the pointer at 48 px on large screens or by choice (WIN_MSG_PUNTATORE_MISURA, voce 139 D14); 0.023: resize from the four sides and corners, a 4 px band outside the frame, the crystal arrow of that side (voce 142); */ /* 0.022: crystal pointers, the shape chosen by the window (WIN_MSG_PUNTATORE, voce 139) */

/* ! NO FIXED NUMBER OF WINDOWS (wserver 0.013, the user's rule: only the
 * configuration and the hardware set limits). Up to 0.012 there were 16
 * slots, and a toolkit like GTK opens a window for every menu, tooltip and
 * pop-up. The table starts at FINESTRE_INIZIO and doubles when it is full
 * (fin_cresci); a slot is reused, never given back. */
#define FINESTRE_INIZIO 16
#define BARRA_H         20

/* =============================================================================
 * ! IL BORDO E' DI DUE PIXEL, E OGNUNO DEI DUE HA UN MESTIERE. Fino al 18
 * agosto 2026 era uno solo, di un grigio quasi nero, e una finestra sembrava
 * un rettangolo ritagliato invece di un oggetto posato sulla scrivania.
 *
 *     il pixel di FUORI    sporge: luce sopra e a sinistra, ombra sotto e a
 *                          destra. E' il telaio che si alza dallo sfondo
 *     il pixel di DENTRO   rientra, e disegna il buco in cui sta l'area del
 *                          client: cosi' il contenuto sembra INCASSATO nel
 *                          telaio invece che appoggiato sopra
 *
 * ! LA LUCE VIENE DA SOPRA A SINISTRA, SEMPRE — la stessa convenzione del
 * toolkit (vedi EX_HIGHLIGHT in exwin.h). Se il telaio e i controlli dentro la
 * prendessero da due parti diverse, uno dei due sembrerebbe premuto.
 * ============================================================================= */
#define BORDO           2

/* =============================================================================
 * LA PRESA PER RIDIMENSIONARE — l'angolo in basso a destra
 *
 * ! LA PRESA STA DENTRO L'AREA DEL CLIENT, E SE NE PRENDE UN ANGOLO. E' la
 * cosa scomoda di questa scelta e va detta invece che nascosta: il bordo e'
 * spesso UN pixel, e un pixel non si acchiappa col mouse. Allargare il bordo
 * per farci stare una presa vorrebbe dire rifare l'aritmetica della cornice
 * dappertutto — e sottrarre comunque quello spazio al client, solo su tutti e
 * quattro i lati invece che in un angolo.
 *
 * Quindi la presa si disegna SOPRA i pixel del client, dopo averli copiati, e
 * la si prende solo alle finestre che hanno chiesto WIN_ST_RIDIM: chi non la
 * vuole non perde niente.
 *
 * ! E SI RIDIMENSIONA A RILASCIO, NON MENTRE SI TRASCINA. Ogni cambio di
 * misura e' una zona condivisa nuova da creare, riempire e consegnare al
 * client: farlo a ogni movimento del mouse vorrebbe dire decine di zone al
 * secondo e altrettanti messaggi a un client che non fa in tempo a leggerli.
 * Mentre si trascina si disegna il contorno di dove andra' a finire, che e'
 * quello che facevano tutti quando la memoria costava — e per la stessa
 * ragione, che qui vale ancora.
 * ============================================================================= */
#define PRESA           14      /* il lato del quadrato che si acchiappa */
#define MIN_W           80      /* sotto questa non e' piu' una finestra */
#define MIN_H           48
/* 0.023 (voce 142, the user's choice): an invisible band outside the frame
 * takes a resizable window by a side, as Windows 10 does - the client loses
 * nothing and no program changes. ANGOLO: how far from a corner along the
 * edge the grab is still diagonal. */
#define FASCIA          4
#define ANGOLO          14
#define MISURA_TENTATIVI 10     /* quante volte si ripete WIN_MSG_MISURATA */

/* I colori, in ARGB. Sono pochi e stanno qui: una scrivania che cambia
 * aspetto non deve voler dire cercarli sparsi nel file. */
#define C_SFONDO        0x00204060
/* ! LA BARRA ATTIVA NON E' DELLO STESSO BLU DI EX_BLUE, e dal 18 agosto 2026
 * nemmeno per un pixel. Erano identici, e la coincidenza costava due cose: una
 * riga scelta in una lista e la barra del titolo si confondevano a colpo
 * d'occhio, e — peggio — nessuno guardando una fotografia dello schermo poteva
 * dire quale blu fosse quale. Le prove che misurano le finestre contando i
 * pixel (tools/misura_finestre.py) hanno bisogno di un colore che voglia dire
 * UNA cosa sola. */
/* (wserver 0.019) the colours of the classic theme, lib/exwin/temi/
 * tema_classico.c, the one exwin.so 0.026 paints the panels with: a frame of
 * the old grey around a 0xD4D0C8 panel looked like two windows. Until the
 * engine comes in here too (debug/implementazione_TEMA001, passo 4) they are
 * copied, and the bar stays one colour: a quarter along the theme's shade
 * barra_a -> barra_b (ext_mescola(0x0A246A, 0xA6CAF0, 64)), because barra_a
 * itself is the theme's selection colour - the trap described above. */
#define C_BARRA_ATT     0x00314D8B
#define C_BARRA_INA     0x00808080
#define C_TELAIO        0x00D4D0C8  /* il grigio del telaio, come il pannello */
#define C_LUCE          0x00FFFFFF
#define C_OMBRA         0x00404040
#define C_TITOLO        0x00FFFFFF
#define C_TITOLO_INA    0x00D4D0C8
#define C_CHIUDI        0x00C04040
#define C_CLIENT        0x00D4D0C8
/* ! THE GRIP HAS A GREY NOBODY ELSE USES (0.019). It was 0x404040, and since
 * exwin.so 0.026 that is the shadow of every relief in the classic theme:
 * tools/misura_finestre.py, which finds the grip by its colour, took the
 * taskbar's buttons for it and measured windows down to the bottom of the
 * screen. To the eye 0x484848 is the same; to a test it is one thing only,
 * like C_BARRA_ATT. */
#define C_PRESA         0x00484848
#define C_CONTORNO      0x00FFFF80
#define C_RIDUCI        0x00000000  /* the bar inside the minimize button */

extern const unsigned char font8x16[256 * 16];

/* The queue of a client that does not read starts this big and doubles
 * when it is full (see metti_evento): movements and wheel steps are merged,
 * so only clicks and keys pile up, at the speed of a person. */
#define CODA_INIZIO     16

typedef struct {
    unsigned int usata;
    unsigned int id;
    unsigned int pid;
    unsigned int x, y, w, h;        /* l'area del CLIENT, senza cornice */
    unsigned int stile;
    char        *titolo;            /* malloc'd, any length: see WIN_TITOLO_LEN */
    unsigned int zona_virt;         /* i pixel del client, ARGB */
    unsigned int zona_byte;
    unsigned int giro;              /* quante volte ha cambiato zona */
    /* ! LA NOTIZIA DEL CAMBIO SI RIPETE FINCHE' NON ARRIVA, e questo e' il
     * contatore dei tentativi. Un evento perso e' un clic perso; un
     * WIN_MSG_MISURATA perso e' una finestra che disegna per sempre in una
     * zona che nessuno guarda piu' — cioe' un rettangolo congelato che
     * risponde ai tasti. Sono due cose diverse e vanno trattate diversamente. */
    unsigned int da_dire;
    /* ! MINIMIZED IS NOT DESTROYED AND NOT MOVED: the window keeps its place,
     * its size and its pixels, and only stops being composed (WIN_ST_VISIBILE
     * goes off). Restoring puts the bit back — «the size it had before»,
     * as @FIN-ICONA asks, costs nothing because nothing was lost. The flag
     * tells a minimized window from one its program created hidden. */
    unsigned int ridotta;
    unsigned int passaggio;         /* WIN_MSG_PASSAGGIO: wants movement without buttons */
    unsigned int tasti;             /* WIN_MSG_TASTI: wants presses and releases */
    unsigned int fuoco_chiesto;     /* WIN_MSG_FUOCO: wants WIN_EV_FUOCO */
    unsigned int chiusa_chiesta;    /* a pop-up already told to close */
    /* A tutto schermo (wserver 0.011): 1 = ingrandita, e dove stava e quanto
     * era grande prima, per tornarci. Vedi massimizza(). */
    unsigned int massima;
    unsigned int prima_x, prima_y, prima_w, prima_h;
    /* WIN_MSG_TELAIO (wserver 0.020): WIN_TELAIO_*, the frame bits it was
     * created with, and where and how big before full screen. sopra_da:
     * windows with a bigger id (opened after it went full screen) stay above. */
    unsigned int telaio, stile_vero;
    unsigned int pieno_x, pieno_y, pieno_w, pieno_h, sopra_da;
    /* Gli eventi che il client non ha ancora potuto ricevere (casella piena):
     * vedi metti_evento. */
    WinEvento   *coda;              /* malloc'd, kept when the slot is reused */
    unsigned int n_coda, coda_posti;
    /* A CHILD (WIN_MSG_CREA_FIGLIA, wserver 0.016): the parent's id, 0 for a
     * top-level window, and where it sits in the parent's client area. x, y
     * above stay the place on the screen, worked out from the parent by
     * segui_madri(). A child is not in g_ordine: no focus, no input, no
     * taskbar; componi_rett() draws it right after its parent. */
    unsigned int padre;
    unsigned int rx, ry;
    /* WIN_MSG_MISURATA / WIN_MSG_POSTA not delivered yet: the client's
     * mailbox was full. svuota_code() says them again (wserver 0.016) */
    unsigned char da_misurare, da_postare;
    /* WIN_MSG_PUNTATORE (wserver 0.022): the shape over the client area,
     * and WIN_MSG_PUNTATORE_ZONE: rectangles with a shape of their own */
    unsigned int puntatore;
    WinPuntZona *pzone;             /* malloc'd, freed with the window */
    unsigned int pzone_n;
    /* WIN_MSG_ATTENZIONE (wserver 0.031): the taskbar entry blinks until
     * the window gets the keyboard */
    unsigned int attenzione;
} Finestra;

static Finestra     *g_fin = 0;
static unsigned int *g_ordine = 0;      /* dal fondo alla cima */
static unsigned int *g_ordine_tmp = 0;  /* for in_cima(): as big as g_ordine */
static unsigned int  g_fin_posti = 0;   /* slots in g_fin, g_ordine, g_ordine_tmp */

/* ! A CHAIN OF CHILDREN HAS A BOTTOM (wserver 0.016). A child of a child is
 * allowed - VLC's video inside Qt's native widget inside Qt's window - but
 * not a chain without end to walk at every composition. */
#define FIGLIE_PROF 8
static unsigned int  g_n_figlie = 0;    /* how many child windows there are */
static unsigned int g_n_ordine = 0;
static unsigned int g_prossimo_id = 1;
static unsigned int g_verboso = 0;
static unsigned int g_cascata = 0;      /* quante finestre ha gia' posato */

/* Il nome con cui ci si registra: «wserver» per root, «<uid>:wserver» per
 * chiunque altro. Vedi win_nome_servizio() in win_proto.h. */
static char g_servizio[32];

/* Lo schermo */
static unsigned char *g_fb = 0;
/* ! g_fb IS WHERE WE DRAW, g_schermo IS THE SCREEN (29 September 2026). When
 * the shadow could be allocated g_fb points at it and every rectangle is
 * composed there first, then copied to g_schermo in one pass: see mostra().
 * Without it, g_fb == g_schermo and drawing goes straight to the screen. */
static unsigned char *g_schermo = 0;
static int            g_ombra = 0;
static unsigned int g_fb_passo = 0, g_fb_w = 0, g_fb_h = 0, g_fb_bit = 0;

/* Il puntatore */
static int g_px = 0, g_py = 0;
/* ! THE POINTER HAS SHAPES (wserver 0.022, voce 139): the user's crystal
 * set (drivers/wserver/cursori, ex_cursor_shape_t). The shape shown, since
 * when (the hourglass turns by the clock) and the frame drawn. The whole
 * screen "busy" belongs to one pid (WIN_MSG_PUNTATORE with id 0). */
static unsigned int g_punt_forma = EX_CUR_ARROW, g_punt_dal = 0, g_punt_fot = 0;
static int          g_punt_nascosto = 0;     /* WIN_PUNT_NESSUNO under it (0.026) */
static unsigned int g_occupato_pid = 0, g_occupato_forma = EX_CUR_ARROW;
static unsigned int g_bottoni = 0, g_bottoni_prec = 0;
/* I modificatori della tastiera all'ultimo stato del mouse (KBD_MOD_*): vanno
 * nel campo `tasto` degli eventi di pressione (@LISTA-MULTI). */
static unsigned int g_mouse_mod = 0;

/* Il trascinamento in corso */
static int g_trascino = -1;             /* indice, -1 = nessuno */
static int g_tr_dx = 0, g_tr_dy = 0;

/* ! `-contorno`: DRAG AN OUTLINE, AND MOVE THE WINDOW ON RELEASE — as
 * Windows does with «show window contents while dragging» turned off. While
 * the mouse moves only four one-pixel lines change; the window is composed
 * once, where it lands. It is the lightest drag there is, and the one for a
 * card with no 2D engine: an opaque drag of a large window rewrites the
 * whole window at every mouse event, whatever else is done right. */
static unsigned int g_tr_contorno = 0;
static int g_tr_x = 0, g_tr_y = 0;      /* where the outline is */

/* ! IL FUOCO SI DICHIARA QUI E SI GESTISCE PIU' SOTTO, perche' lo guarda anche
 * il compositore: e' il fuoco a decidere quale barra del titolo si disegna
 * attiva. Vedi il commento in componi(). */
static int g_fuoco = -1;        /* indice della finestra che riceve i tasti */

/* Il ridimensionamento in corso: mentre dura si disegna solo il contorno, e la
 * misura vera si da' al rilascio. Il perche' sta accanto a #define PRESA. */
static int g_ridim = -1;                /* indice, -1 = nessuno */
static unsigned int g_rw = 0, g_rh = 0; /* la misura che si sta scegliendo */
/* 0.023: the sides that move, the outline's client origin, the press point
 * (the edge follows the pointer's motion, it does not jump to it). */
#define LATO_S          1       /* left */
#define LATO_D          2       /* right */
#define LATO_A          4       /* top */
#define LATO_B          8       /* bottom */
static unsigned int g_rlati = 0;
static int g_rx = 0, g_ry = 0;
static int g_r_px = 0, g_r_py = 0;

/* =============================================================================
 * ! IL MOVIMENTO SI MANDA SOLO CON UN BOTTONE PREMUTO, E SOLO A CHI HA PRESO
 * IL BOTTONE GIU'. Sono due limiti insieme, e ognuno toglie un guaio:
 *
 *   - mandare OGNI movimento vorrebbe dire riempire la mailbox di un client
 *     fermo — e' profonda quattro messaggi — per una cosa che quasi nessuna
 *     applicazione guarda. Col bottone premuto invece qualcuno sta facendo
 *     qualcosa apposta, e il flusso finisce quando alza il dito;
 *   - mandarlo a CHI STA SOTTO IL PUNTATORE vorrebbe dire che chi trascina la
 *     selezione fuori dalla propria finestra la vede finire in un'altra. Il
 *     trascinamento appartiene a chi l'ha cominciato, dall'inizio alla fine.
 *
 * ! E IL BOTTONE SU VA ALLO STESSO, ANCHE FUORI DALLA SUA FINESTRA. Prima si
 * mandava solo se il puntatore era ancora sopra una finestra: chi premeva
 * dentro e rilasciava fuori non riceveva mai il «su», e restava a trascinare
 * per sempre una selezione che nessuno aveva chiuso.
 * ============================================================================= */
static int g_giu_su = -1;               /* chi ha ricevuto il bottone giu' */
static int g_px_prec = 0, g_py_prec = 0;

/* ! SI RICOMPONE SOLO QUANDO QUALCOSA E' CAMBIATO, e non e' un'ottimizzazione
 * prematura: e' una CORREZIONE. Ricomponendo a ogni giro, 480000 pixel per
 * fotogramma tenevano il processo occupato tanto a lungo che una richiesta di
 * un client restava in mailbox per secondi — e il client si arrendeva. Il
 * sintomo era «il server a finestre non risponde» da un'applicazione avviata
 * in sfondo, mentre la stessa in primo piano funzionava: perche' li' la shell
 * era ferma e lasciava tutta la CPU al server.
 *
 * ! ED E' IL GENERE DI DIFETTO CHE LA PROVA COMODA NON VEDE. Provando a mano,
 * in primo piano, andava. */
/* =============================================================================
 * QUANTO SCHERMO SI RIFA'
 *
 * ! IL PREDEFINITO E' «TUTTO», E VA TENUTO COSI'. Una regione sporca sbagliata
 * per difetto lascia pixel vecchi sullo schermo — un difetto che non si vede
 * dove e' stato fatto e che si manifesta come «ogni tanto resta un pezzo di
 * finestra». Ogni ragione per ricomporre che non sappia dire ESATTAMENTE cosa
 * ha cambiato dichiara tutto lo schermo, e paga quello che pagava prima.
 *
 * ! SI STRINGE UN CASO SOLO, ED E' QUELLO CHE COSTA: il movimento del
 * puntatore. Il puntatore e' otto pixel per dodici e si muove in continuazione;
 * ridipingere 800x600 per spostarlo di due pixel era il grosso del lavoro di
 * questo server. Tutto il resto — una finestra che si aggiorna, una che si
 * sposta, una che nasce — passa ancora da «tutto», e restringerlo e' un lavoro
 * a se' che va fatto un caso per volta guardando i pixel.
 *
 * ! E LE DUE POSIZIONI VANNO SPORCATE TUTT'E DUE: dove il puntatore ERA (per
 * cancellarlo) e dove E' (per disegnarlo). Sporcare solo la seconda lascia una
 * scia — lo stesso difetto che il cursore della console aveva per un'altra
 * ragione.
 * ============================================================================= */
static unsigned int g_sporco = 1;       /* c'e' qualcosa da rifare */
static unsigned int g_sp_tutto = 1;     /* ...e non si sa cosa: tutto */

/* =============================================================================
 * A LIST OF DIRTY RECTANGLES, NOT ONE BOX — 22 September 2026
 *
 * Until today every change was merged into a single bounding box. Two small
 * changes far apart — the clock in the bottom right corner and the pointer
 * in the top left — made a box as large as the screen, and the whole screen
 * was recomposed for two tiny things.
 *
 * ! TWO RECTANGLES ARE MERGED WHEN THE UNION WASTES LITTLE: at most
 * SP_SPRECO pixels more than the two of them. The pointer moving along a
 * line gives overlapping rectangles, and they merge — otherwise the list
 * fills with slivers, and every rectangle costs a pass over the window
 * stack. The four one-pixel sides of a drag outline do NOT merge, and must
 * not: their union is the whole window, which is what the outline is there
 * to avoid repainting.
 *
 * ! WHEN THE LIST IS FULL IT DOES NOT DROP ANYTHING: the new rectangle is
 * merged into the one that grows least. A lost rectangle is old pixels on
 * the screen; a larger one only costs time.
 *
 * Coordinates are half-open: [x0, x1) x [y0, y1), always inside the screen.
 * ============================================================================= */
typedef struct { int x0, y0, x1, y1; } Rett;

#define SPORCHI_MAX  16
#define SP_SPRECO    4096

static Rett         g_sp[SPORCHI_MAX];
static unsigned int g_n_sp = 0;

static unsigned int rett_area(const Rett *r)
{
    return (unsigned int)(r->x1 - r->x0) * (unsigned int)(r->y1 - r->y0);
}

static void rett_unisci(Rett *a, const Rett *b)
{
    if (b->x0 < a->x0) a->x0 = b->x0;
    if (b->y0 < a->y0) a->y0 = b->y0;
    if (b->x1 > a->x1) a->x1 = b->x1;
    if (b->y1 > a->y1) a->y1 = b->y1;
}

static int rett_vicini(const Rett *a, const Rett *b)
{
    Rett u = *a;

    rett_unisci(&u, b);
    return rett_area(&u) <= rett_area(a) + rett_area(b) + SP_SPRECO;
}

static void sporca_tutto(void)
{
    g_sporco = 1;
    g_sp_tutto = 1;
}

static void sporca(int x, int y, int w, int h)
{
    Rett r;
    unsigned int i;

    if (w <= 0 || h <= 0) return;
    r.x0 = x; r.y0 = y; r.x1 = x + w; r.y1 = y + h;
    if (r.x0 < 0) r.x0 = 0;
    if (r.y0 < 0) r.y0 = 0;
    if (r.x1 > (int)g_fb_w) r.x1 = (int)g_fb_w;
    if (r.y1 > (int)g_fb_h) r.y1 = (int)g_fb_h;
    if (r.x1 <= r.x0 || r.y1 <= r.y0) return;

    g_sporco = 1;
    if (g_sp_tutto) return;

    /* Merge with a neighbour, and then again: the grown rectangle may now
     * touch others that it did not touch before. */
    for (i = 0; i < g_n_sp; i++) {
        if (!rett_vicini(&g_sp[i], &r)) continue;

        rett_unisci(&r, &g_sp[i]);
        g_sp[i] = g_sp[--g_n_sp];
        i = (unsigned int)-1;           /* start over */
    }

    if (g_n_sp < SPORCHI_MAX) { g_sp[g_n_sp++] = r; return; }

    /* Full: into the one that grows least. */
    {
        unsigned int migliore = 0, costo_min = 0xFFFFFFFFu;

        for (i = 0; i < g_n_sp; i++) {
            Rett u = g_sp[i];
            unsigned int costo;

            rett_unisci(&u, &r);
            costo = rett_area(&u) - rett_area(&g_sp[i]);
            if (costo < costo_min) { costo_min = costo; migliore = i; }
        }
        rett_unisci(&g_sp[migliore], &r);
    }
}

/* Il rettangolo del puntatore, con un pixel d'aria intorno: the box of the
 * shape shown now, placed by its hot spot (the shadow is inside the box). */
static void sporca_puntatore(int x, int y)
{
    const ex_cursor_def_t *d = &ex_cursor_tab[g_punt_forma];

    sporca(x - d->hot_x - 1, y - d->hot_y - 1, d->w + 2, d->h + 2);
}

/* (0.024, D14) the pointer's size: chosen (32, 48) or by the screen, 48
 * above 1600 pixels of width; the old box and the new one redrawn */
static unsigned int g_punt_scelta = 0;

static void punt_misura(void)
{
    unsigned int lato = g_punt_scelta ? g_punt_scelta : (g_fb_w > 1600 ? 48 : 32);

    sporca_puntatore(g_px, g_py);
    ex_cursor_size(lato);
    sporca_puntatore(g_px, g_py);
}

/* Il rettangolo di una finestra CON la sua cornice, che e' quel che si vede.
 *
 * ! LA CORNICE STA FUORI DA x,y,w,h: quelli sono l'area del CLIENT, e il
 * telaio con la barra del titolo le sta intorno (vedi cornice()). Dichiarare
 * sporca la sola area del client lascerebbe sullo schermo il telaio vecchio —
 * un bordo grigio fermo dove la finestra non c'e' piu'. */
static void sporca_finestra(const Finestra *f, unsigned int x, unsigned int y)
{
    unsigned int alta = (f->stile & WIN_ST_TITOLO) ? BARRA_H : 0;

    sporca((int)x - BORDO, (int)y - BORDO - (int)alta,
           (int)f->w + BORDO * 2, (int)f->h + BORDO * 2 + (int)alta);
}

/* The title bar only: what changes when a window gains or loses the focus.
 * Declaring the whole window would repaint a full-screen editor because
 * another window was clicked. */
static void sporca_barra(const Finestra *f)
{
    if (!(f->stile & WIN_ST_TITOLO)) return;
    sporca((int)f->x - BORDO, (int)f->y - BORDO - BARRA_H,
           (int)f->w + BORDO * 2, BARRA_H + BORDO);
}

/* The four one-pixel sides of an outline — not the rectangle inside. */
static void sporca_contorno(int x, int y, int w, int h)
{
    sporca(x, y, w, 1);
    sporca(x, y + h - 1, w, 1);
    sporca(x, y, 1, h);
    sporca(x + w - 1, y, 1, h);
}


/* =============================================================================
 * MMX NEL COMPOSITORE — otto byte per volta invece di quattro
 *
 * ! IL COMPOSITORE E' L'UNICO POSTO DEL SISTEMA DOVE LA LARGHEZZA DELLA COPIA
 * SI VEDE. A 800x600x32 un fotogramma sono 1,83 MB scritti nel framebuffer, e
 * si riscrive tutto a ogni cambiamento: e' gia' stato il difetto che teneva il
 * server occupato tanto da far scadere le richieste dei client. Ovunque altro
 * in EX-OS si copiano decine di byte e non conta niente.
 *
 * ! I REGISTRI MMX SONO QUELLI DELL'x87, e per questo si puo' fare: il kernel
 * salva lo stato FPU al cambio di contesto (fnsave/fxsave, con commutazione
 * pigra via CR0_TS), quindi copre anche MMX. Senza quel salvataggio, due
 * processi che usassero MMX si calpesterebbero i registri a vicenda.
 *
 * ! E SI CHIAMA emms ALLA FINE DI OGNI GIRO. Dopo un'istruzione MMX i registri
 * x87 restano marcati «in uso»: la prima istruzione in virgola mobile che
 * arriva dopo — anche in un ALTRO processo, se lo scheduler entra prima —
 * trova uno stack che non e' suo. E' l'errore classico di MMX, e non da'
 * nessun sintomo finche' qualcuno non usa la virgola mobile.
 *
 * ! SI CONTROLLA A RUNTIME E SI RIPIEGA. La CPU di base dichiarata ha MMX, ma
 * un Pentium liscio no: senza il controllo, su quella macchina il server
 * morirebbe con un'istruzione non valida invece di andare piu' piano.
 * ============================================================================= */
static int g_mmx = 0;

#if defined(__x86_64__)
/* @EXOS-64: a 64 bit niente MMX scritto a mano. Le due routine qui sotto sono
 * in C, e a compilarle con le istruzioni SSE2 - che ogni processore a 64 bit
 * ha - ci pensa GCC. Si dichiara «c'e'» perche' il ramo veloce e' questo. */
static int mmx_c_e(void) { return 1; }

static void mmx_riempi32(unsigned int *d, unsigned int n, unsigned int c)
{
    while (n--) *d++ = c;
}

static void mmx_copia32(unsigned int *d, const unsigned int *s, unsigned int n)
{
    while (n--) *d++ = *s++;
}
#else
static int mmx_c_e(void)
{
    unsigned int a = 0, b = 0, c = 0, d = 0;

    /* CPUID funzione 1: il bit 23 di EDX dice MMX. Che CPUID stessa esista e'
     * garantito dalla CPU di base (Pentium): sotto quella non si arriva
     * nemmeno qui, perche' il resto del sistema e' compilato per lei. */
    __asm__ __volatile__("cpuid"
                         : "=a"(a), "=b"(b), "=c"(c), "=d"(d)
                         : "a"(1));
    return (d & (1u << 23)) != 0;
}

/* Riempie `n` pixel a 32 bit col colore `c`. */
static void mmx_riempi32(unsigned int *d, unsigned int n, unsigned int c)
{
    unsigned int coppie = n >> 1;

    if (coppie) {
        __asm__ __volatile__(
            "movd      %2, %%mm0\n\t"
            "punpckldq %%mm0, %%mm0\n\t"   /* mm0 = colore:colore */
            "1:\n\t"
            "movq      %%mm0, (%0)\n\t"
            "addl      $8, %0\n\t"
            "decl      %1\n\t"
            "jnz       1b\n\t"
            "emms"
            : "+r"(d), "+r"(coppie)
            : "rm"(c)
            : "memory", "cc");
    }

    /* Il pixel dispari in coda, se c'e'. */
    if (n & 1u) *d = c;
}

/* Copia `n` pixel a 32 bit. */
static void mmx_copia32(unsigned int *d, const unsigned int *s, unsigned int n)
{
    unsigned int coppie = n >> 1;

    if (coppie) {
        __asm__ __volatile__(
            "1:\n\t"
            "movq      (%1), %%mm0\n\t"
            "movq      %%mm0, (%0)\n\t"
            "addl      $8, %0\n\t"
            "addl      $8, %1\n\t"
            "decl      %2\n\t"
            "jnz       1b\n\t"
            "emms"
            : "+r"(d), "+r"(s), "+r"(coppie)
            :
            : "memory", "cc");
    }

    if (n & 1u) *d = *s;
}
#endif

/* -----------------------------------------------------------------------------
 * Lo schermo, un pixel per volta
 *
 * ! LA CONVERSIONE STA QUI E SOLO QUI. E' l'unico posto del sistema che sa se
 * lo schermo e' a 16, 24 o 32 bit: i client disegnano sempre in ARGB a 32 e
 * non lo sanno. Un toolkit che dovesse conoscere il formato dello schermo
 * avrebbe sei strade da provare invece di una.
 * --------------------------------------------------------------------------- */
/* =============================================================================
 * IL RITAGLIO — si ricompone solo cio' che e' cambiato
 *
 * ! IL RITAGLIO STA NELLE DUE PRIMITIVE, NON NEI CHIAMANTI, ed e' l'unica
 * disposizione che non si puo' dimenticare: `px()` e `riempi()` sono le sole
 * due strade per arrivare al framebuffer, quindi tutto cio' che disegna —
 * cornici, prese, contorni, il puntatore — eredita il ritaglio senza sapere
 * che esiste. Metterlo in componi() vorrebbe dire ricordarselo a ogni funzione
 * nuova, e prima o poi qualcuno non se lo ricorda.
 *
 * ! LA COPIA DELLA ZONA DEL CLIENT E' L'ECCEZIONE, e ce l'ha per forza: non
 * passa dalle primitive perche' copia righe intere con MMX, ed e' proprio
 * quella la ragione per cui e' veloce. Li' il ritaglio si applica a mano, e
 * c'e' un commento che lo dice.
 * ============================================================================= */
/* How many pixels reached the framebuffer: `wserver -conta` prints it. */
static unsigned int g_conta = 0;
/* (0.025, voce 150) -resta: given by /exwin/bin/accesso, the graphical
 * login, to its own server and to every session's. At the end the screen is
 * NOT put back in text (modo_testo): the next server - the login window, the
 * next session - starts at once, and from text the graphics could not come
 * back without a reboot (Stage 2 alone sets a mode). */
static int g_resta = 0;
static unsigned int g_conta_px = 0, g_conta_fot = 0;

static unsigned int g_clip_x = 0, g_clip_y = 0;
static unsigned int g_clip_w = 0, g_clip_h = 0;   /* w=0 vuol dire «tutto» */

static void clip_tutto(void)
{
    g_clip_x = 0; g_clip_y = 0;
    g_clip_w = 0; g_clip_h = 0;
}

static void clip_metti(unsigned int x, unsigned int y,
                       unsigned int w, unsigned int h)
{
    g_clip_x = x; g_clip_y = y;
    g_clip_w = w; g_clip_h = h;
}


static void px(unsigned int x, unsigned int y, unsigned int c)
{
    unsigned char *p;

    if (x >= g_fb_w || y >= g_fb_h) return;
    if (g_clip_w != 0 &&
        (x < g_clip_x || x >= g_clip_x + g_clip_w ||
         y < g_clip_y || y >= g_clip_y + g_clip_h)) return;

    p = g_fb + y * g_fb_passo + x * (g_fb_bit >> 3);
    g_conta_px++;

    if (g_fb_bit == 32) {
        *(unsigned int *)p = c;
    } else if (g_fb_bit == 24) {
        p[0] = (unsigned char)(c);
        p[1] = (unsigned char)(c >> 8);
        p[2] = (unsigned char)(c >> 16);
    } else {    /* 16 bit, 5-6-5 */
        unsigned int v = (((c >> 16) & 0xF8) << 8) |
                         (((c >> 8)  & 0xFC) << 3) |
                         (( c        & 0xF8) >> 3);
        *(unsigned short *)p = (unsigned short)v;
    }
}

/* =============================================================================
 * L'ACCELERATORE 2D, QUANDO C'E'
 *
 * ! IL RAMO SOFTWARE E' IL RAMO NORMALE, non un ripiego. La stragrande
 * maggioranza delle schede che EX-OS incontra non ha un motore 2D pilotabile:
 * VESA, il framebuffer generico, QEMU. Li' `ipc_lookup` non trova niente,
 * g_acc resta zero, e si riempie con le primitive MMX qui sotto — che vanno a
 * 377 MB/s misurati, cioe' al limite del bus per la scrittura.
 *
 * ! E NON SI CHIEDONO PRIVILEGI, SI CHIEDE UN RETTANGOLO. Il motore si pilota
 * con mmio_map e ioport_bind, che sono da driver: questo server quei privilegi
 * li ha persi APPOSTA il 19 agosto 2026, e riprenderseli per andare piu' forte
 * sarebbe tornare indietro di un mese. Il perche' per esteso sta in testa a
 * drivers/accel/accel_proto.h.
 *
 * ! IL SERVIZIO SI CERCA UNA VOLTA SOLA, ALL'AVVIO, E NON SI RICERCA PIU'.
 * Un `ipc_lookup` dentro riempi() sarebbe una ricerca per rettangolo — decine
 * di migliaia al secondo — per una risposta che non cambia mai: o
 * l'acceleratore c'e' dall'inizio o non c'e' affatto.
 * ============================================================================= */
static int g_acc = 0;             /* il PID del servizio, 0 = disegno da me */

/* =============================================================================
 * acc_riempi — un rettangolo chiesto al motore. 1 = l'ha fatto lui.
 *
 * ! SI ASPETTA LA RISPOSTA, e non e' pigrizia: il motore scrive nello STESSO
 * framebuffer in cui stiamo per scrivere noi la riga dopo. Tornare prima che
 * abbia finito vorrebbe dire due padroni sugli stessi pixel, e il risultato
 * dipenderebbe da chi arriva primo.
 *
 * ! MA SI ASPETTA CON ipc_scegli, NON CON ipc_recv_timeout, E QUESTA E' LA RIGA
 * IMPORTANTE DI TUTTO IL FILE.
 *
 * La regola di questo server la detta il commento sopra mouse_chiedi(): «LA
 * MAILBOX LA LEGGE UN POSTO SOLO». Li' c'era una ipc_recv_timeout() che leggeva
 * QUALUNQUE messaggio trovasse — compresa la richiesta di un client che stava
 * chiedendo una finestra, che finiva interpretata come uno stato del mouse e
 * spariva. Una ipc_recv_timeout() qui dentro rifarebbe lo stesso difetto, con
 * lo stesso sintomo: «il server non risponde», una volta su tre.
 *
 * ipc_scegli passa un FILTRO: quel che non e' l'esito che aspettiamo non ci
 * passa mai per le mani, resta sullo scaffale della libc, e lo raccoglie il
 * ciclo principale — che legge con ipc_recv, e ipc_recv lo scaffale lo serve
 * PRIMA della coda del kernel (vedi lib/libc.c).
 *
 * ! E MENTRE ASPETTA, SVUOTA. La mailbox del kernel e' profonda QUATTRO
 * messaggi, e quando e' piena ogni ipc_send verso di noi fallisce — compresa la
 * consegna di un tasto, e il servizio 'kbd' a quel punto rimette la console in
 * cooked e i tasti tornano alla shell. E' successo davvero, ed e' scritto sopra
 * mouse_chiedi(). ipc_scegli legge, filtra e mette da parte in continuazione:
 * durante l'attesa la coda del kernel si SVUOTA invece di riempirsi. Un'attesa
 * cieca sarebbe stata il contrario.
 *
 * ! LA SCADENZA E' GENEROSA APPOSTA: 200 ms non e' quanto ci mette un
 * riempimento (sono millisecondi), e' quanto si e' disposti ad aspettare prima
 * di dire «questo servizio non c'e' piu'». Allo scadere si disegna da se': un
 * motore che non risponde deve costare un fotogramma lento, non un rettangolo
 * che non c'e'.
 * ============================================================================= */
static int acc_esito_mio(const IpcMessage *meta, void *dato)
{
    if (meta->tipo == ACC_MSG_ESITO &&
        meta->sender_pid == *(unsigned int *)dato) return IPC_MIO;
    return IPC_ALTRUI;
}

static int acc_riempi(unsigned int x, unsigned int y, unsigned int w,
                      unsigned int h, unsigned int c)
{
    AccRiempi    r;
    AccEsito     e;
    IpcMessage   meta;
    unsigned int chi = (unsigned int)g_acc;

    r.x = x; r.y = y; r.w = w; r.h = h; r.colore = c;

    if (ipc_send(chi, ACC_MSG_RIEMPI, &r, sizeof(r)) < 0) return 0;
    if (ipc_scegli(acc_esito_mio, &chi, &meta, &e, sizeof(e), 200) < 0) return 0;

    return (e.esito == 0);
}

/* =============================================================================
 * acc_mostra / acc_schermo (0.027, voce 155) - a card that shows only what it
 * is told (VMware SVGA II, VirtualBox VMSVGA): the service asked for them in
 * AccInfo.vuole. ONE message per composed frame, the union of its
 * rectangles, and NO WAIT: it is a notice, not a request. ! A FULL MAILBOX
 * LOSES NOTHING: what did not go is kept and goes with the next frame.
 * ============================================================================= */
static int  g_acc_mostra = 0;
static Rett g_mostra_resto;
static int  g_mostra_resta = 0;

static void acc_mostra(const Rett *r)
{
    AccMostra m;
    Rett      u = *r;

    if (!g_acc_mostra) return;
    if (g_mostra_resta) {
        if (g_mostra_resto.x0 < u.x0) u.x0 = g_mostra_resto.x0;
        if (g_mostra_resto.y0 < u.y0) u.y0 = g_mostra_resto.y0;
        if (g_mostra_resto.x1 > u.x1) u.x1 = g_mostra_resto.x1;
        if (g_mostra_resto.y1 > u.y1) u.y1 = g_mostra_resto.y1;
    }
    if (u.x0 < 0) u.x0 = 0;
    if (u.y0 < 0) u.y0 = 0;
    if (u.x1 > (int)g_fb_w) u.x1 = (int)g_fb_w;
    if (u.y1 > (int)g_fb_h) u.y1 = (int)g_fb_h;
    if (u.x1 <= u.x0 || u.y1 <= u.y0) return;
    m.x = (unsigned int)u.x0; m.y = (unsigned int)u.y0;
    m.w = (unsigned int)(u.x1 - u.x0); m.h = (unsigned int)(u.y1 - u.y0);
    g_mostra_resta = ipc_send((unsigned int)g_acc, ACC_MSG_MOSTRA, &m, sizeof(m)) < 0;
    g_mostra_resto = u;
}

static void acc_schermo(unsigned int mio)
{
    AccSchermo s;

    if (!g_acc_mostra) return;
    s.mio = mio;
    (void)ipc_send((unsigned int)g_acc, ACC_MSG_SCHERMO, &s, sizeof(s));
}

static int acc_info_mio(const IpcMessage *meta, void *dato)
{
    if (meta->tipo == ACC_MSG_INFO_R &&
        meta->sender_pid == *(unsigned int *)dato) return IPC_MIO;
    return IPC_ALTRUI;
}

/* The 2D service found: say it, and ask whether the card wants to be told
 * what changed (0.027, voce 155; an older service answers a shorter AccInfo:
 * vuole stays 0). */
static void acc_collega(int pid)
{
    char         r[96];
    AccInfo      inf;
    IpcMessage   meta;
    unsigned int chi = (unsigned int)pid;

    g_acc = pid;
    g_acc_mostra = 0;
    g_mostra_resta = 0;
    snprintf(r, sizeof(r), "wserver: motore 2D '%s' (PID %d): i riempimenti grandi"
             " vanno alla scheda", ACC_SERVIZIO, pid);
    log_seriale(r);
    memset(&inf, 0, sizeof(inf));
    if (ipc_send(chi, ACC_MSG_INFO, &chi, sizeof(chi)) == 0 &&
        ipc_scegli(acc_info_mio, &chi, &meta, &inf, sizeof(inf), 500) >= 0 &&
        meta.len >= sizeof(inf) && (inf.vuole & ACC_VUOLE_MOSTRA)) {
        g_acc_mostra = 1;
        snprintf(r, sizeof(r), "wserver: la scheda '%s' mostra solo cio' che le si"
                 " dice: le mando i rettangoli", inf.nome);
        log_seriale(r);
        acc_schermo(1);
    }
}

/* =============================================================================
 * acc_controlla (0.033, voce 184 step C): THE 2D SERVICE COMES AND GOES.
 * ! IT WAS LOOKED FOR ONCE, AT START: a driver started after the desktop
 * (avvio.sh puts the 2D service in the background) never got used, and one
 * that stopped left g_acc on a dead pid - every fill paid a failed send.
 * Now every two seconds one ipc_lookup: gone, we draw ourselves; back, or
 * another one, we use it, and a card that shows only what it is told gets
 * the whole screen once.
 * ============================================================================= */
static void acc_controlla(void)
{
    int pid = ipc_lookup(ACC_SERVIZIO);

    if (pid < 0) pid = 0;
    if (pid == g_acc) return;
    if (g_acc) {
        char r[96];

        snprintf(r, sizeof(r), "wserver: il motore 2D (PID %d) non c'e' piu': disegno da me", g_acc);
        log_seriale(r);
        g_acc = 0;
        g_acc_mostra = 0;
        g_mostra_resta = 0;
    }
    if (pid > 0) {
        acc_collega(pid);
        sporca_tutto();
    }
}

/* ! LA STRADA VELOCE A 32 BIT NON E' UN LUSSO: riempire lo sfondo di
 * 800x600 con una chiamata di funzione per pixel sono 480000 chiamate a
 * fotogramma, ed e' quanto bastava a far scadere le richieste dei client.
 * Qui si scrive una riga per volta, e la strada generale resta per gli altri
 * formati. */
static void riempi(unsigned int x, unsigned int y, unsigned int w,
                   unsigned int h, unsigned int c)
{
    unsigned int i, j;

    /* Il ritaglio si applica QUI, una volta, e non dentro il ciclo: e' la
     * stessa ragione per cui il confine dello schermo si taglia qui sopra. */
    if (g_clip_w != 0) {
        unsigned int x1 = x + w, y1 = y + h;
        unsigned int cx1 = g_clip_x + g_clip_w, cy1 = g_clip_y + g_clip_h;

        if (x  < g_clip_x) x = g_clip_x;
        if (y  < g_clip_y) y = g_clip_y;
        if (x1 > cx1) x1 = cx1;
        if (y1 > cy1) y1 = cy1;
        if (x1 <= x || y1 <= y) return;
        w = x1 - x;
        h = y1 - y;
    }

    if (g_fb_bit == 32) {
        if (x >= g_fb_w || y >= g_fb_h) return;
        if (x + w > g_fb_w) w = g_fb_w - x;
        if (y + h > g_fb_h) h = g_fb_h - y;

        /* =================================================================
         * ! L'ACCELERATORE SOLO SOPRA LA SOGLIA, E LA SOGLIA E' IL PUNTO.
         *
         * Un giro di IPC — richiesta, cambio di contesto, risposta — costa
         * qualche decina di microsecondi. Riempire 4096 pixel a 32 bit ne
         * costa 43 alla CPU. Sotto quella misura mandare il messaggio e'
         * una PERDITA NETTA: si pagherebbe il messaggio per risparmiare meno
         * del messaggio. Sopra si guadagna, e lo sfondo intero — 480000
         * pixel, 5,1 ms contro 2,6 — se li mangia senza accorgersene.
         *
         * ! E IL RITAGLIO E' GIA' STATO APPLICATO QUI SOPRA: quel che si manda
         * e' il rettangolo VERO, non quello chiesto. Mandare prima del
         * ritaglio vorrebbe dire far disegnare al motore fuori dalla regione
         * sporca, cioe' rovinare quel che non andava ridisegnato.
         *
         * ! SE L'ACCELERATORE DICE DI NO SI DISEGNA LO STESSO, subito sotto.
         * Un motore che non risponde deve costare un fotogramma lento, non un
         * rettangolo che non c'e': chi ha chiesto crede di aver disegnato.
         * ================================================================= */
        g_conta_px += w * h;
        /* With the shadow the fill must land in RAM, where the card's
         * engine cannot reach: the accelerator is for the screen only. */
        if (g_acc && !g_ombra && (unsigned int)(w * h) >= ACC_SOGLIA_PX &&
            acc_riempi(x, y, w, h, c))
            return;

        for (j = 0; j < h; j++) {
            unsigned int *p = (unsigned int *)(g_fb + (y + j) * g_fb_passo + x * 4);

            if (g_mmx) { mmx_riempi32(p, w, c); continue; }
            for (i = 0; i < w; i++) p[i] = c;
        }
        return;
    }

    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            px(x + i, y + j, c);
}

static void scrivi_n(unsigned int x, unsigned int y, const char *s,
                     unsigned int c, unsigned int max)
{
    unsigned int i;

    for (i = 0; s[i] && i < max; i++) {
        const unsigned char *g = &font8x16[(unsigned char)s[i] * 16];
        unsigned int r, b;

        for (r = 0; r < 16; r++)
            for (b = 0; b < 8; b++)
                if (g[r] & (0x80 >> b)) px(x + i * 8 + b, y + r, c);
    }
}

/* -----------------------------------------------------------------------------
 * Comporre
 *
 * ! SI RIDISEGNA TUTTO, E PER ADESSO VA BENE. Un compositore serio ridisegna
 * solo cio' che e' cambiato, e ci arrivera': ma la lista delle regioni sporche
 * e' la struttura piu' facile da sbagliare di un server grafico, e sbagliarla
 * si vede come pezzi di finestra che restano sullo schermo dopo che la
 * finestra se n'e' andata. Prima che sia giusto, poi che sia veloce.
 * --------------------------------------------------------------------------- */
/* =============================================================================
 * ! GLI ANGOLI APPARTENGONO ALLA LUCE, e non e' un dettaglio da lasciare al
 * caso: le due righe si incontrano in due angoli, e chi ci arriva per ultimo
 * decide come si vede lo spigolo. Disegnando prima l'ombra e poi la luce
 * restano chiari l'angolo in alto a destra e quello in basso a sinistra — che
 * e' come si vede uno spigolo illuminato da sopra a sinistra. Al contrario si
 * ottiene un rettangolo che sembra ritagliato male.
 *
 * La stessa aritmetica sta in bordo3d() dentro lib/exwin/exwin.c: sono due
 * processi diversi e non c'e' modo di condividerla, ma e' la stessa regola —
 * e quando una si tocca va toccata anche l'altra, o telaio e controlli
 * prenderebbero la luce da due parti.
 * ============================================================================= */
static void bordo3d(unsigned int x, unsigned int y, unsigned int w,
                    unsigned int h, unsigned int sopra, unsigned int sotto)
{
    if (w == 0 || h == 0) return;

    riempi(x, y + h - 1, w, 1, sotto);
    riempi(x + w - 1, y, 1, h, sotto);
    riempi(x, y, w, 1, sopra);
    riempi(x, y, 1, h, sopra);
}

static void rilievo(unsigned int x, unsigned int y, unsigned int w, unsigned int h)
{
    bordo3d(x, y, w, h, C_LUCE, C_OMBRA);
}

static void incavo(unsigned int x, unsigned int y, unsigned int w, unsigned int h)
{
    bordo3d(x, y, w, h, C_OMBRA, C_LUCE);
}

/* Who gets the minimize button: a window a person switches to — with title
 * and close button, not the desktop, not the taskbar, not a modal dialog
 * (minimizing the question would leave its owner blocked with nothing on
 * screen to answer) — and wide enough for two buttons and some title. */
static int puo_ridursi(const Finestra *f)
{
    return (f->stile & WIN_ST_TITOLO) && (f->stile & WIN_ST_CHIUDI) &&
           !(f->stile & (WIN_ST_MODALE | WIN_ST_SFONDO | WIN_ST_SOPRA)) &&
           f->w >= 3 * BARRA_H;
}

/* =============================================================================
 * Il pulsante «a tutto schermo» (wserver 0.011, 10 ottobre 2026)
 *
 * Chiesto dall'utente: fra il pulsante che riduce a icona e quello che
 * chiude, uno che ingrandisce la finestra fino a riempire lo schermo, e
 * premuto di nuovo la riporta dov'era e com'era.
 *
 * ! LO HA CHI HA GIA' LA PRESA NELL'ANGOLO, e nessun altro: WIN_ST_RIDIM e' la
 * parola con cui un'applicazione dice «so rifare la mia disposizione a
 * un'altra misura» (vedi win_proto.h). Ingrandire una finestra che non lo sa
 * fare darebbe i suoi controlli in un angolo di un rettangolo grigio. Cosi'
 * nessun programma va toccato: chi si ridimensiona si ingrandisce.
 *
 * Lo fa il server, come il trascinamento della presa: sposta, da' la zona
 * nuova, lo dice al client con gli stessi due messaggi di sempre.
 * ========================================================================== */
static void massimizza(int idx);

static int puo_ingrandirsi(const Finestra *f)
{
    return puo_ridursi(f) && (f->stile & WIN_ST_RIDIM) && f->w >= 5 * BARRA_H;
}

/* (0.031) WIN_MSG_MASSIMIZZA: a window without the server's frame asks it
 * itself - resizable as created (stile_vero keeps it), not modal, no pop-up */
static int puo_ingrandirsi_da_se(const Finestra *f)
{
    if (f->telaio == WIN_TELAIO_NUDO)
        return (f->stile_vero & WIN_ST_RIDIM) &&
               !(f->stile & (WIN_ST_MODALE | WIN_ST_SFONDO | WIN_ST_SOPRA | WIN_ST_COMPARSA));
    return puo_ingrandirsi(f);
}

static void cornice(const Finestra *f, unsigned int attiva)
{
    unsigned int alta = (f->stile & WIN_ST_TITOLO) ? BARRA_H : 0;
    unsigned int bx = f->x - BORDO;
    unsigned int by = f->y - BORDO - alta;
    unsigned int bw = f->w + BORDO * 2;
    unsigned int bh = f->h + BORDO * 2 + alta;

    if (f->stile & WIN_ST_BORDO) {
        /* Il telaio: prima il grigio dappertutto, poi i due anelli. Riempire
         * tutto e ridisegnarci sopra costa meno che ritagliare quattro strisce
         * — e i pixel di mezzo li copre comunque la zona del client. */
        riempi(bx, by, bw, BORDO, C_TELAIO);
        riempi(bx, by + bh - BORDO, bw, BORDO, C_TELAIO);
        riempi(bx, by, BORDO, bh, C_TELAIO);
        riempi(bx + bw - BORDO, by, BORDO, bh, C_TELAIO);

        rilievo(bx, by, bw, bh);                        /* il telaio sporge */
        incavo(bx + 1, by + 1, bw - 2, bh - 2);         /* il dentro rientra */
    }

    if (f->stile & WIN_ST_TITOLO) {
        unsigned int ty = f->y - alta;

        riempi(f->x, ty, f->w, alta, attiva ? C_BARRA_ATT : C_BARRA_INA);
        rilievo(f->x, ty, f->w, alta);
        /* ! THE TITLE STAYS INSIDE ITS BAR (wserver 0.013): since a title
         * can be of any length, it stops before the buttons instead of
         * running over the window next to this one. */
        {
            unsigned int bottoni = ((f->stile & WIN_ST_CHIUDI) ? 1u : 0u) +
                                   (puo_ridursi(f) ? 1u : 0u) +
                                   (puo_ingrandirsi(f) ? 1u : 0u);
            unsigned int spazio = bottoni * BARRA_H + 5u;

            /* bold, as the classic theme wants it: the same text twice,
             * one pixel apart (one column less, for that pixel) */
            if (f->w > spazio + 9u) {
                scrivi_n(f->x + 5, ty + (alta - 16) / 2, f->titolo,
                         attiva ? C_TITOLO : C_TITOLO_INA, (f->w - spazio - 1u) / 8u);
                scrivi_n(f->x + 6, ty + (alta - 16) / 2, f->titolo,
                         attiva ? C_TITOLO : C_TITOLO_INA, (f->w - spazio - 1u) / 8u);
            }
        }

        /* ! IL PULSANTE DI CHIUSURA E' UN OGGETTO, NON UN QUADRATO ROSSO.
         * Sporge come un pulsante e ha dentro un quadratino: e' cosi' che si
         * riconosce come una cosa da premere invece che come una decorazione
         * della barra. */
        if (f->stile & WIN_ST_CHIUDI) {
            unsigned int cx = f->x + f->w - BARRA_H + 1;
            unsigned int cy = ty + 2;
            unsigned int cl = BARRA_H - 4;

            riempi(cx, cy, cl, cl, C_TELAIO);
            rilievo(cx, cy, cl, cl);
            riempi(cx + 4, cy + 4, cl - 8, cl - 8, C_CHIUDI);
            incavo(cx + 4, cy + 4, cl - 8, cl - 8);
        }

        /* The minimize button, left of the close one: the same raised
         * square, with a short bar at the bottom — the «_» everyone knows. */
        if (puo_ridursi(f)) {
            /* Terzo da destra quando c'e' anche «a tutto schermo», che sta
             * fra questo e la chiusura: riduci, ingrandisci, chiudi. */
            unsigned int cx = f->x + f->w - (puo_ingrandirsi(f) ? 3 : 2) * BARRA_H + 1;
            unsigned int cy = ty + 2;
            unsigned int cl = BARRA_H - 4;

            riempi(cx, cy, cl, cl, C_TELAIO);
            rilievo(cx, cy, cl, cl);
            riempi(cx + 4, cy + cl - 6, cl - 8, 2, C_RIDUCI);
        }

        /* The maximize button, between the other two: a window with a thick top
         * edge. When the window is already full screen, two smaller ones one
         * over the other: «put it back». */
        if (puo_ingrandirsi(f)) {
            unsigned int cx = f->x + f->w - 2 * BARRA_H + 1;
            unsigned int cy = ty + 2;
            unsigned int cl = BARRA_H - 4;

            riempi(cx, cy, cl, cl, C_TELAIO);
            rilievo(cx, cy, cl, cl);
            if (!f->massima) {
                riempi(cx + 4, cy + 4, cl - 8, 2, C_RIDUCI);            /* sopra, spesso */
                riempi(cx + 4, cy + cl - 5, cl - 8, 1, C_RIDUCI);
                riempi(cx + 4, cy + 4, 1, cl - 8, C_RIDUCI);
                riempi(cx + cl - 5, cy + 4, 1, cl - 8, C_RIDUCI);
            } else {
                unsigned int q = cl - 11;                               /* lato dei due riquadri */

                riempi(cx + 7, cy + 3, q, 2, C_RIDUCI);                 /* quello dietro */
                riempi(cx + 7 + q - 1, cy + 3, 1, q, C_RIDUCI);
                riempi(cx + 4, cy + 6, q, 2, C_RIDUCI);                 /* quello davanti */
                riempi(cx + 4, cy + 6 + q - 1, q, 1, C_RIDUCI);
                riempi(cx + 4, cy + 6, 1, q, C_RIDUCI);
                riempi(cx + 4 + q - 1, cy + 6, 1, q, C_RIDUCI);
            }
        }
    }
}

/* ! TRE SEGNI IN DIAGONALE, come li fa chiunque, e non un'icona: e' l'unica
 * forma che si riconosce a 14 pixel di lato senza spiegazioni. */
static void presa(const Finestra *f)
{
    unsigned int bx = f->x + f->w - PRESA;
    unsigned int by = f->y + f->h - PRESA;
    unsigned int i, k;

    /* ! ANCHE LA PRESA SPORGE, e per la stessa ragione del pulsante di
     * chiusura: un disegno sopra i pixel del client sembra una macchia
     * dell'applicazione, un oggetto in rilievo sembra una cosa da tirare. */
    riempi(bx, by, PRESA, PRESA, C_TELAIO);
    rilievo(bx, by, PRESA, PRESA);

    for (k = 0; k < 2; k++) {
        unsigned int off = 4 + k * 4;

        for (i = 1; i + off < PRESA - 1; i++)
            px(bx + i + off, by + PRESA - 1 - i, C_PRESA);
    }
}

/* Il contorno di dove la finestra andra' a finire. Si disegna per ultimo,
 * sopra tutto: e' l'unica cosa che deve restare visibile qualunque sia la
 * finestra che ci sta sotto. */
static void contorno(unsigned int x, unsigned int y, unsigned int w, unsigned int h)
{
    riempi(x, y, w, 1, C_CONTORNO);
    riempi(x, y + h - 1, w, 1, C_CONTORNO);
    riempi(x, y, 1, h, C_CONTORNO);
    riempi(x + w - 1, y, 1, h, C_CONTORNO);
}

/* =============================================================================
 * WHO OWNS EACH PIXEL — visible regions, as X does it (22 September 2026)
 *
 * Until today componi() painted the whole background and then every window
 * from the bottom up: a pixel covered by three windows was written four
 * times. Now every dirty rectangle is split first: the background gets only
 * what no window covers, and each window only what no window above it
 * covers. Every pixel is written once, by its owner.
 *
 * ! THE BOTTOM-TO-TOP ORDER STAYS, AND IT IS WHAT MAKES THIS SAFE. The
 * splitting only REMOVES areas that a window above will paint anyway. When
 * it cannot split (the list of pieces is full) it keeps the piece whole: the
 * result is the old overdraw, never a hole. A hole would be old pixels on
 * the screen; overdraw is only time.
 *
 * ! ONLY A WINDOW THAT PAINTS ALL OF ITS RECTANGLE HIDES WHAT IS BELOW. Three
 * cases do not, and they are not subtracted:
 *   - no client zone yet (zona_virt == 0): the frame is drawn, the inside not;
 *   - the frame sticks out on the left or on top of the screen: cornice()
 *     then drops whole bars (riempi() refuses a start outside the screen);
 *   - the border strip of a window WITHOUT WIN_ST_BORDO: nobody paints it,
 *     so it stays background.
 *
 * ! NOTHING IS CACHED. The pieces are recomputed for every dirty rectangle:
 * with the windows of a desktop it is a few hundred comparisons, less than a
 * single row of pixels, and a cache is one more thing that can go stale.
 * ============================================================================= */
#define PEZZI_MAX 64

/* The rectangle a window paints over when it is drawn. */
static int finestra_rett(const Finestra *f, Rett *r)
{
    int alta  = (f->stile & WIN_ST_TITOLO) ? BARRA_H : 0;

    r->x0 = (int)f->x - BORDO;
    r->y0 = (int)f->y - BORDO - alta;
    r->x1 = (int)f->x + (int)f->w + BORDO;
    r->y1 = (int)f->y + (int)f->h + BORDO;
    return r->x1 > r->x0 && r->y1 > r->y0;
}

/* The rectangle a window certainly covers, or 0 if it cannot promise one. */
static int finestra_opaca(const Finestra *f, Rett *r)
{
    int alta  = (f->stile & WIN_ST_TITOLO) ? BARRA_H : 0;
    int bordo = (f->stile & WIN_ST_BORDO) ? BORDO : 0;

    if (!f->usata || !(f->stile & WIN_ST_VISIBILE) || !f->zona_virt) return 0;

    r->x0 = (int)f->x - bordo;
    r->y0 = (int)f->y - bordo - alta;
    r->x1 = (int)f->x + (int)f->w + bordo;
    r->y1 = (int)f->y + (int)f->h + bordo;

    /* Outside on the left or on top: see the comment above. The x of the
     * CLIENT is also checked, since its copy is skipped entirely when it is
     * not on the screen. */
    if (r->x0 < 0 || r->y0 < 0) return 0;
    if (f->x >= g_fb_w || f->y >= g_fb_h) return 0;
    return r->x1 > r->x0 && r->y1 > r->y0;
}

static int rett_interseca(Rett *a, const Rett *b)
{
    if (b->x0 > a->x0) a->x0 = b->x0;
    if (b->y0 > a->y0) a->y0 = b->y0;
    if (b->x1 < a->x1) a->x1 = b->x1;
    if (b->y1 < a->y1) a->y1 = b->y1;
    return a->x1 > a->x0 && a->y1 > a->y0;
}

/* v minus b, in place. At most four pieces for each rectangle of v; when
 * they do not fit, the rectangle stays whole (see above: overdraw, not a
 * hole). Returns the new count. */
static unsigned int sottrai(Rett *v, unsigned int n, const Rett *b)
{
    Rett         nuovi[PEZZI_MAX];
    unsigned int m = 0, i;

    for (i = 0; i < n; i++) {
        const Rett *a = &v[i];
        Rett        p[4];
        unsigned int k = 0, j;
        int y0, y1;

        if (b->x0 >= a->x1 || b->x1 <= a->x0 ||
            b->y0 >= a->y1 || b->y1 <= a->y0) {
            if (m < PEZZI_MAX) nuovi[m++] = *a;
            continue;
        }

        y0 = (b->y0 > a->y0) ? b->y0 : a->y0;
        y1 = (b->y1 < a->y1) ? b->y1 : a->y1;

        if (b->y0 > a->y0) { p[k].x0 = a->x0; p[k].x1 = a->x1; p[k].y0 = a->y0; p[k].y1 = b->y0; k++; }
        if (b->y1 < a->y1) { p[k].x0 = a->x0; p[k].x1 = a->x1; p[k].y0 = b->y1; p[k].y1 = a->y1; k++; }
        if (b->x0 > a->x0) { p[k].x0 = a->x0; p[k].x1 = b->x0; p[k].y0 = y0;    p[k].y1 = y1;    k++; }
        if (b->x1 < a->x1) { p[k].x0 = b->x1; p[k].x1 = a->x1; p[k].y0 = y0;    p[k].y1 = y1;    k++; }

        if (m + k + (n - i - 1) > PEZZI_MAX) {
            /* No room to split: keep it whole. */
            if (m < PEZZI_MAX) nuovi[m++] = *a;
            continue;
        }
        for (j = 0; j < k; j++) nuovi[m++] = p[j];
    }

    for (i = 0; i < m; i++) v[i] = nuovi[i];
    return m;
}

static void clip_rett(const Rett *r)
{
    clip_metti((unsigned int)r->x0, (unsigned int)r->y0,
               (unsigned int)(r->x1 - r->x0), (unsigned int)(r->y1 - r->y0));
}

/* One window, inside the current clip: frame, client pixels, grip. */
static void disegna_finestra(int idx)
{
    Finestra *f = &g_fin[idx];
    const unsigned int *src;
    unsigned int i, j;

    /* ! «ATTIVA» VUOL DIRE «HA IL FUOCO», NON «E' L'ULTIMA DELLA PILA», e
     * fino al 18 agosto 2026 qui c'era la seconda. Sembrava la stessa cosa
     * e non lo era: la barra delle applicazioni ha WIN_ST_SOPRA, quindi
     * sta SEMPRE in cima — e quindi NESSUNA finestra normale risultava mai
     * attiva. Le barre del titolo erano tutte grigie, e non si vedeva
     * quale finestra avrebbe ricevuto i tasti.
     *
     * Il fuoco lo sa gia' il server, e lo sa bene: salta lo sfondo e le
     * finestre «sopra» apposta (vedi prende_fuoco_da_solo). */
    cornice(f, idx == g_fuoco);

    /* ! I PIXEL SI LEGGONO DALLA ZONA DEL CLIENT SENZA FIDARSI DELLA
     * MISURA CHE IL CLIENT CREDE DI AVERE: il ciclo va sui numeri che
     * abbiamo noi. La zona e' condivisa, quindi il client puo' averci
     * scritto qualunque cosa — ma non puo' cambiarne la dimensione. */
    src = (const unsigned int *)f->zona_virt;
    if (!src) return;

    if (g_fb_bit == 32 && f->x < g_fb_w && f->y < g_fb_h) {
        unsigned int ww = (f->x + f->w > g_fb_w) ? g_fb_w - f->x : f->w;
        unsigned int hh = (f->y + f->h > g_fb_h) ? g_fb_h - f->y : f->h;
        unsigned int x0 = 0, j0 = 0;

        /* ! QUI IL RITAGLIO SI FA A MANO, e il perche' sta accanto a
         * clip_metti(): questa copia non passa dalle primitive apposta —
         * va per righe intere con MMX, ed e' quello che la rende veloce.
         * Si tagliano le colonne una volta prima del ciclo, e ora anche le
         * righe: con un pezzo alto dieci pixel, scorrere tutte le righe
         * della finestra per scartarle sarebbe il grosso del lavoro. */
        if (g_clip_w != 0) {
            unsigned int cx1 = g_clip_x + g_clip_w;
            unsigned int cy1 = g_clip_y + g_clip_h;
            unsigned int fx1 = f->x + ww;

            if (f->x + ww <= g_clip_x || f->x >= cx1) ww = 0;
            else {
                if (f->x < g_clip_x) x0 = g_clip_x - f->x;
                if (fx1 > cx1) fx1 = cx1;
                ww = fx1 - (f->x + x0);
            }

            if (f->y + hh <= g_clip_y || f->y >= cy1) hh = 0;
            else {
                if (f->y < g_clip_y) j0 = g_clip_y - f->y;
                if (f->y + hh > cy1) hh = cy1 - f->y;
            }
        }

        for (j = j0; ww && j < hh; j++) {
            unsigned int *d;
            const unsigned int *sr;

            d  = (unsigned int *)(g_fb + (f->y + j) * g_fb_passo
                                  + (f->x + x0) * 4);
            sr = src + j * f->w + x0;

            if (g_mmx) mmx_copia32(d, sr, ww);
            else for (i = 0; i < ww; i++) d[i] = sr[i];
        }
        if (ww && hh > j0) g_conta_px += ww * (hh - j0);
    } else {
        for (j = 0; j < f->h; j++)
            for (i = 0; i < f->w; i++)
                px(f->x + i, f->y + j, src[j * f->w + i]);
    }

    /* ! DOPO I PIXEL DEL CLIENT, E QUINDI SOPRA: se si disegnasse con la
     * cornice, la copia della zona la cancellerebbe subito. E' il prezzo
     * dichiarato di avere la presa dentro l'area del client. */
    if (f->stile & WIN_ST_RIDIM) presa(f);
}

/* The children of a window, inside `pezzo` (a piece of the parent nothing
 * covers) and inside the parent's client area: the frame is the server's. */
static void disegna_figlie(int idx, const Rett *pezzo, unsigned int prof)
{
    const Finestra *m = &g_fin[idx];
    Rett dentro;
    unsigned int j;

    if (!g_n_figlie || prof >= FIGLIE_PROF) return;
    dentro.x0 = (int)m->x;
    dentro.y0 = (int)m->y;
    dentro.x1 = (int)(m->x + m->w);
    dentro.y1 = (int)(m->y + m->h);
    if (!rett_interseca(&dentro, pezzo)) return;

    for (j = 0; j < g_fin_posti; j++) {
        const Finestra *f = &g_fin[j];
        Rett c;

        if (!f->usata || f->padre != m->id || !(f->stile & WIN_ST_VISIBILE)) continue;
        c.x0 = (int)f->x;
        c.y0 = (int)f->y;
        c.x1 = (int)(f->x + f->w);
        c.y1 = (int)(f->y + f->h);
        if (!rett_interseca(&c, &dentro)) continue;
        clip_rett(&c);
        disegna_finestra((int)j);
        disegna_figlie((int)j, &c, prof + 1);
    }
}

/* Everything inside one dirty rectangle. */
static void componi_rett(const Rett *r)
{
    Rett         pezzi[PEZZI_MAX];
    unsigned int n, k, q, i;

    /* The background: the rectangle minus every window that hides it. */
    pezzi[0] = *r;
    n = 1;
    for (k = 0; k < g_n_ordine && n; k++) {
        Rett o;
        if (finestra_opaca(&g_fin[g_ordine[k]], &o)) n = sottrai(pezzi, n, &o);
    }
    for (i = 0; i < n; i++) {
        clip_rett(&pezzi[i]);
        riempi((unsigned int)pezzi[i].x0, (unsigned int)pezzi[i].y0,
               (unsigned int)(pezzi[i].x1 - pezzi[i].x0),
               (unsigned int)(pezzi[i].y1 - pezzi[i].y0), C_SFONDO);
    }

    /* Each window: what it touches here, minus what the ones above hide. */
    for (k = 0; k < g_n_ordine; k++) {
        int       idx = (int)g_ordine[k];
        Finestra *f = &g_fin[idx];

        if (!f->usata || !(f->stile & WIN_ST_VISIBILE)) continue;
        if (!finestra_rett(f, &pezzi[0]) || !rett_interseca(&pezzi[0], r)) continue;

        n = 1;
        for (q = k + 1; q < g_n_ordine && n; q++) {
            Rett o;
            if (finestra_opaca(&g_fin[g_ordine[q]], &o)) n = sottrai(pezzi, n, &o);
        }
        for (i = 0; i < n; i++) {
            clip_rett(&pezzi[i]);
            disegna_finestra(idx);
            disegna_figlie(idx, &pezzi[i], 0);
        }
    }

    clip_rett(r);

    /* Il contorno di un ridimensionamento in corso, sopra tutte le finestre. */
    if (g_ridim >= 0 && g_fin[g_ridim].usata) {
        const Finestra *f = &g_fin[g_ridim];
        int alta = (f->stile & WIN_ST_TITOLO) ? BARRA_H : 0;

        contorno((unsigned int)(g_rx - BORDO), (unsigned int)(g_ry - BORDO - alta),
                 g_rw + BORDO * 2, g_rh + BORDO * 2 + (unsigned int)alta);
    }

    /* The outline of a drag with `-contorno`, over everything too. */
    if (g_trascino >= 0 && g_tr_contorno && g_fin[g_trascino].usata) {
        const Finestra *f = &g_fin[g_trascino];
        unsigned int alta = (f->stile & WIN_ST_TITOLO) ? BARRA_H : 0;

        contorno((unsigned int)(g_tr_x - BORDO),
                 (unsigned int)(g_tr_y - BORDO - (int)alta),
                 f->w + BORDO * 2, f->h + BORDO * 2 + alta);
    }

    /* ! THE POINTER, BLENDED BY THE USER'S MODULE (voce 139). Until 0.021 an
     * 8x12 arrow drawn here by hand. ex_cursor_compose() clips to the
     * framebuffer it is given, so it gets the clip rectangle as a small
     * framebuffer of its own: the same clipping px() applies, and it reads
     * the pixels under it from the shadow (RAM), never from the screen. */
    {
        unsigned int bpp = g_fb_bit >> 3;
        unsigned int cx = 0, cy = 0, cw = g_fb_w, ch = g_fb_h;
        ex_fb_t fb;

        if (g_clip_w != 0) {
            cx = g_clip_x; cy = g_clip_y; cw = g_clip_w; ch = g_clip_h;
            if (cx >= g_fb_w || cy >= g_fb_h) cw = ch = 0;
            else {
                if (cx + cw > g_fb_w) cw = g_fb_w - cx;
                if (cy + ch > g_fb_h) ch = g_fb_h - cy;
            }
        }
        if (cw && ch && !g_punt_nascosto) {
            fb.base   = g_fb + cy * g_fb_passo + cx * bpp;
            fb.pitch  = g_fb_passo;
            fb.width  = cw;
            fb.height = ch;
            fb.fmt    = g_fb_bit == 32 ? EX_FB_XRGB8888 :
                        g_fb_bit == 24 ? EX_FB_RGB888 : EX_FB_RGB565;
            ex_cursor_compose(&fb, g_px - (int)cx, g_py - (int)cy,
                              (ex_cursor_shape_t)g_punt_forma, (uint16_t)g_punt_fot);
        }
    }
}

/* =============================================================================
 * mostra — one composed rectangle, from the shadow to the screen
 * (29 September 2026, @GRAFICA-FLUIDA)
 *
 * ! COMPOSING ON THE SCREEN SHOWS THE STEPS. Inside one dirty rectangle the
 * background goes first, then each window, then the outline, then the
 * pointer: every pixel is written once (the regions of 22 September), but
 * the POINTER is drawn over a window that has just been drawn under it, so
 * for the time of a window copy it is not there. Moving the mouse over a big
 * window made it blink. Composing in RAM first and copying the result shows
 * only finished rectangles.
 *
 * ! IT IS X's SHADOW FRAMEBUFFER (shadowfb), and the price is the one X pays:
 * one more copy, RAM to screen. On the Acer writing the screen is as fast as
 * writing RAM (375 MB/s, @GRAFICA-SCATTI) and READING it is slow — and this
 * copy never reads the screen. The shadow is also what a future move by
 * copy (ACC_MSG_COPIA, or the CPU) would read from, instead of the 77 MB/s
 * of the framebuffer.
 * ============================================================================= */
static void mostra(const Rett *r)
{
    int x0 = r->x0 < 0 ? 0 : r->x0, y0 = r->y0 < 0 ? 0 : r->y0;
    int x1 = r->x1 > (int)g_fb_w ? (int)g_fb_w : r->x1;
    int y1 = r->y1 > (int)g_fb_h ? (int)g_fb_h : r->y1;
    unsigned int bpp = g_fb_bit >> 3;
    int j;

    if (!g_ombra || x1 <= x0 || y1 <= y0) return;

    for (j = y0; j < y1; j++) {
        unsigned int off = (unsigned int)j * g_fb_passo + (unsigned int)x0 * bpp;

        if (g_fb_bit == 32 && g_mmx)
            mmx_copia32((unsigned int *)(g_schermo + off),
                        (const unsigned int *)(g_fb + off), (unsigned int)(x1 - x0));
        else
            memcpy(g_schermo + off, g_fb + off, (unsigned int)(x1 - x0) * bpp);
    }
}

static void componi(void);
static int  fuoco_per_tasti(void);
static void segui_madri(void);
static unsigned int g_visibile;

/* =============================================================================
 * foto — the picture for /bin/cattura: see WIN_MSG_FOTO in win_proto.h.
 * ! IT READS g_fb, so the pointer is in the picture, as the user sees it.
 * ============================================================================= */
static void foto(unsigned int pid, const WinFoto *q)
{
    WinFotata r;
    Rett      a;
    ShmZona   z;
    char      nome[16];
    unsigned int *d;
    unsigned int  bpp = g_fb_bit >> 3, w, h, x, y;

    r.esito = 0;
    r.w = g_fb_w;
    r.h = g_fb_h;
    r.nascosta = !g_visibile;
    if (q->passo == 0) { (void)ipc_send(pid, WIN_MSG_FOTATA, &r, sizeof(r)); return; }

    /* ! WITHOUT THE SHADOW g_fb IS THE SCREEN, and with the text console up
     * that is not ours to read. */
    r.esito = -1;
    if (!g_visibile && !g_ombra) goto fine;

    a.x0 = 0; a.y0 = 0; a.x1 = (int)g_fb_w; a.y1 = (int)g_fb_h;
    if (q->flag & WIN_FOTO_FUOCO) {
        int i = fuoco_per_tasti();
        Rett f;

        if (i < 0 || !finestra_rett(&g_fin[i], &f)) goto fine;
        if (f.x0 > a.x0) a.x0 = f.x0;
        if (f.y0 > a.y0) a.y0 = f.y0;
        if (f.x1 < a.x1) a.x1 = f.x1;
        if (f.y1 < a.y1) a.y1 = f.y1;
        if (a.x1 <= a.x0 || a.y1 <= a.y0) goto fine;
    }
    w = (unsigned int)(a.x1 - a.x0);
    h = (unsigned int)(a.y1 - a.y0);

    win_nome_foto(nome, sizeof(nome), pid);
    memset(&z, 0, sizeof(z));
    memcpy(z.nome, nome, sizeof(z.nome));
    if (shm_apri(&z) != 0) goto fine;

    /* ! THE ZONE IS THE CLIENT'S: its true size decides, not what it says */
    if (z.byte / 4u / w >= h) {
        if (g_sporco && g_visibile) componi();

        d = (unsigned int *)(unsigned long)z.virt;
        for (y = 0; y < h; y++) {
            const unsigned char *p = g_fb + ((unsigned int)a.y0 + y) * g_fb_passo +
                                     (unsigned int)a.x0 * bpp;

            for (x = 0; x < w; x++, p += bpp) {
                unsigned int c;

                if (g_fb_bit == 32) {
                    c = *(const unsigned int *)p;
                } else if (g_fb_bit == 24) {
                    c = (unsigned int)p[0] | ((unsigned int)p[1] << 8) |
                        ((unsigned int)p[2] << 16);
                } else {    /* 16 bit, 5-6-5 */
                    unsigned int v = *(const unsigned short *)p;

                    c = ((v & 0xF800u) << 8) | ((v & 0x07E0u) << 5) | ((v & 0x001Fu) << 3);
                }
                *d++ = c | 0xFF000000u;
            }
        }
        r.esito = 0;
        r.w = w;
        r.h = h;
    }
    (void)shm_chiudi((void *)(unsigned long)z.virt);    /* the address, not &z */

fine:
    (void)ipc_send(pid, WIN_MSG_FOTATA, &r, sizeof(r));
}

/* =============================================================================
 * The clipboard of the desktop: see WIN_MSG_APPUNTI_METTI in win_proto.h.
 * ============================================================================= */
static char        *g_app;          /* malloc'd, g_app_n bytes */
static unsigned int g_app_n;
static unsigned int g_app_giro;

#define APP_DENTRO_MAX  (IPC_MSG_MAX_DATA - (unsigned int)sizeof(WinAppunti))
#define ZONA_VIA(z)     ((void)shm_chiudi((void *)(unsigned long)(z).virt))

/* The zone is named after the process (getpid() of the client), the message
 * comes from the thread that sent it: any thread of Gecko may copy. */
static unsigned int app_capo(unsigned int pid)
{
    int capo = proc_gruppo((int)pid);

    return capo > 0 ? (unsigned int)capo : pid;
}

static void appunti_rispondi(unsigned int pid, int esito, unsigned int flag)
{
    unsigned char m[IPC_MSG_MAX_DATA];
    WinAppunti    r;
    unsigned int  l = sizeof(r);

    memset(&r, 0, sizeof(r));
    r.esito = esito;
    r.n     = g_app_n;
    r.giro  = g_app_giro;
    if ((flag & WIN_APPUNTI_DENTRO) && g_app_n <= APP_DENTRO_MAX) {
        r.flag = WIN_APPUNTI_DENTRO;
        if (g_app_n) memcpy(m + sizeof(r), g_app, g_app_n);
        l += g_app_n;
    }
    memcpy(m, &r, sizeof(r));
    (void)ipc_send(pid, WIN_MSG_APPUNTI_DATI, m, l);
}

static void appunti_metti(unsigned int pid, const unsigned char *buf, unsigned int len)
{
    WinAppunti   q;
    ShmZona      z;
    const char  *da = (const char *)buf + sizeof(q);
    char        *nuovo = 0;
    int          zona = 0;

    memcpy(&q, buf, sizeof(q));
    if (q.flag & WIN_APPUNTI_ZONA) {
        memset(&z, 0, sizeof(z));
        win_nome_appunti(z.nome, sizeof(z.nome), app_capo(pid));
        if (shm_apri(&z) != 0) { appunti_rispondi(pid, -1, 0); return; }
        zona = 1;
        /* the zone is the client's: its true size decides */
        if (q.n > z.byte) { ZONA_VIA(z); appunti_rispondi(pid, -1, 0); return; }
        da = (const char *)(unsigned long)z.virt;
    } else if (q.n > len - sizeof(q)) {
        appunti_rispondi(pid, -1, 0);
        return;
    }

    if (q.n && !(nuovo = (char *)malloc(q.n))) {
        if (zona) ZONA_VIA(z);
        appunti_rispondi(pid, -1, 0);   /* the old text stays */
        return;
    }
    if (q.n) memcpy(nuovo, da, q.n);
    if (zona) ZONA_VIA(z);

    free(g_app);
    g_app   = nuovo;
    g_app_n = q.n;
    g_app_giro++;
    appunti_rispondi(pid, 0, 0);
}

static void appunti_chiedi(unsigned int pid, const WinAppunti *q)
{
    ShmZona z;

    if (q->passo == 0) { appunti_rispondi(pid, 0, WIN_APPUNTI_DENTRO); return; }

    memset(&z, 0, sizeof(z));
    win_nome_appunti(z.nome, sizeof(z.nome), app_capo(pid));
    if (shm_apri(&z) != 0) { appunti_rispondi(pid, -1, 0); return; }
    if (z.byte < g_app_n) { ZONA_VIA(z); appunti_rispondi(pid, -2, 0); return; }
    if (g_app_n) memcpy((void *)(unsigned long)z.virt, g_app, g_app_n);
    ZONA_VIA(z);
    appunti_rispondi(pid, 0, 0);
}

/* Every dirty rectangle, then the list is empty again. */
static void componi(void)
{
    unsigned int i;

    segui_madri();
    if (g_sp_tutto) {
        Rett r;

        r.x0 = 0; r.y0 = 0; r.x1 = (int)g_fb_w; r.y1 = (int)g_fb_h;
        componi_rett(&r);
        mostra(&r);
        acc_mostra(&r);
    } else {
        Rett u = { 0, 0, 0, 0 };

        for (i = 0; i < g_n_sp; i++) {
            componi_rett(&g_sp[i]);
            mostra(&g_sp[i]);
            if (i == 0) u = g_sp[i];
            else {
                if (g_sp[i].x0 < u.x0) u.x0 = g_sp[i].x0;
                if (g_sp[i].y0 < u.y0) u.y0 = g_sp[i].y0;
                if (g_sp[i].x1 > u.x1) u.x1 = g_sp[i].x1;
                if (g_sp[i].y1 > u.y1) u.y1 = g_sp[i].y1;
            }
        }
        if (g_n_sp) acc_mostra(&u);
    }

    /* ! IL RITAGLIO SI RIMETTE A «TUTTO» SUBITO DOPO, e non e' una
     * cortesia: qualunque cosa disegni fuori da componi() troverebbe
     * altrimenti un ritaglio lasciato li' dall'ultimo rettangolo, e
     * sparirebbe. */
    clip_tutto();
    g_sporco = 0;
    g_sp_tutto = 0;
    g_n_sp = 0;
    g_conta_fot++;
}

/* -----------------------------------------------------------------------------
 * Le finestre
 * --------------------------------------------------------------------------- */
/* =============================================================================
 * ! UNA FINESTRA E' DEL PROCESSO, NON DEL FILO (2 ottobre 2026, Exilla).
 *
 * Il server riconosce il padrone dal pid del mittente, e per il kernel ogni
 * filo ha il suo. Un programma a un filo solo non se ne accorge; Firefox si':
 * la finestra la crea il filo principale, ma i pixel li consegna il filo che
 * compone (WebRender), e il suo WIN_MSG_AGGIORNA veniva buttato come se fosse
 * di un estraneo. Vale chi sta nello stesso GRUPPO del creatore (proc_gruppo,
 * il capogruppo di un pid). Gli eventi vanno sempre a chi l'ha creata.
 * ============================================================================= */
static int suo(unsigned int padrone, unsigned int mittente)
{
    int a, b;

    if (padrone == mittente) return 1;
    a = proc_gruppo((int)padrone);
    b = proc_gruppo((int)mittente);
    return a > 0 && a == b;
}

static int trova_id(unsigned int id)
{
    int i;
    for (i = 0; i < (int)g_fin_posti; i++)
        if (g_fin[i].usata && g_fin[i].id == id) return i;
    return -1;
}

/* the top-level window a child belongs to; itself for a top-level */
static int radice(int idx)
{
    int k;

    for (k = 0; idx >= 0 && g_fin[idx].padre && k <= FIGLIE_PROF; k++)
        idx = trova_id(g_fin[idx].padre);
    return idx;
}

/* every child at its parent's place on the screen, parents first */
static void segui_madri(void)
{
    unsigned int giro, i;

    if (!g_n_figlie) return;
    for (giro = 0; giro <= FIGLIE_PROF; giro++) {
        unsigned int cambiate = 0;

        for (i = 0; i < g_fin_posti; i++) {
            Finestra *f = &g_fin[i];
            int m;

            if (!f->usata || !f->padre) continue;
            m = trova_id(f->padre);
            if (m < 0) continue;
            if (f->x != g_fin[m].x + f->rx || f->y != g_fin[m].y + f->ry) {
                f->x = g_fin[m].x + f->rx;
                f->y = g_fin[m].y + f->ry;
                cambiate++;
            }
        }
        if (!cambiate) break;
    }
}

/* =============================================================================
 * IL FUOCO NON E' L'ORDINE DI DISEGNO — corretto il 17 agosto 2026
 *
 * Fino a oggi il tasto andava a `g_ordine[g_n_ordine - 1]`, cioe' alla
 * finestra disegnata per ultima, con il commento «la finestra in cima, che e'
 * il fuoco». Era vero finche' l'ordine di disegno dipendeva solo da chi si era
 * portato davanti.
 *
 * Ha smesso di esserlo il 14 agosto, con WIN_ST_SOPRA: in_cima() rimette in
 * fondo all'ordine — cioe' in cima allo schermo — tutte le finestre «sopra»,
 * qualunque cosa sia appena salita. E la barra delle applicazioni e' «sopra».
 *
 * ! QUINDI DA QUEL GIORNO LA BARRA SI PRENDEVA OGNI TASTO, e nessuna finestra
 * poteva riceverne uno finche' il program manager era acceso. L'editor
 * sembrava sordo: non arrivava niente, ne' le lettere ne' Ctrl+S. Il difetto
 * non era nell'editor ne' in WIN_ST_SOPRA — era in questa funzione, che
 * decideva DUE cose mentre il suo nome ne prometteva una.
 *
 * Adesso il fuoco e' una variabile sua. Chi sale prende il fuoco; le finestre
 * «sopra» e lo sfondo restano dove devono stare a schermo senza portarselo
 * via, e lo prendono solo se ci si clicca dentro davvero.
 * ============================================================================= */


/* Chi puo' tenere il fuoco per conto suo, cioe' senza esserci stato messo da
 * un clic: non lo sfondo (non e' una finestra con cui si parla) e non la barra
 * (c'e' sempre, e vincerebbe sempre). */
static int prende_fuoco_da_solo(int idx)
{
    /* ! NOT A MINIMIZED ONE EITHER: the keys would go to a window nobody
     * can see — the same «editor gone mute» as a focus left on a slot that
     * no longer exists. */
    return !(g_fin[idx].stile & (WIN_ST_SFONDO | WIN_ST_SOPRA | WIN_ST_NO_FUOCO)) &&
           (g_fin[idx].stile & WIN_ST_VISIBILE);
}

/* Il fuoco quando quello di prima se n'e' andato: la finestra normale piu' in
 * alto. Se non ce n'e' nessuna, nessun fuoco — meglio di uno a caso. */
static void riordina_sopra(void);
static int  intera_in_cima(void);

static void fuoco_ricalcola(void)
{
    int k;

    g_fuoco = -1;
    for (k = (int)g_n_ordine - 1; k >= 0; k--) {
        int idx = (int)g_ordine[k];
        if (g_fin[idx].usata && prende_fuoco_da_solo(idx)) {
            g_fuoco = idx;
            /* back to a full-screen one, or to one of its windows */
            if (intera_in_cima() >= 0) { riordina_sopra(); sporca_tutto(); }
            return;
        }
    }
}

/* La finestra modale di un processo, se ne ha una aperta, o -1.
 *
 * ! SI CERCA DALLA CIMA, cosi' con due dialoghi annidati — «salva?» che apre
 * «sovrascrivo?» — risponde l'ultimo aperto, che e' quello che sta chiedendo.
 *
 * ! E LA RICERCA E' PER PROCESSO E NON PER FINESTRA PADRE, perche' il server
 * non sa niente di parentele: dal suo punto di vista un'applicazione e' un
 * pid con delle finestre. Legare il blocco alla parentela vorrebbe dire
 * portare l'albero delle finestre dentro il protocollo per usarlo qui, e qui
 * soltanto. */
static int modale_di(unsigned int pid)
{
    int k;

    for (k = (int)g_n_ordine - 1; k >= 0; k--) {
        int idx = (int)g_ordine[k];

        if (g_fin[idx].usata && (g_fin[idx].stile & WIN_ST_MODALE) &&
            g_fin[idx].pid == pid)
            return idx;
    }
    return -1;
}

/* =============================================================================
 * The "above" windows above the others, and a full-screen window above those
 * (wserver 0.020, voce 121): the taskbar and the clock go under it. What was
 * opened after it went full screen - its menus, a dialog, the screen saver -
 * stays above it. It goes back under the taskbar only when the focus goes to
 * an older window of another program (Alt+Tab, a click on the taskbar).
 * ============================================================================= */
static int sopra_l_intera(unsigned int k, int intera)
{
    return intera >= 0 && (int)k != intera && g_fin[k].id > g_fin[intera].sopra_da;
}

/* The full-screen window that keeps the top, or -1: the highest one in the
 * stack, if the focus is on it, on a window opened after it, or on a window
 * of its own program. */
static int intera_in_cima(void)
{
    int k;

    for (k = (int)g_n_ordine - 1; k >= 0; k--) {
        int idx = (int)g_ordine[k];
        const Finestra *f = &g_fin[idx];

        if (!f->usata || f->telaio != WIN_TELAIO_SCHERMO || !(f->stile & WIN_ST_VISIBILE)) continue;
        if (g_fuoco < 0 || g_fuoco == idx || !g_fin[g_fuoco].usata) return idx;
        if (g_fin[g_fuoco].id > f->sopra_da || g_fin[g_fuoco].pid == f->pid) return idx;
        return -1;
    }
    return -1;
}

static void riordina_sopra(void)
{
    unsigned int q, alto = 0;
    unsigned int *tmp = g_ordine_tmp;
    int intera = intera_in_cima();
    static int intera_prima = -1;

    /* the taskbar goes under it or comes back: all of the screen changes */
    if (intera != intera_prima) { intera_prima = intera; sporca_tutto(); }

    for (q = 0; q < g_n_ordine; q++)
        if (!(g_fin[g_ordine[q]].stile & WIN_ST_SOPRA) && (int)g_ordine[q] != intera &&
            !sopra_l_intera(g_ordine[q], intera))
            tmp[alto++] = g_ordine[q];
    for (q = 0; q < g_n_ordine; q++)
        if ((g_fin[g_ordine[q]].stile & WIN_ST_SOPRA) && !sopra_l_intera(g_ordine[q], intera))
            tmp[alto++] = g_ordine[q];
    for (q = 0; q < g_n_ordine; q++)
        if ((int)g_ordine[q] == intera) tmp[alto++] = g_ordine[q];
    for (q = 0; q < g_n_ordine; q++)
        if (sopra_l_intera(g_ordine[q], intera)) tmp[alto++] = g_ordine[q];
    for (q = 0; q < g_n_ordine; q++) g_ordine[q] = tmp[q];
}

static void in_cima(int idx)
{
    unsigned int k, j = 0;

    /* ! IL FUOCO SI DA' QUI, PRIMA DEL RIORDINO, e non si legge dall'ordine
     * dopo: e' proprio il riordino a mentire. Chi si porta davanti prende i
     * tasti anche se poi lo schermo lo disegna sotto alla barra. */
    if (g_fin[idx].usata && !(g_fin[idx].stile & (WIN_ST_SFONDO | WIN_ST_NO_FUOCO))) g_fuoco = idx;

    /* =====================================================================
     * ! UNA FINESTRA «SOPRA» GIA' IN PILA NON SI RIALZA, E FRA LORO L'ORDINE
     * LO DECIDE CHI E' NATO PRIMA.
     *
     * Segnalato cosi': «data e ora nella barra spariscono appena faccio
     * clic». Non sparivano: finivano SOTTO. La barra delle applicazioni e
     * l'orologio sono tutt'e due WIN_ST_SOPRA e si sovrappongono per
     * disegno — l'angolo destro della barra E' dell'orologio, che e' un
     * processo a parte. Al primo clic sulla barra questa funzione la portava
     * davanti, e siccome il riordino qui sotto tiene l'ordine RELATIVO fra le
     * «sopra», da quel momento la barra copriva l'orologio per sempre.
     *
     *     ordine: 0 1 2      l'orologio (2) sopra la barra (1)
     *     ordine: 0 2 1      dopo un clic sulla barra
     *
     * ! E IL FUOCO SI DA' LO STESSO, sopra: chi clicca la barra deve poterci
     * scrivere. Quello che non deve cambiare e' CHI COPRE CHI.
     *
     * Una finestra «sopra» NUOVA passa di qui e viene aggiunta normalmente —
     * e' cosi' che il menu di avvio nasce davanti alla barra. La regola vale
     * solo per chi in pila c'e' gia'.
     * ===================================================================== */
    if (g_fin[idx].stile & WIN_ST_SOPRA) {
        for (k = 0; k < g_n_ordine; k++)
            if (g_ordine[k] == (unsigned int)idx) return;
    }

    for (k = 0; k < g_n_ordine; k++)
        if (g_ordine[k] != (unsigned int)idx) g_ordine[j++] = g_ordine[k];

    /* ! LO SFONDO NON SALE MAI. E' cio' che lo rende uno sfondo invece di una
     * finestra come le altre, ed e' anche il motivo per cui un'immagine di
     * scrivania non ha bisogno di un meccanismo suo. */
    if (g_fin[idx].stile & WIN_ST_SFONDO) {
        for (k = j; k > 0; k--) g_ordine[k] = g_ordine[k - 1];
        g_ordine[0] = (unsigned int)idx;
    } else {
        g_ordine[j] = (unsigned int)idx;
    }
    g_n_ordine = j + 1;

    /* ! E QUELLE «SOPRA» RESTANO SOPRA, anche a chi e' appena salito. Senza,
     * la barra delle applicazioni finirebbe coperta dalla prima finestra che
     * si porta davanti — e con una finestra a schermo intero non ci sarebbe
     * piu' modo di arrivare al menu. */
    riordina_sopra();
}

/* Chi c'e' sotto il puntatore, dalla cima al fondo. -1 = nessuno.
 * `dove`: 0 = area del client, 1 = barra del titolo, 2 = pulsante chiudi,
 * 3 = presa, 4 = pulsante riduci, 5 = pulsante «a tutto schermo»,
 * 10 + LATO_* = the band of a side or a corner (0.023). */
static unsigned int fascia_lati(const Finestra *f, int x, int y);

static int sotto(int x, int y, unsigned int *dove)
{
    int k;

    for (k = (int)g_n_ordine - 1; k >= 0; k--) {
        Finestra *f = &g_fin[g_ordine[k]];
        int by, bh;

        if (!f->usata || !(f->stile & WIN_ST_VISIBILE)) continue;

        if (x >= (int)f->x && x < (int)(f->x + f->w) &&
            y >= (int)f->y && y < (int)(f->y + f->h)) {
            *dove = 0;

            /* ! LA PRESA VINCE SUL CLIENT, e per questo la finestra deve
             * averla chiesta: un angolo dell'area che non consegna piu' i clic
             * a chi ci ha messo un pulsante sarebbe un difetto, se non fosse
             * stata l'applicazione stessa a domandarlo. */
            if ((f->stile & WIN_ST_RIDIM) &&
                x >= (int)(f->x + f->w - PRESA) &&
                y >= (int)(f->y + f->h - PRESA)) *dove = 3;

            return (int)g_ordine[k];
        }

        if (!(f->stile & WIN_ST_TITOLO)) goto fascia;

        by = (int)f->y - BARRA_H;
        bh = BARRA_H;
        if (x >= (int)f->x && x < (int)(f->x + f->w) && y >= by && y < by + bh) {
            *dove = 1;
            if ((f->stile & WIN_ST_CHIUDI) &&
                x >= (int)(f->x + f->w - BARRA_H)) *dove = 2;
            else if (puo_ingrandirsi(f) &&
                     x >= (int)(f->x + f->w - 2 * BARRA_H)) *dove = 5;
            else if (puo_ridursi(f) &&
                     x >= (int)(f->x + f->w - (puo_ingrandirsi(f) ? 3 : 2) * BARRA_H)) *dove = 4;
            return (int)g_ordine[k];
        }
fascia:
        /* ! THE BAND IS CHECKED WINDOW BY WINDOW, from the top: a window
         * above keeps its own client even where the band of one below
         * reaches, and the band of a window above wins over what is below. */
        {
            unsigned int l = fascia_lati(f, x, y);

            if (l) { *dove = 10 + l; return (int)g_ordine[k]; }
        }
    }
    return -1;
}

/* Which sides the point takes: the border pixels and FASCIA beyond them, for
 * a resizable window that is not full screen. 0 = none. Client and title bar
 * are taken before this, so inside the frame only the border is left. */
static unsigned int fascia_lati(const Finestra *f, int x, int y)
{
    Rett r;
    unsigned int l = 0;

    if (!(f->stile & WIN_ST_RIDIM) || f->massima || !finestra_rett(f, &r)) return 0;
    if (x < r.x0 - FASCIA || x >= r.x1 + FASCIA ||
        y < r.y0 - FASCIA || y >= r.y1 + FASCIA) return 0;
    if (x < r.x0 + ANGOLO) l |= LATO_S;
    else if (x >= r.x1 - ANGOLO) l |= LATO_D;
    if (y < r.y0 + ANGOLO) l |= LATO_A;
    else if (y >= r.y1 - ANGOLO) l |= LATO_B;
    return l;
}

/* The sides a hit moves: the grip is the bottom-right corner. */
static unsigned int lati_di(unsigned int dove)
{
    if (dove == 3) return LATO_D | LATO_B;
    return dove >= 10 ? dove - 10 : 0;
}

/* The crystal arrow of those sides. */
static unsigned int forma_lati(unsigned int l)
{
    int o = (l & (LATO_S | LATO_D)) != 0, v = (l & (LATO_A | LATO_B)) != 0;

    if (o && v)
        return (((l & LATO_S) && (l & LATO_A)) || ((l & LATO_D) && (l & LATO_B)))
               ? EX_CUR_SIZE_NWSE : EX_CUR_SIZE_NESW;
    return o ? EX_CUR_SIZE_WE : EX_CUR_SIZE_NS;
}

/* =============================================================================
 * punt_aggiorna - which shape the pointer has here, and the hourglass's turn
 * (wserver 0.022, voce 139). Called at every loop: sotto() walks the windows
 * from the top, a few comparisons each. A drag keeps the arrow, a resize the
 * diagonal; over a client area the window's zones or its own shape, the grip
 * its diagonal, the frame and the desktop the arrow - and where that is the
 * arrow, "busy" (WIN_MSG_PUNTATORE id 0) if someone said it. A change
 * dirties the old box and the new one.
 * ============================================================================= */
static void punt_aggiorna(unsigned int ora)
{
    unsigned int forma = EX_CUR_ARROW, dove = 0;
    const ex_cursor_def_t *d;

    if (g_ridim >= 0) forma = forma_lati(g_rlati);
    else if (g_trascino < 0) {
        int idx = sotto(g_px, g_py, &dove);

        if (idx >= 0 && dove == 0) {
            const Finestra *f = &g_fin[idx];
            int cx = g_px - (int)f->x, cy = g_py - (int)f->y;
            unsigned int z;

            forma = f->puntatore;
            for (z = 0; z < f->pzone_n; z++) {      /* the last one wins */
                const WinPuntZona *q = &f->pzone[z];

                if (cx >= q->x && cy >= q->y &&
                    cx < q->x + (int)q->w && cy < q->y + (int)q->h) forma = q->forma;
            }
        }
        else if (idx >= 0 && lati_di(dove)) forma = forma_lati(lati_di(dove));
    }
    /* (0.026) the screensaver: no pointer over it. The box stays the
     * arrow's, so the dirty rectangles cover what was there. */
    {
        int via = forma == WIN_PUNT_NESSUNO && g_ridim < 0 && g_trascino < 0;

        if (via != g_punt_nascosto) { g_punt_nascosto = via; sporca_puntatore(g_px, g_py); }
    }
    if (forma >= EX_CUR_COUNT) forma = EX_CUR_ARROW;
    /* "busy" is the screen's arrow: a window's own shape (the hourglass over
     * attesa's box, a text area) still shows over it */
    if (g_occupato_pid && forma == EX_CUR_ARROW && g_trascino < 0) forma = g_occupato_forma;
    if (forma != g_punt_forma) {
        sporca_puntatore(g_px, g_py);           /* the old shape away */
        g_punt_forma = forma;
        g_punt_dal = ora;
        g_punt_fot = 0;
        sporca_puntatore(g_px, g_py);           /* and the new one */
        return;
    }
    d = &ex_cursor_tab[g_punt_forma];
    if (d->nframes > 1) {
        unsigned int f = ex_cursor_frame_at((ex_cursor_shape_t)g_punt_forma, g_punt_dal, ora);

        if (f != g_punt_fot) { g_punt_fot = f; sporca_puntatore(g_px, g_py); }
    }
}

/* =============================================================================
 * ! IL SERVER NON ASPETTA NESSUN CLIENT (wserver 0.010, 3 ottobre 2026).
 *
 * Gli eventi si mandavano con un ipc_send che, a casella piena, riprova per
 * dieci secondi: i movimenti senza attesa, ma il clic, il rilascio e i tasti
 * si'. Una casella e' profonda quattro messaggi, e un client occupato a
 * lungo — Firefox mentre si avvia — la lasciava piena: al primo clic il
 * server restava fermo ad aspettarlo, e con lui lo schermo intero, puntatore
 * compreso. E' la regola di ogni server a finestre: un client lento rallenta
 * se stesso, non gli altri.
 *
 * Ora ogni evento parte SENZA ATTESA; se la casella e' piena va nella coda
 * della finestra, in ordine, e svuota_code() la riprova a ogni giro del ciclo.
 * Un movimento in coda si sostituisce col nuovo (conta l'ultima posizione),
 * una rotella si somma. Se la coda e' piena l'evento si perde e lo si conta.
 * ============================================================================= */
static unsigned int g_eventi_persi = 0;

static int prova_evento(const Finestra *f, const WinEvento *e)
{
    return ipc_send(f->pid, WIN_MSG_EVENTO | IPC_SENZA_ATTESA, e, sizeof(*e)) == 0;
}

static void metti_evento(Finestra *f, const WinEvento *e)
{
    if (f->n_coda == 0 && prova_evento(f, e)) return;

    if (f->n_coda > 0) {
        WinEvento *u = &f->coda[f->n_coda - 1];
        if (u->tipo == e->tipo && e->tipo == WIN_EV_MOUSE_MOSSO) { *u = *e; return; }
        if (u->tipo == e->tipo && e->tipo == WIN_EV_ROTELLA) {
            u->tasto = (unsigned int)((int)u->tasto + (int)e->tasto);
            return;
        }
    }
    if (f->n_coda >= f->coda_posti) {
        unsigned int posti = f->coda_posti ? f->coda_posti * 2u : CODA_INIZIO;
        WinEvento   *nuova = (WinEvento *)realloc(f->coda, posti * sizeof(WinEvento));

        /* ! THE ONLY LIMIT IS THE MEMORY: an event is lost only if there is
         * no room left to keep it. */
        if (!nuova) {
            if (g_eventi_persi++ == 0 || g_verboso)
                log_seriale("wserver: niente memoria per la coda eventi, un evento perso");
            return;
        }
        f->coda = nuova;
        f->coda_posti = posti;
    }
    f->coda[f->n_coda++] = *e;
}

static void dire_misura(Finestra *f);
static void dire_posta(Finestra *f);

static void svuota_code(void)
{
    int i;

    for (i = 0; i < (int)g_fin_posti; i++) {
        Finestra    *f = &g_fin[i];
        unsigned int fatti = 0;

        if (!f->usata) continue;
        if (f->da_misurare) dire_misura(f);
        if (f->da_postare) dire_posta(f);
        if (f->n_coda == 0) continue;
        while (fatti < f->n_coda && prova_evento(f, &f->coda[fatti])) fatti++;
        if (fatti) {
            unsigned int k;
            for (k = fatti; k < f->n_coda; k++) f->coda[k - fatti] = f->coda[k];
            f->n_coda -= fatti;
        }
    }
}

static void manda_evento(Finestra *f, unsigned int tipo,
                         int x, int y, unsigned int bottoni, unsigned int tasto)
{
    WinEvento e;

    e.id      = f->id;
    e.tipo    = tipo;
    e.x       = (unsigned int)(x - (int)f->x);
    e.y       = (unsigned int)(y - (int)f->y);
    e.bottoni = bottoni;
    e.tasto   = tasto;

    /* ! L'ORA SI PRENDE QUI, DOVE L'EVENTO NASCE. Prenderla dove viene letto
     * misurerebbe anche il tempo che il client ha passato a fare altro: vedi
     * il commento su WinEvento in win_proto.h. */
    e.tempo   = uptime_ms();

    /* ! SE IL CLIENT NON RACCOGLIE, NON SI INSISTE — ma per i MOVIMENTI va
     * detto al kernel (28 settembre 2026). Questo commento diceva che su una
     * casella piena ipc_send fallisce: non e' vero, RIPROVA per dieci
     * secondi. Col mouse veloce dentro Pennello la sua casella si riempiva
     * di movimenti e il server restava fermo qui — puntatore immobile,
     * schermo congelato, «blocca tutto» (tools/prova_pennello_veloce.sh).
     * Un movimento perso lo rimpiazza il prossimo: va SENZA ATTESA. Il clic,
     * il rilascio, un tasto non si ripetono: quelli aspettano il loro posto. */
    metti_evento(f, &e);
}

/* La rotella: alla finestra sotto il puntatore, sull'area del client. Uno
 * scatto perso vale come un movimento perso (va SENZA ATTESA: vedi sopra),
 * e una finestra che un suo dialogo modale blocca non scorre — come non
 * riceve i clic. */
static void rotella(int dz)
{
    unsigned int dove = 0;
    int idx, md;

    if (dz == 0) return;
    idx = sotto(g_px, g_py, &dove);
    if (idx < 0 || dove != 0) return;
    md = modale_di(g_fin[idx].pid);
    if (md >= 0 && md != idx) return;
    manda_evento(&g_fin[idx], WIN_EV_ROTELLA, g_px, g_py, g_bottoni,
                 (unsigned int)dz);
}

/* -----------------------------------------------------------------------------
 * Il mouse
 *
 * ! SI CERCA PRIMA IL SERVIZIO DEDICATO, POI IL PS/2, ed e' la regola gia'
 * scritta in kbd_proto.h: se c'e' un driver che fa SOLO il mouse vuol dire che
 * qualcuno l'ha avviato apposta. Cosi' lo stesso server funziona con PS/2,
 * seriale, UHCI e xHCI senza sapere quale sia.
 * --------------------------------------------------------------------------- */
/* -----------------------------------------------------------------------------
 * La tastiera
 *
 * ! NON SI RIFANNO LE MAPPE: IL SERVIZIO 'kbd' CONSEGNA GIA' TRADOTTO. In modo
 * raw un KBD_MSG_KEY porta il carattere nei bit 0..15, i tasti speciali da
 * 0x100 in su e i modificatori nei bit 16..18 — passati per la disposizione
 * scelta con `keymap`, che si cambia a caldo. Un server che leggesse scancode
 * grezzi si porterebbe dietro una seconda copia di keymaps.h, e le due
 * divergerebbero. E' la stessa regola del driver USB, applicata dall'altro
 * lato: li' si MANDANO scancode a chi serve 'kbd', qui si CONSUMA cio' che
 * 'kbd' ha gia' tradotto.
 *
 * ! IL MODO RAW E' PER CONSOLE, NON GLOBALE, ed e' cio' che rende la cosa
 * possibile: mettere in raw la propria console non tocca quella dove gira la
 * shell, che continua a ricevere righe intere con l'eco.
 *
 * ! MA PRENDERE LA TASTIERA E' UNA DECISIONE CHE RIGUARDA UN ALTRO PROGRAMMA,
 * quindi non si fa di nascosto. Se il server e' in PRIMO PIANO sulla propria
 * console, la tastiera e' sua per definizione. Se e' in sfondo non la tocca —
 * o lascerebbe muta la shell che sta usando quella stessa console — a meno che
 * non gliela si dia esplicitamente con -t.
 * --------------------------------------------------------------------------- */
static int g_kbd_pid = -1;
static unsigned int g_console = 0;
static unsigned int g_mio_pid = 0;
static unsigned int g_raw = 0;          /* la nostra console e' in raw */
static unsigned int g_forza_tastiera = 0;
static unsigned int g_key_chiesta = 0;  /* c'e' una READKEY in volo */
static unsigned char g_giu[2 * KBD_FISICO_E0 / 8];      /* the keys held, see giu_segna */
static unsigned int g_visibile = 1;     /* la nostra console e' quella a video */

static void kbd_modo(unsigned int raw)
{
    KbdSetMode m;

    if (g_kbd_pid < 0 || g_raw == raw) return;

    m.modo    = raw ? KBD_MODE_RAW : KBD_MODE_COOKED;
    m.console = g_console;
    if (ipc_send((unsigned int)g_kbd_pid, KBD_MSG_SETMODE, &m, sizeof(m)) < 0)
        return;

    g_raw = raw;
    g_key_chiesta = 0;
    if (g_verboso)
        printf("wserver: console %u in modo %s\n", g_console,
               raw ? "raw" : "cooked");
}

/* Decide a ogni giro se la tastiera e' nostra, e chiede il prossimo tasto. */
static void kbd_giro(void)
{
    ConsoleInfo ci;
    unsigned int nostra;

    if (console_info(&ci) != 0) return;

    /* ! LO SCHERMO SI COMPONE SOLO SE LA NOSTRA CONSOLE E' QUELLA A VIDEO.
     * La console di testo del kernel disegna nello STESSO framebuffer: se si
     * commuta con Alt+Fn e noi continuassimo a comporre, i due si
     * scriverebbero addosso a vicenda — e chi guarda vedrebbe finestre e
     * prompt sovrapposti senza capire di chi sia la colpa. */
    {
        unsigned int ora = (ci.visibile == g_console);

        /* ! TORNANDO VISIBILI SI RIDIPINGE TUTTO, e non e' un di piu': mentre
         * eravamo nascosti la console di TESTO ha scritto nello stesso
         * framebuffer. Senza questo, Alt+Fn e ritorno lascerebbe lo schermo
         * com'era — cioe' il prompt della shell sopra le finestre — finche'
         * qualcosa non cambia per conto suo. */
        if (ora && !g_visibile) sporca_tutto();
        if (ora != g_visibile) acc_schermo(ora);
        if (!ora) memset(g_giu, 0, sizeof(g_giu));      /* the releases go to the console */
        g_visibile = ora;
    }

    if (g_kbd_pid < 0) return;
    if (!g_visibile) { kbd_modo(0); return; }

    nostra = g_forza_tastiera || (ci.fg == g_mio_pid);
    kbd_modo(nostra);

    /* ! THE LONG EVENT IS ASKED FOR, and an old kbd.drv reads only the
     * console out of it and answers with the uint32 as always (wserver
     * 0.014, kbd_proto.h): the length of the answer says which one came. */
    if (g_raw && !g_key_chiesta) {
        KbdLeggiTasto c;
        c.console  = g_console;
        c.versione = KBD_TASTI_V2;
        if (ipc_send((unsigned int)g_kbd_pid, KBD_MSG_READKEY, &c, sizeof(c)) >= 0)
            g_key_chiesta = 1;
    }
}

/* Il tasto va alla finestra col FUOCO, che non e' quella disegnata per ultima:
 * vedi il blocco sopra in_cima(). */
/* Ctrl+Alt+Canc with the graphics on screen (@TASTI-SISTEMA). The first
 * press goes to the taskbar, which asks; a second one within five seconds
 * restarts from here — the server answers even when the taskbar does not,
 * and that is the case the key exists for. */
static unsigned int g_cac_ultimo = 0;
static unsigned int barra_pid(void);    /* defined with the list, below */

static void ctrl_alt_canc(void)
{
    unsigned int ora = uptime_ms();

    if (g_cac_ultimo && ora - g_cac_ultimo < 5000u) {
        log_seriale("wserver: Ctrl+Alt+Canc due volte: riavvio");
        reboot(EXOS_RB_RESTART);
        return;                         /* refused */
    }
    g_cac_ultimo = ora;
    log_seriale("wserver: Ctrl+Alt+Canc");
    if (barra_pid()) ipc_send(barra_pid(), WIN_MSG_SISTEMA, 0, 0);
}

/* =============================================================================
 * PRESSES AND RELEASES (wserver 0.014, voce 42 point 2)
 *
 * kbd.drv 0.007 sends the long event, KbdTasto: releases, repeats, modifier
 * keys alone, the Unicode character and the physical key. A window that
 * asked with WIN_MSG_TASTI receives WIN_EV_PREMUTO and WIN_EV_RILASCIATO;
 * every other one keeps receiving WIN_EV_TASTO for the presses, exactly as
 * before (win_proto.h).
 *
 * ! A KEY THE SERVER KEPT FOR ITSELF DOES NOT GO UP IN A WINDOW: Ctrl+Alt+
 * Canc, the Windows key, Alt+F10. The press never reached the program, so
 * its release is swallowed too (g_inghiottito, by physical key).
 * ============================================================================= */
static unsigned char g_inghiottito[2 * KBD_FISICO_E0];

static void inghiotti(const KbdTasto *t)
{
    if (t) g_inghiottito[t->fisico & (2 * KBD_FISICO_E0 - 1)] = 1;
}

/* The window that receives the keys, with the modal rule applied: see the
 * comment in kbd_tasto_ev. -1 = none. */
static int fuoco_per_tasti(void)
{
    int md;

    if (g_n_ordine == 0) return -1;
    if (g_fuoco < 0 || !g_fin[g_fuoco].usata) fuoco_ricalcola();
    if (g_fuoco < 0) return -1;

    md = modale_di(g_fin[g_fuoco].pid);
    /* The two title bars swap colour: say so, now that a click no
     * longer repaints the whole screen and would hide the omission. */
    if (md >= 0 && md != g_fuoco) {
        sporca_barra(&g_fin[g_fuoco]);
        g_fuoco = md;
        sporca_barra(&g_fin[g_fuoco]);
    }
    return g_fin[g_fuoco].usata ? g_fuoco : -1;
}

/* WIN_EV_FUOCO to who asked: once per change, after every round of messages.
 * ! BY ID, NOT BY INDEX, as in passaggio(): a closed window's slot may
 * already hold a stranger, who must not be told "you lost it". */
static unsigned int g_fuoco_detto = 0;

static void fuoco_avvisa(void)
{
    int i = fuoco_per_tasti(), prima;
    unsigned int id = (i >= 0) ? g_fin[i].id : 0;

    /* the one with the keyboard is looked at: no more blinking */
    if (i >= 0) g_fin[i].attenzione = 0;
    if (id == g_fuoco_detto) return;
    prima = g_fuoco_detto ? trova_id(g_fuoco_detto) : -1;
    if (prima >= 0 && g_fin[prima].fuoco_chiesto)
        manda_evento(&g_fin[prima], WIN_EV_FUOCO, g_px, g_py, 0, 0);
    if (i >= 0 && g_fin[i].fuoco_chiesto)
        manda_evento(&g_fin[i], WIN_EV_FUOCO, g_px, g_py, 0, 1);
    g_fuoco_detto = id;
}

/* To the focus, only if it asked for presses and releases. */
static void tasto_lungo_a_fuoco(const KbdTasto *t, unsigned int tipo)
{
    int       i = fuoco_per_tasti();
    WinEvento e;

    if (i < 0 || !g_fin[i].tasti) return;
    e.id      = g_fin[i].id;
    e.tipo    = tipo;
    e.x       = t->unicode;
    e.y       = t->fisico;
    e.bottoni = t->stato;
    e.tasto   = t->codice;
    e.tempo   = uptime_ms();
    metti_evento(&g_fin[i], &e);
}

static void kbd_tasto_ev(unsigned int k, const KbdTasto *t)
{
    if ((k & KBD_MOD_CTRL) && (k & KBD_MOD_ALT) &&
        (k & KBD_KEY_MASK) == KBD_K_DEL) {
        inghiotti(t);
        ctrl_alt_canc();
        return;
    }

    /* Il tasto Windows e Ctrl+Esc aprono il menu di avvio da qualunque
     * finestra (9 ottobre 2026): vanno alla barra, non a chi ha il fuoco.
     * Stesso messaggio di Ctrl+Alt+Canc, con dentro quale dei due e'. */
    if ((k & KBD_KEY_MASK) == KBD_K_WIN ||
        ((k & KBD_MOD_CTRL) && !(k & KBD_MOD_ALT) && (k & KBD_KEY_MASK) == 27u)) {
        unsigned int quale = 1;

        inghiotti(t);
        if (barra_pid()) ipc_send(barra_pid(), WIN_MSG_SISTEMA, &quale, sizeof(quale));
        return;
    }

    /* Stamp: the taskbar starts /bin/cattura, 2 = the screen, 3 = with Alt
     * only the focused window. ! ONE PICTURE PER PRESS: the key repeats. */
    if ((k & KBD_KEY_MASK) == KBD_K_STAMP) {
        unsigned int quale = (k & KBD_MOD_ALT) ? 3u : 2u;

        inghiotti(t);
        if (!(t && (t->stato & KBD_EV_RIPETUTO)) && barra_pid())
            ipc_send(barra_pid(), WIN_MSG_SISTEMA, &quale, sizeof(quale));
        return;
    }

    if (g_n_ordine == 0) return;
    if (g_fuoco < 0 || !g_fin[g_fuoco].usata) fuoco_ricalcola();
    if (g_fuoco < 0) return;

    /* Alt+F10: «a tutto schermo» e ritorno per la finestra col fuoco, lo
     * stesso che fa il pulsante nella barra del titolo. E' la combinazione
     * di sempre (CUA), e chi non ha il mouse non resta senza. Se la finestra
     * non si puo' ingrandire il tasto prosegue verso il programma. */
    if ((k & KBD_MOD_ALT) && !(k & KBD_MOD_CTRL) &&
        (k & KBD_KEY_MASK) == KBD_K_F(10) && puo_ingrandirsi(&g_fin[g_fuoco]) &&
        modale_di(g_fin[g_fuoco].pid) < 0) {
        inghiotti(t);
        massimizza(g_fuoco);
        return;
    }

    /* ! I TASTI SEGUONO LA STESSA REGOLA DEI CLIC, e dimenticarlo sarebbe il
     * modo piu' facile di fare un modale finto: si blocca il mouse, si prova
     * col mouse, sembra fatto — e intanto nel testo dietro si continua a
     * scrivere. Qui non si buttano: si dirottano alla modale, che e' l'unica
     * che possa farci qualcosa (Invio, Esc). */
    {
        int       i = fuoco_per_tasti();
        Finestra *f;
        WinEvento e;

        if (i < 0) return;
        f = &g_fin[i];

        e.id      = f->id;
        e.tipo    = WIN_EV_TASTO;
        e.x = 0; e.y = 0;
        e.bottoni = 0;
        e.tasto   = k;          /* gia' tradotto: NON e' uno scancode */
        if (t && f->tasti) {
            e.tipo    = WIN_EV_PREMUTO;
            e.x       = t->unicode;
            e.y       = t->fisico;
            e.bottoni = t->stato;
        }
        e.tempo   = uptime_ms();
        metti_evento(f, &e);
    }
}

static void kbd_tasto(unsigned int k)
{
    g_key_chiesta = 0;
    kbd_tasto_ev(k, NULL);
}

/* =============================================================================
 * THE KEYS HELD DOWN (0.035, D54): one bit per physical key from kbd.drv's
 * long events, presses and releases, those the server keeps for itself too.
 * WIN_MSG_TASTI_GIU gives them only to the program whose window has the
 * keyboard or to one of its descendants (win_proto.h).
 * ============================================================================= */

static void giu_segna(const KbdTasto *t)
{
    unsigned int f = t->fisico & (2 * KBD_FISICO_E0 - 1);

    if (t->stato & KBD_EV_RILASCIO) g_giu[f >> 3] &= (unsigned char)~(1u << (f & 7u));
    else                            g_giu[f >> 3] |= (unsigned char)(1u << (f & 7u));
}

/* is `chi` the process `capo` (its group) or one of its descendants? The
 * parents from procinfo; the last answer is kept for a second, as long as
 * asker and focus stay the same (MULTIKEY asks in a loop) */
static int discende(unsigned int chi, unsigned int capo)
{
    static unsigned int c_chi, c_capo, c_quando;
    static int          c_si;
    static ProcInfo    *tutti = 0;
    static unsigned int posti = 0;
    unsigned int        n = 0, k, p = chi, passi, ora = uptime_ms();
    int                 r;

    if (chi == c_chi && capo == c_capo && ora - c_quando < 1000u) return c_si;
    for (;;) {
        if (n + PROCINFO_MAX_BATCH > posti) {
            unsigned int nuovi = posti ? posti * 2u : 256u;
            ProcInfo    *x = (ProcInfo *)realloc(tutti, nuovi * sizeof(ProcInfo));

            if (!x) return 0;
            tutti = x;
            posti = nuovi;
        }
        r = procinfo(tutti + n, PROCINFO_MAX_BATCH, n);
        if (r <= 0) break;
        n += (unsigned int)r;
        if (r < PROCINFO_MAX_BATCH) break;
    }
    r = 0;
    for (passi = 0; passi < 64 && p > 1; passi++) {     /* 64: a loop of parents is not followed for ever */
        if (suo(capo, p)) { r = 1; break; }
        for (k = 0; k < n && tutti[k].pid != p; k++) ;
        if (k == n) break;
        p = tutti[k].ppid;
    }
    c_chi = chi; c_capo = capo; c_quando = ora; c_si = r;
    return r;
}

static void tasti_giu_rispondi(unsigned int chi)
{
    WinTastiGiu r;
    int         i = fuoco_per_tasti();

    memset(&r, 0, sizeof(r));
    /* on a text console nobody here has the keys: EXSnake kept crawling into
     * the damn wall behind the user's back (voce 191) */
    if (i >= 0 && g_visibile && discende(chi, g_fin[i].pid)) {
        r.fuoco = 1;
        memcpy(r.giu, g_giu, sizeof(r.giu));
    }
    ipc_send(chi, WIN_MSG_TASTI_STATO, &r, sizeof(r));
}

static void kbd_tasto_lungo(const KbdTasto *t)
{
    unsigned int f = t->fisico & (2 * KBD_FISICO_E0 - 1);

    g_key_chiesta = 0;
    giu_segna(t);
    if (t->stato & KBD_EV_RILASCIO) {
        if (g_inghiottito[f]) { g_inghiottito[f] = 0; return; }
        tasto_lungo_a_fuoco(t, WIN_EV_RILASCIATO);
        return;
    }
    /* ! A CHARACTER CP437 HAS NOT (KBD_K_UNICODE, the euro) only to who
     * asked for the long event: an old program has no byte to put in its
     * text, as with a modifier. */
    if (t->codice == 0 || (t->codice & KBD_KEY_MASK) == KBD_K_UNICODE) {
        tasto_lungo_a_fuoco(t, WIN_EV_PREMUTO);
        return;
    }
    kbd_tasto_ev(t->codice, t);
}

static int g_mouse_pid = -1;

static void mouse_trova(void)
{
    /* ! IL MESSAGGIO E' LO STESSO PER TUTT'E DUE, e cambia solo a chi si
     * manda: MOUSE_MSG_LEGGI lo capisce sia un driver dedicato sia il driver
     * della tastiera, che il mouse PS/2 lo serve dallo stesso 8042. */
    g_mouse_pid = ipc_lookup(MOUSE_SERVICE_NAME);
    if (g_mouse_pid >= 0) return;

    g_mouse_pid = ipc_lookup(KBD_SERVICE_NAME);
}

/* ! CHIEDE E BASTA: LA RISPOSTA LA RACCOGLIE CHI LEGGE LA MAILBOX.
 *
 * Qui c'era una ipc_recv_timeout() sua, e leggeva QUALUNQUE messaggio
 * trovasse — compresa la richiesta di un client che stava chiedendo una
 * finestra, che finiva interpretata come uno stato del mouse e spariva. Il
 * sintomo era un'applicazione che una volta su tre diceva «il server non
 * risponde», e non somigliava per niente a «qualcuno mi ruba i messaggi».
 *
 * ! LA REGOLA E' UNA SOLA: LA MAILBOX LA LEGGE UN POSTO SOLO. Due funzioni
 * che pescano dalla stessa coda si rubano i messaggi a vicenda, e chi perde
 * dipende da quale delle due e' arrivata prima — cioe' dal caso. */
/* ! UNA RICHIESTA PER VOLTA, E NON E' EDUCAZIONE: E' CORRETTEZZA.
 *
 * Chiedendo lo stato del mouse a ogni giro senza aspettare la risposta, le
 * risposte si accumulavano nella NOSTRA mailbox — che e' profonda quattro
 * messaggi. Piena quella, ogni ipc_send verso di noi falliva, compresa la
 * consegna di un tasto. E il servizio 'kbd', quando la consegna di un tasto
 * fallisce, RIMETTE LA CONSOLE IN COOKED:
 *
 *     c->keyreader_pid = 0;
 *     kbd_set_mode(n, KBD_MODE_COOKED);
 *
 * Da li' i tasti tornavano alla shell. Il sintomo era «il server prende il
 * modo raw ma i tasti vanno alla shell» — e la causa non era nel modo raw
 * ne' nella tastiera: era che ci eravamo riempiti la posta da soli. */
static unsigned int g_mouse_chiesto = 0;

/* ! THE REQUEST WAITS FOR NEWS (attendi = 1), and that is what lets the main
 * loop sleep: with attendi = 0 the driver answered at once, every time, and
 * the loop had to poll it on a timer. Now the answer arrives when the mouse
 * moves, and wakes the loop exactly then.
 *
 * ! TWO GUARDS, BOTH NEEDED:
 *   - an EMPTY answer is not asked again for MOUSE_PAUSA_MS. The kbd driver
 *     answers at once when there is no mouse at all (!g_mouse_c_e): without
 *     the pause that would be a busy loop, question and answer forever;
 *   - a request unanswered for MOUSE_RICHIEDI_MS is sent again. The drivers
 *     keep ONE waiter and the last one wins: if someone else (bin/mouse)
 *     asked in between, our request is gone and the pointer would freeze.
 *     Asking twice at worst brings two answers, and both are served. */
#define MOUSE_PAUSA_MS     20u
#define MOUSE_RICHIEDI_MS  1000u

static unsigned int g_mouse_chiesto_ms = 0;
static unsigned int g_mouse_vuoto_ms = 0;
static unsigned int g_mouse_vuoto = 0;

static void mouse_chiedi(void)
{
    unsigned int attendi = 1;
    unsigned int ora = uptime_ms();

    if (g_mouse_pid < 0) return;
    if (g_mouse_chiesto && ora - g_mouse_chiesto_ms < MOUSE_RICHIEDI_MS) return;
    if (g_mouse_vuoto && ora - g_mouse_vuoto_ms < MOUSE_PAUSA_MS) return;

    g_mouse_vuoto = 0;
    if (ipc_send((unsigned int)g_mouse_pid, MOUSE_MSG_LEGGI,
                 &attendi, sizeof(attendi)) >= 0) {
        g_mouse_chiesto = 1;
        g_mouse_chiesto_ms = ora;
    }
}

static void mouse_stato(const MouseStato *s)
{
    /* ! A BUTTON CHANGE NO LONGER REPAINTS THE SCREEN (until 22 September
     * 2026 it did: «a click can change anything, and the clients decide»).
     * Every one of those changes now declares itself: a client that redraws
     * sends WIN_MSG_AGGIORNA, a new window (a menu) comes through crea(), a
     * raise through porta_su(), a resize through ridimensiona(). What is
     * left here is the pointer, and its movement is known exactly. */
    if (s->dx || s->dy) sporca_puntatore(g_px, g_py);   /* dov'era */

    g_px += s->dx;
    g_py += s->dy;
    if (g_px < 0) g_px = 0;
    if (g_py < 0) g_py = 0;
    if (g_px >= (int)g_fb_w) g_px = (int)g_fb_w - 1;
    if (g_py >= (int)g_fb_h) g_py = (int)g_fb_h - 1;

    if (s->dx || s->dy) sporca_puntatore(g_px, g_py);   /* e dov'e' */

    g_bottoni = s->bottoni;
    g_mouse_mod = s->modificatori;
}

/* Definita fra le richieste dei client: e' la stessa cosa, chiesta col mouse
 * invece che con un messaggio. */
static void ridimensiona(int idx, unsigned int nw, unsigned int nh);

/* =============================================================================
 * porta_su — in_cima() plus what it changed on the screen
 *
 * ! WHAT A RAISE CHANGES IS THE RAISED WINDOW, AND ONE TITLE BAR. The window
 * now covers whatever it overlapped: its own rectangle. And the focus moved:
 * the title bar of whoever had it turns grey. Nothing else on the screen is
 * different. Until 22 September 2026 every click was sporca_tutto().
 * ============================================================================= */
static void porta_su(int idx)
{
    int prima = g_fuoco;

    in_cima(idx);
    sporca_finestra(&g_fin[idx], g_fin[idx].x, g_fin[idx].y);
    if (prima >= 0 && prima != g_fuoco && g_fin[prima].usata)
        sporca_barra(&g_fin[prima]);
}

/* =============================================================================
 * MINIMIZE AND RESTORE (@FIN-ICONA, 26 September 2026)
 *
 * Minimizing takes the window out of the composition and out of the input:
 * sotto(), finestra_opaca() and the compositor already skip what is not
 * WIN_ST_VISIBILE. What it covered is repainted, a drag or resize on it is
 * dropped, and the focus goes to the next window down.
 *
 * ! THE PROGRAM IS NOT TOLD. It keeps running and drawing into its zone,
 * which simply is not looked at: a minimized clock goes on ticking, and
 * shows the right time the moment it comes back.
 * ============================================================================= */
static void riduci(int idx)
{
    Finestra *f = &g_fin[idx];

    if (!f->usata || f->ridotta || !puo_ridursi(f)) return;

    sporca_finestra(f, f->x, f->y);
    f->ridotta = 1;
    f->stile  &= ~WIN_ST_VISIBILE;

    if (g_trascino == idx) g_trascino = -1;
    if (g_ridim == idx) g_ridim = -1;
    if (g_giu_su == idx) g_giu_su = -1;

    if (g_fuoco == idx) {
        fuoco_ricalcola();
        if (g_fuoco >= 0) sporca_barra(&g_fin[g_fuoco]);
    }
}

/* Back where it was, as big as it was, in front and with the focus. A
 * window that is not minimized is only brought to the front: that is what a
 * click on its taskbar entry means. */
static void ripristina(int idx)
{
    Finestra *f = &g_fin[idx];

    if (!f->usata) return;
    if (f->ridotta) {
        f->ridotta = 0;
        f->stile  |= WIN_ST_VISIBILE;
    }
    porta_su(idx);
}

/* =============================================================================
 * passaggio — movement with no button, to the window under the pointer that
 * asked for it (WIN_MSG_PASSAGGIO), and WIN_EV_USCITO to the one it left
 * (wserver 0.008, @EXWIN-PASSAGGIO).
 *
 * ! THE WINDOW IS REMEMBERED BY ID, NOT BY INDEX: a slot of g_fin is reused
 * when a window closes, and an index kept across that would send "you were
 * left" to a stranger.
 * ============================================================================= */
static unsigned int g_passa_id = 0;
static int          g_passa_x = -1, g_passa_y = -1;

static void passaggio(void)
{
    unsigned int dove = 0, id = 0;
    int idx = -1, prima;

    if (g_bottoni == 0 && g_trascino < 0 && g_ridim < 0) {
        idx = sotto(g_px, g_py, &dove);
        if (idx >= 0) {
            int md = modale_di(g_fin[idx].pid);
            if (dove != 0 || !g_fin[idx].passaggio || (md >= 0 && md != idx))
                idx = -1;
        }
    }
    if (idx >= 0) id = g_fin[idx].id;

    if (id != g_passa_id) {
        prima = g_passa_id ? trova_id(g_passa_id) : -1;
        if (prima >= 0 && g_fin[prima].passaggio)
            manda_evento(&g_fin[prima], WIN_EV_USCITO, g_px, g_py, g_bottoni, 0);
        g_passa_id = id;
        g_passa_x = g_passa_y = -1;
    }
    if (idx >= 0 && (g_px != g_passa_x || g_py != g_passa_y)) {
        manda_evento(&g_fin[idx], WIN_EV_MOUSE_MOSSO, g_px, g_py, 0, 0);
        g_passa_x = g_px;
        g_passa_y = g_py;
    }
}

/* A button pressed outside a pop-up closes it (WIN_ST_COMPARSA): the pop-up
 * gets WIN_EV_CHIUDI, once. The click itself goes on to wherever it was
 * going — a window of the same program is blocked by the pop-up, which is
 * modal, and is not reached anyway.
 *
 * ! A MENU AND ITS SUBMENU ARE ONE FAMILY (0.036, voce 190): the press on
 * "Documento di testo" told the File menu under it to close, Qt threw the
 * whole lot away and the click chose fuck all. Same crap in GTK and Exilla.
 * Pressed inside a pop-up, the others of that program are its own business. */
static void comparse_chiudi(void)
{
    unsigned int dove = 0, famiglia = 0;
    int sopra, i;

    if (!(g_bottoni & ~g_bottoni_prec)) return;          /* no new press */
    sopra = sotto(g_px, g_py, &dove);
    if (sopra >= 0 && (g_fin[sopra].stile & WIN_ST_COMPARSA)) famiglia = g_fin[sopra].pid;
    for (i = 0; i < (int)g_fin_posti; i++) {
        if (!g_fin[i].usata || !(g_fin[i].stile & WIN_ST_COMPARSA)) continue;
        if (famiglia && g_fin[i].pid == famiglia) continue;
        if (i == sopra || g_fin[i].chiusa_chiesta) continue;
        g_fin[i].chiusa_chiesta = 1;
        manda_evento(&g_fin[i], WIN_EV_CHIUDI, g_px, g_py, 0, 0);
    }
}

static void mouse_agisci(void)
{
    unsigned int giu = (g_bottoni & MOUSE_BTN_SIN) &&
                       !(g_bottoni_prec & MOUSE_BTN_SIN);
    unsigned int su  = !(g_bottoni & MOUSE_BTN_SIN) &&
                        (g_bottoni_prec & MOUSE_BTN_SIN);
    unsigned int dove = 0;
    int idx;

    if (g_trascino >= 0) {
        if (su) {
            /* ! LA POSIZIONE NUOVA SI DICE AL CLIENT, UNA VOLTA, AL RILASCIO.
             * Dirla a ogni pixel sarebbe un messaggio per movimento del mouse,
             * per una cosa che serve solo quando ci si e' fermati. */
            if (g_tr_contorno) {
                Finestra *f = &g_fin[g_trascino];
                unsigned int alta = (f->stile & WIN_ST_TITOLO) ? BARRA_H : 0;

                sporca_contorno(g_tr_x - BORDO, g_tr_y - BORDO - (int)alta,
                                (int)f->w + BORDO * 2,
                                (int)f->h + BORDO * 2 + (int)alta);
                sporca_finestra(f, f->x, f->y);
                f->x = (unsigned int)g_tr_x;
                f->y = (unsigned int)g_tr_y;
                sporca_finestra(f, f->x, f->y);
            }

            dire_posta(&g_fin[g_trascino]);
            g_trascino = -1;
        } else {
            Finestra *f = &g_fin[g_trascino];
            unsigned int ox = f->x, oy = f->y;

            if (g_tr_contorno) {
                unsigned int alta = (f->stile & WIN_ST_TITOLO) ? BARRA_H : 0;
                int ww = (int)f->w + BORDO * 2;
                int hh = (int)f->h + BORDO * 2 + (int)alta;

                /* Old outline and new: eight lines, nothing else. */
                sporca_contorno(g_tr_x - BORDO, g_tr_y - BORDO - (int)alta, ww, hh);
                g_tr_x = g_px - g_tr_dx;
                g_tr_y = g_py - g_tr_dy;
                sporca_contorno(g_tr_x - BORDO, g_tr_y - BORDO - (int)alta, ww, hh);
                g_bottoni_prec = g_bottoni;
                return;
            }

            f->x = (unsigned int)(g_px - g_tr_dx);
            f->y = (unsigned int)(g_py - g_tr_dy);

            /* =============================================================
             * ! QUI C'ERA sporca_tutto(), ED E' IL POSTO DOVE COSTAVA DI PIU'.
             * Trascinare una finestra vuol dire un movimento del mouse ogni
             * dieci millisecondi, e ognuno ridipingeva 800x600 — misurato il
             * 16 settembre 2026: fra 5 e 10 ms a fotogramma. Il server passava
             * cosi' quasi tutto il tempo del trascinamento, ed e' esattamente
             * lo scatto di @GRAFICA-SCATTI.
             *
             * ! E QUI SI SA COSA E' CAMBIATO: la finestra era li' e adesso e'
             * qua. Tutto il resto dello schermo e' identico. Due rettangoli —
             * il vecchio e il nuovo — che sporca() unisce nel suo riquadro:
             * per un movimento di qualche pixel e' poco piu' della finestra,
             * invece dello schermo intero.
             *
             * ! IL VECCHIO VA DICHIARATO PRIMA DI MUOVERLA, o si dichiara due
             * volte quello nuovo e dove stava resta il disegno di prima.
             * ========================================================= */
            sporca_finestra(f, ox, oy);
            sporca_finestra(f, f->x, f->y);
        }
        g_bottoni_prec = g_bottoni;
        return;
    }

    /* ! MENTRE SI TIRA L'ANGOLO SI MUOVE SOLO UN CONTORNO. La misura vera
     * arriva al rilascio, e una volta sola: il perche' sta accanto a
     * #define PRESA. */
    if (g_ridim >= 0) {
        int idx2 = g_ridim;
        Finestra *f = &g_fin[idx2];
        int alta = (f->stile & WIN_ST_TITOLO) ? BARRA_H : 0;
        int dx = g_px - g_r_px, dy = g_py - g_r_py;
        int x0 = (int)f->x, y0 = (int)f->y, w0 = (int)f->w, h0 = (int)f->h;
        int nx = x0, ny = y0, nw = w0, nh = h0;
        int minx = x0 < BORDO ? x0 : BORDO;
        int miny = y0 < BORDO + alta ? y0 : BORDO + alta;

        /* 0.023: any side. The edge moves as much as the pointer moved since
         * the press, so taking it 3 px outside does not make it jump. Left
         * and top move the origin and keep the opposite edge still. */
        if (g_rlati & LATO_D) nw = w0 + dx;
        if (g_rlati & LATO_B) nh = h0 + dy;
        if (g_rlati & LATO_S) nw = w0 - dx;
        if (g_rlati & LATO_A) nh = h0 - dy;
        if (nw < MIN_W) nw = MIN_W;
        if (nh < MIN_H) nh = MIN_H;
        if (nw > (int)g_fb_w) nw = (int)g_fb_w;
        if (nh > (int)g_fb_h) nh = (int)g_fb_h;
        if (g_rlati & LATO_S) {
            nx = x0 + w0 - nw;
            if (nx < minx) { nx = minx; nw = x0 + w0 - nx; }
        }
        if (g_rlati & LATO_A) {
            ny = y0 + h0 - nh;
            if (ny < miny) { ny = miny; nh = y0 + h0 - ny; }
        }
        if ((g_rlati & LATO_D) && nx + nw > (int)g_fb_w) nw = (int)g_fb_w - nx;
        if ((g_rlati & LATO_B) && ny + nh > (int)g_fb_h) nh = (int)g_fb_h - ny;
        if (nw < MIN_W) nw = MIN_W;
        if (nh < MIN_H) nh = MIN_H;

        /* ! COME PER IL TRASCINAMENTO: quel che cambia e' il CONTORNO, una
         * riga di un pixel per lato; la finestra sotto non e' cambiata (la
         * misura si da' al rilascio). Al rilascio il contorno va via anche se
         * la misura nuova non si puo' avere. */
        if (nx != g_rx || ny != g_ry || (unsigned int)nw != g_rw || (unsigned int)nh != g_rh || su) {
            sporca_contorno(g_rx - BORDO, g_ry - BORDO - alta,
                            (int)g_rw + BORDO * 2, (int)g_rh + BORDO * 2 + alta);
            sporca_contorno(nx - BORDO, ny - BORDO - alta, nw + BORDO * 2, nh + BORDO * 2 + alta);
        }
        g_rx = nx;
        g_ry = ny;
        g_rw = (unsigned int)nw;
        g_rh = (unsigned int)nh;

        if (su) {
            g_ridim = -1;
            if (nx != x0 || ny != y0) {
                sporca_finestra(f, f->x, f->y);
                f->x = (unsigned int)nx;
                f->y = (unsigned int)ny;
                ridimensiona(idx2, g_rw, g_rh);
                /* no zone for the new size: the window stays where it was */
                if ((int)f->w != nw || (int)f->h != nh) {
                    f->x = (unsigned int)x0;
                    f->y = (unsigned int)y0;
                }
                sporca_finestra(f, f->x, f->y);
                dire_posta(f);
            } else ridimensiona(idx2, g_rw, g_rh);
        }
        g_bottoni_prec = g_bottoni;
        return;
    }

    /* Il trascinamento dentro l'area di un client: si consegna a chi ha preso
     * il bottone giu', finche' non lo rilascia. */
    if (!giu && !su && (g_bottoni & MOUSE_BTN_SIN) && g_giu_su >= 0 &&
        (g_px != g_px_prec || g_py != g_py_prec)) {
        if (g_fin[g_giu_su].usata)
            manda_evento(&g_fin[g_giu_su], WIN_EV_MOUSE_MOSSO,
                         g_px, g_py, g_bottoni, 0);
        g_px_prec = g_px;
        g_py_prec = g_py;
    }

    if (su && g_giu_su >= 0) {
        if (g_fin[g_giu_su].usata)
            manda_evento(&g_fin[g_giu_su], WIN_EV_MOUSE_SU,
                         g_px, g_py, g_bottoni, 0);
        g_giu_su = -1;
        g_bottoni_prec = g_bottoni;
        return;
    }

    idx = sotto(g_px, g_py, &dove);
    if (idx < 0) { g_bottoni_prec = g_bottoni; return; }

    /* IL TASTO DESTRO (29 settembre 2026, @MOUSE-DESTRO): sull'area di una
     * finestra la porta davanti e glielo dice; sulla barra del titolo non fa
     * niente. Una finestra bloccata da un suo modale non lo riceve, come non
     * riceve il sinistro. */
    if ((g_bottoni & MOUSE_BTN_DES) && !(g_bottoni_prec & MOUSE_BTN_DES) && dove == 0) {
        int md = modale_di(g_fin[idx].pid);

        if (md >= 0 && md != idx) porta_su(md);
        else {
            porta_su(idx);
            manda_evento(&g_fin[idx], WIN_EV_DESTRO, g_px, g_py, g_bottoni, g_mouse_mod);
        }
        g_bottoni_prec = g_bottoni;
        return;
    }

    /* ! IL CLIC SU UNA FINESTRA BLOCCATA NON SI PERDE IN SILENZIO: porta
     * davanti la modale. Buttarlo e basta darebbe un'applicazione che non
     * risponde e nessun indizio sul perche' — e la finestra che aspetta la
     * risposta potrebbe essere finita sotto un'altra. */
    {
        int md = modale_di(g_fin[idx].pid);

        if (md >= 0 && md != idx) {
            if (giu) porta_su(md);
            g_bottoni_prec = g_bottoni;
            return;
        }
    }

    if (giu) {
        porta_su(idx);

        if (dove == 2) {
            manda_evento(&g_fin[idx], WIN_EV_CHIUDI, g_px, g_py, 0, 0);
        } else if (dove == 4) {
            riduci(idx);
        } else if (dove == 5) {
            massimizza(idx);
        } else if (lati_di(dove)) {
            g_fin[idx].massima = 0;     /* ridimensionata a mano: non e' piu' «a tutto schermo» */
            g_ridim = idx;
            g_rlati = lati_di(dove);
            g_rx = (int)g_fin[idx].x;
            g_ry = (int)g_fin[idx].y;
            g_rw = g_fin[idx].w;
            g_rh = g_fin[idx].h;
            g_r_px = g_px;
            g_r_py = g_py;
        } else if (dove == 1) {
            /* ! SOLO LA BARRA TRASCINA, e non tutta la finestra: trascinare
             * dall'area del client vorrebbe dire che un'applicazione non puo'
             * mai ricevere un clic. */
            g_fin[idx].massima = 0;     /* spostata a mano: idem */
            g_trascino = idx;
            g_tr_dx = g_px - (int)g_fin[idx].x;
            g_tr_dy = g_py - (int)g_fin[idx].y;
            g_tr_x  = (int)g_fin[idx].x;
            g_tr_y  = (int)g_fin[idx].y;
        } else {
            g_giu_su  = idx;
            g_px_prec = g_px;
            g_py_prec = g_py;
            manda_evento(&g_fin[idx], WIN_EV_MOUSE_GIU, g_px, g_py,
                         g_bottoni, g_mouse_mod);
        }
    }

    g_bottoni_prec = g_bottoni;
}

/* -----------------------------------------------------------------------------
 * Le richieste dei client
 * --------------------------------------------------------------------------- */
/* =============================================================================
 * The table of windows grows (wserver 0.013): see FINESTRE_INIZIO.
 *
 * ! INDICES, NOT POINTERS, SURVIVE A GROWTH. realloc can move g_fin, so a
 * Finestra * taken before fin_cresci() is not valid after it; everything
 * that is kept between messages (g_fuoco, g_trascino, g_ridim...) is an
 * index, and fin_cresci is called only from crea(), which holds none.
 * ============================================================================= */
static int fin_cresci(void)
{
    unsigned int  posti = g_fin_posti ? g_fin_posti * 2u : FINESTRE_INIZIO;
    Finestra     *f;
    unsigned int *o, *ot;

    f = (Finestra *)realloc(g_fin, posti * sizeof(Finestra));
    if (!f) return -1;
    g_fin = f;
    memset(&g_fin[g_fin_posti], 0, (posti - g_fin_posti) * sizeof(Finestra));

    o = (unsigned int *)realloc(g_ordine, posti * sizeof(unsigned int));
    if (!o) return -1;
    g_ordine = o;
    ot = (unsigned int *)realloc(g_ordine_tmp, posti * sizeof(unsigned int));
    if (!ot) return -1;
    g_ordine_tmp = ot;

    g_fin_posti = posti;
    if (g_verboso) printf("wserver: posti per %u finestre\n", posti);
    return 0;
}

/* A title of any length: n bytes at most, it stops at the first zero. The
 * old one stays if there is no memory for the new one. */
static int titolo_metti(Finestra *f, const char *s, unsigned int n)
{
    unsigned int l = 0;
    char *nuovo;

    while (l < n && s[l]) l++;
    nuovo = (char *)malloc(l + 1u);
    if (!nuovo) return -1;
    memcpy(nuovo, s, l);
    nuovo[l] = '\0';
    free(f->titolo);
    f->titolo = nuovo;
    return 0;
}

/* A child window (WIN_MSG_CREA_FIGLIA): a zone like any window, a place in the
 * parent, nothing in g_ordine. Refused (id 0) if the parent is not there or
 * is somebody else's. */
/* (0.018, kernel 0.367, debug/bug_SHM001) the zone of a new window: CREATED,
 * never an attach to one already there - a name somebody made first, of one
 * page, read past its end by the compositor and wserver fell - and as big as
 * asked. A taken name moves to the next id. */
static int zona_finestra(ShmZona *z, unsigned int w, unsigned int h)
{
    int prove, r;

    for (prove = 0; prove < 64; prove++) {
        memset(z, 0, sizeof(*z));
        win_nome_zona(z->nome, g_prossimo_id, 0);
        z->byte = w * h * 4;
        z->flag = SHM_CREA | SHM_ESCL;
        r = shm_apri(z);
        if (r == -EEXIST) {
            printf("wserver: la zona %s c'e' gia' (di qualcun altro): salto l'id %u\n",
                   z->nome, g_prossimo_id);
            g_prossimo_id++;
            continue;
        }
        if (r != 0) return -1;
        if (z->byte < w * h * 4) { shm_chiudi((void *)(uintptr_t)z->virt); return -1; }
        return 0;
    }
    return -1;
}

static void crea_figlia(unsigned int pid, const WinCreaFiglia *c)
{
    WinCreata r;
    ShmZona   z;
    int i, m;

    memset(&r, 0, sizeof(r));
    m = trova_id(c->padre);
    if (m < 0 || !suo(g_fin[m].pid, pid)) {
        (void)ipc_send(pid, WIN_MSG_CREATA, &r, sizeof(r));
        return;
    }
    {
        unsigned int prof = 0;
        int k = m;

        while (k >= 0 && g_fin[k].padre && prof <= FIGLIE_PROF) {
            k = trova_id(g_fin[k].padre);
            prof++;
        }
        if (prof >= FIGLIE_PROF) {
            (void)ipc_send(pid, WIN_MSG_CREATA, &r, sizeof(r));
            return;
        }
    }

    for (i = 0; i < (int)g_fin_posti; i++) if (!g_fin[i].usata) break;
    if (i == (int)g_fin_posti && fin_cresci() != 0) {
        log_seriale("wserver: niente memoria per un'altra finestra");
        (void)ipc_send(pid, WIN_MSG_CREATA, &r, sizeof(r));
        return;
    }
    if (titolo_metti(&g_fin[i], "", 0) != 0) {
        (void)ipc_send(pid, WIN_MSG_CREATA, &r, sizeof(r));
        return;
    }

    /* the same rule as crea(): the size is narrowed, not refused */
    r.larghezza = c->larghezza ? c->larghezza : 1;
    r.altezza   = c->altezza   ? c->altezza   : 1;
    if (r.larghezza > g_fb_w) r.larghezza = g_fb_w;
    if (r.altezza   > g_fb_h) r.altezza   = g_fb_h;

    if (zona_finestra(&z, r.larghezza, r.altezza) != 0) {
        (void)ipc_send(pid, WIN_MSG_CREATA, &r, sizeof(r));
        return;
    }
    m = trova_id(c->padre);     /* fin_cresci() may have moved the table */

    g_fin[i].usata     = 1;
    g_fin[i].passaggio = 0;
    g_fin[i].tasti     = 0;
    g_fin[i].attenzione = 0;
    g_fin[i].fuoco_chiesto = 0;
    g_fin[i].chiusa_chiesta = 0;
    g_fin[i].n_coda    = 0;
    g_fin[i].da_misurare = g_fin[i].da_postare = 0;
    g_fin[i].id        = g_prossimo_id++;
    g_fin[i].pid       = pid;
    g_fin[i].padre     = g_fin[m].id;
    g_fin[i].rx        = c->x;
    g_fin[i].ry        = c->y;
    g_fin[i].x         = g_fin[m].x + c->x;
    g_fin[i].y         = g_fin[m].y + c->y;
    g_fin[i].w         = r.larghezza;
    g_fin[i].h         = r.altezza;
    g_fin[i].stile     = WIN_ST_VISIBILE;
    g_fin[i].zona_virt = z.virt;
    g_fin[i].zona_byte = z.byte;
    g_n_figlie++;
    {
        unsigned int *p = (unsigned int *)z.virt;
        unsigned int n = r.larghezza * r.altezza, k;
        for (k = 0; k < n; k++) p[k] = C_CLIENT;
    }
    sporca((int)g_fin[i].x, (int)g_fin[i].y, (int)g_fin[i].w, (int)g_fin[i].h);

    r.id    = g_fin[i].id;
    r.byte  = z.byte;
    r.passo = r.larghezza * 4;
    r.giro  = 0;
    r.x     = c->x;
    r.y     = c->y;

    if (g_verboso)
        printf("wserver: finestra figlia %u di %u per il PID %u, %ux%u a %u,%u\n",
               r.id, c->padre, pid, r.larghezza, r.altezza, c->x, c->y);

    (void)ipc_send(pid, WIN_MSG_CREATA, &r, sizeof(r));
}

static void crea(unsigned int pid, const WinCrea *c, unsigned int len)
{
    WinCreata r;
    ShmZona   z;
    int i;

    memset(&r, 0, sizeof(r));

    for (i = 0; i < (int)g_fin_posti; i++) if (!g_fin[i].usata) break;
    if (i == (int)g_fin_posti && fin_cresci() != 0) {
        log_seriale("wserver: niente memoria per un'altra finestra");
        (void)ipc_send(pid, WIN_MSG_CREATA, &r, sizeof(r));
        return;
    }
    if (titolo_metti(&g_fin[i], c->titolo,
                     len - (unsigned int)__builtin_offsetof(WinCrea, titolo)) != 0) {
        (void)ipc_send(pid, WIN_MSG_CREATA, &r, sizeof(r));
        return;
    }

    /* ! LA MISURA SI STRINGE, NON SI RIFIUTA. Una finestra piu' grande dello
     * schermo e' una richiesta ragionevole scritta da chi non sa quanto e'
     * grande lo schermo; rifiutarla vorrebbe dire che ogni applicazione deve
     * chiedere prima. La misura CONCESSA torna indietro nella risposta, come
     * fa gia' shm_apri con i byte. */
    r.larghezza = c->larghezza ? c->larghezza : 100;
    r.altezza   = c->altezza   ? c->altezza   : 100;
    if (r.larghezza > g_fb_w) r.larghezza = g_fb_w;
    if (r.altezza   > g_fb_h) r.altezza   = g_fb_h;

    if (zona_finestra(&z, r.larghezza, r.altezza) != 0) {
        (void)ipc_send(pid, WIN_MSG_CREATA, &r, sizeof(r));
        return;
    }

    g_fin[i].usata     = 1;
    g_fin[i].passaggio = 0;         /* the slot may be reused: nothing asked yet */
    g_fin[i].tasti     = 0;
    g_fin[i].attenzione = 0;
    g_fin[i].fuoco_chiesto = 0;
    g_fin[i].chiusa_chiesta = 0;
    g_fin[i].n_coda    = 0;
    g_fin[i].da_misurare = g_fin[i].da_postare = 0;
    g_fin[i].id        = g_prossimo_id++;
    g_fin[i].pid       = pid;
    g_fin[i].x         = c->x;
    g_fin[i].y         = c->y;

    /* ! «METTILA TU»: LA CASCATA. Il perche' sta accanto a WIN_XY_AUTO in
     * win_proto.h — due copie dello stesso programma che nascono nello stesso
     * punto sembrano una copia sola.
     *
     * ! IL PASSO E' L'ALTEZZA DELLA BARRA DEL TITOLO, e non un numero a caso:
     * e' esattamente quanto serve perche' della finestra di sotto resti
     * visibile la barra — cioe' il suo nome e il modo di riportarla davanti.
     * Uno scostamento piu' piccolo darebbe una pila in cui non si legge
     * nessun titolo, uno piu' grande esaurirebbe lo schermo in tre finestre. */
    if (c->x == WIN_XY_AUTO || c->y == WIN_XY_AUTO) {
        unsigned int passo = BARRA_H + BORDO;
        unsigned int px_ = BORDO + g_cascata * passo;
        unsigned int py_ = BARRA_H + BORDO + g_cascata * passo;

        /* Quando la prossima non ci starebbe piu' si ricomincia da capo: e'
         * quello che fa qualunque scrivania, e l'alternativa — finestre con la
         * barra fuori dallo schermo — e' una finestra che non si sposta piu'. */
        if (px_ + r.larghezza + BORDO > g_fb_w ||
            py_ + r.altezza   + BORDO > g_fb_h) {
            g_cascata = 0;
            px_ = BORDO;
            py_ = BARRA_H + BORDO;
        }
        g_cascata++;

        g_fin[i].x = px_;
        g_fin[i].y = py_;
    }
    g_fin[i].w         = r.larghezza;
    g_fin[i].h         = r.altezza;
    g_fin[i].stile     = c->stile;
    g_fin[i].zona_virt = z.virt;
    g_fin[i].zona_byte = z.byte;

    /* Il client parte con un'area di un colore noto invece che con la
     * memoria che c'era: una finestra nuova piena di spazzatura sembra un
     * difetto del client. */
    {
        unsigned int *p = (unsigned int *)z.virt;
        unsigned int n = r.larghezza * r.altezza, k;
        for (k = 0; k < n; k++) p[k] = C_CLIENT;
    }

    porta_su(i);

    r.id    = g_fin[i].id;
    r.byte  = z.byte;
    r.passo = r.larghezza * 4;
    r.giro  = 0;
    r.x     = g_fin[i].x;
    r.y     = g_fin[i].y;

    if (g_verboso)
        printf("wserver: finestra %u per il PID %u, %ux%u '%s'\n",
               r.id, pid, r.larghezza, r.altezza, g_fin[i].titolo);

    (void)ipc_send(pid, WIN_MSG_CREATA, &r, sizeof(r));
}

/* =============================================================================
 * RIDIMENSIONARE — la sola cosa che una zona condivisa non sa fare da se'
 *
 * ! UNA ZONA CONDIVISA NON SI ALLARGA, E QUESTA E' TUTTA LA DIFFICOLTA'. Le
 * pagine sono mappate in due spazi di indirizzi diversi, a due indirizzi
 * diversi; allungarle vorrebbe dire trovare spazio libero DOPO di esse in
 * tutt'e due, il che non si puo' garantire. Quindi non si allarga: si crea la
 * zona nuova, ci si porta dentro cio' che c'era, e si lascia morire la vecchia
 * quando l'ultimo dei due l'ha chiusa.
 *
 * ! E LA STRETTA DI MANO E' ORDINATA PERCHE' NESSUNO RESTA SENZA PIXEL. La
 * successione e' questa, e ogni passo ha un perche':
 *
 *   1. il server crea la zona nuova (nome col giro successivo) e la riempie;
 *   2. il server CHIUDE la sua vecchia e comincia a comporre dalla nuova. La
 *      vecchia non muore: il client la tiene ancora aperta;
 *   3. il server manda WIN_MSG_MISURATA;
 *   4. il client apre la nuova, chiude la vecchia — che a questo punto muore —
 *      si ridisegna e manda WIN_MSG_AGGIORNA con la misura che ha adesso;
 *   5. quella misura e' la RICEVUTA: il server smette di ripetere il messaggio.
 *
 * ! IL PASSO 5 NON E' ZELO. Un evento del mouse perso e' un clic perso; un
 * WIN_MSG_MISURATA perso e' un client che disegna per sempre dentro una zona
 * che il server non guarda piu' — una finestra congelata che pero' risponde ai
 * tasti, cioe' il difetto piu' difficile da leggere che ci sia. E la mailbox e'
 * profonda quattro messaggi: perderlo non e' un'ipotesi teorica.
 * ============================================================================= */
/* =============================================================================
 * ! NOT EVEN A NEW SIZE WAITS FOR A CLIENT (wserver 0.016, 21 November 2026).
 *
 * The rule of wserver 0.010 was only for the events: WIN_MSG_MISURATA and
 * WIN_MSG_POSTA went with an ipc_send that, on a full mailbox (four
 * messages), tries again for ten seconds. VLC's Qt interface, laying its
 * window out with the video inside, resized a dozen child windows without
 * reading in between: its mailbox filled with MISURATA, the server stood ten
 * seconds on each, every message of Qt to the server waited as long, and VLC
 * never got to show the video. Shitty lock-step, minutes long.
 * Now they go WITHOUT WAITING; if the mailbox is full the window is marked
 * and svuota_code() says it again at every turn. Only the last one counts
 * (the zone and the place as they are now), so nothing piles up.
 * ============================================================================= */
static void dire_posta(Finestra *f)
{
    WinRegione w;

    memset(&w, 0, sizeof(w));
    w.id = f->id; w.x = f->x; w.y = f->y;
    f->da_postare = ipc_send(f->pid, WIN_MSG_POSTA | IPC_SENZA_ATTESA, &w, sizeof(w)) != 0;
}

static void dire_misura(Finestra *f)
{
    WinCreata r;

    memset(&r, 0, sizeof(r));
    r.id        = f->id;
    r.byte      = f->zona_byte;
    r.passo     = f->w * 4;
    r.larghezza = f->w;
    r.altezza   = f->h;
    r.giro      = f->giro;
    r.x         = f->x;
    r.y         = f->y;

    f->da_misurare = ipc_send(f->pid, WIN_MSG_MISURATA | IPC_SENZA_ATTESA, &r, sizeof(r)) != 0;
}

static void ridimensiona(int idx, unsigned int nw, unsigned int nh)
{
    Finestra     *f = &g_fin[idx];
    ShmZona       z;
    unsigned int *nuovo, *vecchio;
    unsigned int  cw, ch, i, j;

    if (idx < 0 || !f->usata) return;

    if (nw < MIN_W) nw = MIN_W;
    if (nh < MIN_H) nh = MIN_H;
    if (nw > g_fb_w) nw = g_fb_w;
    if (nh > g_fb_h) nh = g_fb_h;
    if (nw == f->w && nh == f->h) return;

    memset(&z, 0, sizeof(z));
    win_nome_zona(z.nome, f->id, f->giro + 1);
    z.byte = nw * nh * 4;
    z.flag = SHM_CREA | SHM_ESCL;   /* 0.018: ours, and as big as asked */

    /* ! SE LA ZONA NUOVA NON SI PUO' AVERE NON SUCCEDE NIENTE: la finestra
     * resta della misura di prima, con i suoi pixel dov'erano. E' l'unico modo
     * di fallire che non lascia niente a meta'. */
    if (shm_apri(&z) != 0 || z.byte < nw * nh * 4) {
        if (z.virt) shm_chiudi((void *)(uintptr_t)z.virt);
        if (g_verboso)
            printf("wserver: niente zona da %ux%u: la finestra %u resta com'e'\n",
                   nw, nh, f->id);
        return;
    }

    nuovo   = (unsigned int *)z.virt;
    vecchio = (unsigned int *)f->zona_virt;

    /* ! CIO' CHE C'ERA SI PORTA DIETRO, e il resto prende il colore di
     * partenza. Il client ridisegnera' tutto appena legge il messaggio, ma fra
     * il cambio e il suo ridisegno passa qualche fotogramma: senza la copia si
     * vedrebbe un lampo di grigio a ogni ridimensionamento. */
    {
        unsigned int n = nw * nh, k;
        for (k = 0; k < n; k++) nuovo[k] = C_CLIENT;
    }

    cw = (nw < f->w) ? nw : f->w;
    ch = (nh < f->h) ? nh : f->h;
    if (vecchio)
        for (j = 0; j < ch; j++)
            for (i = 0; i < cw; i++)
                nuovo[j * nw + i] = vecchio[j * f->w + i];

    if (f->zona_virt) shm_chiudi((void *)f->zona_virt);

    /* Where it was, before the size changes: the uncovered strip must be
     * repainted when it shrinks. The new one is declared at the end. */
    sporca_finestra(f, f->x, f->y);

    f->zona_virt = z.virt;
    f->zona_byte = z.byte;
    f->w         = nw;
    f->h         = nh;
    f->giro++;
    f->da_dire   = MISURA_TENTATIVI;

    if (g_verboso)
        printf("wserver: la finestra %u diventa %ux%u (giro %u)\n",
               f->id, nw, nh, f->giro);

    dire_misura(f);
    sporca_finestra(f, f->x, f->y);
}

/* Quanto della parte bassa dello schermo e' della barra della scrivania: una
 * finestra «sempre sopra» larga quanto lo schermo e appoggiata al fondo. Se
 * non c'e' (nessun program manager), niente. */
static unsigned int barra_in_fondo(void)
{
    unsigned int k, alta = 0;

    for (k = 0; k < g_fin_posti; k++) {
        const Finestra *f = &g_fin[k];

        if (!f->usata || !(f->stile & WIN_ST_VISIBILE) || !(f->stile & WIN_ST_SOPRA)) continue;
        if (f->w + 2 < g_fb_w || f->y + f->h < g_fb_h || f->y >= g_fb_h) continue;
        if (g_fb_h - f->y > alta) alta = g_fb_h - f->y;
    }
    return (alta < g_fb_h / 2) ? alta : 0;
}

/* Sposta la finestra in (nx, ny) e la porta a nw x nh, dicendolo al client. */
static void metti_e_misura(int idx, unsigned int nx, unsigned int ny,
                           unsigned int nw, unsigned int nh)
{
    Finestra  *f = &g_fin[idx];

    sporca_finestra(f, f->x, f->y);         /* dove stava */
    f->x = nx;
    f->y = ny;
    ridimensiona(idx, nw, nh);              /* dice anche la posizione nuova */
    sporca_finestra(f, f->x, f->y);
    dire_posta(f);
}

static void massimizza_sempre(int idx);

static void massimizza(int idx)
{
    if (idx < 0 || !g_fin[idx].usata || !puo_ingrandirsi(&g_fin[idx])) return;
    massimizza_sempre(idx);
}

/* the frame the window has now: a frameless one (GTK's headerbar) fills
 * the work area, title and border are not reserved for it */
static void massimizza_sempre(int idx)
{
    Finestra *f = &g_fin[idx];

    if (!f->massima) {
        unsigned int giu = barra_in_fondo();
        unsigned int b   = (f->stile & WIN_ST_BORDO) ? BORDO : 0;
        unsigned int t   = (f->stile & WIN_ST_TITOLO) ? BARRA_H : 0;
        unsigned int nw = g_fb_w - 2 * b;
        unsigned int nh = g_fb_h - giu - t - 2 * b;

        f->prima_x = f->x; f->prima_y = f->y;
        f->prima_w = f->w; f->prima_h = f->h;
        metti_e_misura(idx, b, t + b, nw, nh);
        /* Solo se la misura e' cambiata davvero: senza memoria per la zona
         * nuova ridimensiona() lascia la finestra com'era. */
        f->massima = (f->w == nw && f->h == nh) ? 1 : 0;
    } else {
        f->massima = 0;
        metti_e_misura(idx, f->prima_x, f->prima_y, f->prima_w, f->prima_h);
    }
    sporca_barra(f);
}

/* =============================================================================
 * schermo_modo - WIN_MSG_SCHERMO_MODO (wserver 0.032, voce 184): the screen's
 * mode while the desktop runs. See win_proto.h and video_proto.h.
 * ============================================================================= */

/* a window pulled back inside a w x h screen, its frame included */
static void dentro_schermo(int idx, unsigned int sw, unsigned int sh)
{
    Finestra    *f = &g_fin[idx];
    unsigned int b = (f->stile & WIN_ST_BORDO) ? BORDO : 0;
    unsigned int t = (f->stile & WIN_ST_TITOLO) ? BARRA_H : 0;
    unsigned int mw = sw > 2 * b + MIN_W ? sw - 2 * b : MIN_W;
    unsigned int mh = sh > t + 2 * b + MIN_H ? sh - t - 2 * b : MIN_H;
    unsigned int nw = f->w < mw ? f->w : mw, nh = f->h < mh ? f->h : mh;
    unsigned int nx = f->x, ny = f->y;

    if (nx + nw + b > sw) nx = sw > nw + b ? sw - nw - b : b;
    if (ny + nh + b > sh) ny = sh > nh + b ? sh - nh - b : t + b;
    if (nx < b) nx = b;
    if (ny < t + b) ny = t + b;
    if (nx != f->x || ny != f->y || nw != f->w || nh != f->h)
        metti_e_misura(idx, nx, ny, nw, nh);
}

/* a remembered place (restore, full screen) inside the new screen */
static void dentro_ricordo(unsigned int *x, unsigned int *y, unsigned int *w,
                           unsigned int *h, unsigned int sw, unsigned int sh)
{
    if (*w > sw) *w = sw;
    if (*h > sh) *h = sh;
    if (*x + *w > sw) *x = sw - *w;
    if (*y + *h > sh) *y = sh - *h;
}

static int vid_esito_mio(const IpcMessage *meta, void *dato)
{
    if (meta->tipo == VID_MSG_ESITO &&
        meta->sender_pid == *(unsigned int *)dato) return IPC_MIO;
    return IPC_ALTRUI;
}

/* the new screen taken: the shadow, the windows, the pointer, the clients */
static void schermo_nuovo(const VideoInfo *v)
{
    unsigned int vw = g_fb_w, vh = g_fb_h, k;
    unsigned int sw = v->larghezza, sh = v->altezza;
    char         r[120];

    if (g_ombra) {
        unsigned char *o = (v->passo * sh <= g_fb_passo * vh) ? g_fb
                         : (unsigned char *)malloc(v->passo * sh);

        if (o == 0) {                   /* no room: straight to the screen */
            free(g_fb);
            g_fb = g_schermo;
            g_ombra = 0;
            log_seriale("wserver: niente memoria per l'ombra del modo nuovo: compongo sullo schermo");
        } else {
            if (o != g_fb) free(g_fb);
            memset(o, 0, v->passo * sh);
            g_fb = o;
        }
    } else {
        g_fb = g_schermo;
    }
    g_fb_passo = v->passo;
    g_fb_w     = sw;
    g_fb_h     = sh;
    g_fb_bit   = v->bit;

    /* ! THE BACKGROUND AND THE TASKBAR FIRST: a maximized window takes the
     * work area from where the taskbar is now (barra_in_fondo). */
    for (k = 0; k < g_fin_posti; k++) {
        Finestra *f = &g_fin[k];

        if (!f->usata || f->padre) continue;
        if (f->stile & WIN_ST_SFONDO) {
            /* what it left free keeps free (pm's desktop stops above the bar) */
            unsigned int lw = vw > f->w ? vw - f->w : 0, lh = vh > f->h ? vh - f->h : 0;

            metti_e_misura((int)k, f->x, f->y, sw > lw ? sw - lw : sw, sh > lh ? sh - lh : sh);
        } else if ((f->stile & WIN_ST_SOPRA) && f->w + 2 >= vw && f->y + f->h >= vh &&
                   f->y < vh) {
            unsigned int alta = vh - f->y, larga = vw - f->w;   /* a bar at the bottom */

            metti_e_misura((int)k, f->x, sh > alta ? sh - alta : 0,
                           sw > larga ? sw - larga : sw, f->h);
        }
    }
    for (k = 0; k < g_fin_posti; k++) {
        Finestra *f = &g_fin[k];

        if (!f->usata || f->padre || (f->stile & WIN_ST_SFONDO)) continue;
        if ((f->stile & WIN_ST_SOPRA) && f->w + 2 >= sw) continue;      /* done */
        if (f->stile & WIN_ST_SOPRA) {
            /* the clock on the taskbar: its distance from the nearer edges */
            unsigned int nx = f->x, ny = f->y;

            if (f->x + f->w / 2 > vw / 2 && vw >= f->x) nx = sw > vw - f->x ? sw - (vw - f->x) : 0;
            if (f->y + f->h / 2 > vh / 2 && vh >= f->y) ny = sh > vh - f->y ? sh - (vh - f->y) : 0;
            if (nx != f->x || ny != f->y) metti_e_misura((int)k, nx, ny, f->w, f->h);
            dentro_schermo((int)k, sw, sh);
            continue;
        }
        if (f->telaio == WIN_TELAIO_SCHERMO) {
            dentro_ricordo(&f->pieno_x, &f->pieno_y, &f->pieno_w, &f->pieno_h, sw, sh);
            metti_e_misura((int)k, 0, 0, sw, sh);
        } else if (f->massima) {
            unsigned int px = f->prima_x, py = f->prima_y, pw = f->prima_w, ph = f->prima_h;

            dentro_ricordo(&px, &py, &pw, &ph, sw, sh);
            f->massima = 0;
            massimizza_sempre((int)k);  /* from the new work area */
            f->prima_x = px; f->prima_y = py; f->prima_w = pw; f->prima_h = ph;
        } else {
            dentro_schermo((int)k, sw, sh);
        }
    }

    if (g_px >= (int)sw) g_px = (int)sw - 1;
    if (g_py >= (int)sh) g_py = (int)sh - 1;
    sporca_tutto();

    /* every top-level window hears it: pm lays the icons again, a program
     * keeps its dialogs on the screen */
    for (k = 0; k < g_fin_posti; k++) {
        Finestra *f = &g_fin[k];
        WinEvento e;

        if (!f->usata || f->padre) continue;
        memset(&e, 0, sizeof(e));
        e.id = f->id; e.tipo = WIN_EV_SCHERMO; e.x = sw; e.y = sh;
        e.tempo = uptime_ms();
        metti_evento(f, &e);
    }
    snprintf(r, sizeof(r), "wserver: schermo %ux%u a %u bit (era %ux%u), finestre risistemate",
             sw, sh, g_fb_bit, vw, vh);
    log_seriale(r);
}

static void schermo_modo(unsigned int chi, const WinRegione *q)
{
    WinSchermo   a;
    VidModo      m;
    VidEsito     e;
    VideoInfo    v;
    IpcMessage   meta;
    int          vid = ipc_lookup(VID_SERVIZIO);
    unsigned int vp;
    unsigned char *nuovo;

    memset(&a, 0, sizeof(a));
    if (vid <= 0) { a.esito = -ENOENT; goto fine; }
    /* ! A KERNEL BEFORE 0.392 KNOWS NO PAUSE: its answer to 5 is the
     * console's number, never our pid. Asking it to pause would do nothing,
     * the driver would get EBUSY from video_cambia, and fb_map would map the
     * screen a second time. */
    if (console_grafica(5) != getpid()) { a.esito = -EBUSY; goto fine; }
    /* 0x0 = the boot mode (0.034, voce 184 step A: a driver that stops) */
    if ((q->larghezza == 0) != (q->altezza == 0) || q->larghezza > 0xFFFF || q->altezza > 0xFFFF) {
        a.esito = -EINVAL; goto fine;
    }
    memset(&m, 0, sizeof(m));
    m.larghezza = (unsigned short)q->larghezza;
    m.altezza   = (unsigned short)q->altezza;
    m.bit       = (unsigned char)q->x;
    m.hz        = (unsigned char)q->y;

    /* from here to fb_map the screen is not in our space: nothing draws
     * (one thread, and the messages wait on the shelf) */
    if (console_grafica(3) != 0) { a.esito = -errno; goto fine; }
    memset(&e, 0, sizeof(e));
    e.esito = -ETIMEDOUT;
    vp = (unsigned int)vid;
    if (ipc_send(vp, VID_MSG_MODO, &m, sizeof(m)) < 0) e.esito = -errno;
    else if (ipc_scegli(vid_esito_mio, &vp, &meta, &e, sizeof(e), 15000) < 0) e.esito = -ETIMEDOUT;
    console_grafica(4);

    nuovo = (unsigned char *)fb_map();
    if (nuovo == 0 || video_info(&v) != 0 || v.fisico == 0) {
        /* ! NO SCREEN TO DRAW ON: the card is in a mode the kernel cannot
         * map. Staying alive would draw into nothing; the login starts a
         * desktop again on whatever the console has. */
        log_seriale("wserver: dopo il cambio di modo lo schermo non si mappa piu': esco");
        console_grafica(2);
        exit(3);
    }
    g_schermo = nuovo;
    a.esito = e.esito;
    if (v.larghezza != g_fb_w || v.altezza != g_fb_h || v.passo != g_fb_passo ||
        v.bit != g_fb_bit)
        schermo_nuovo(&v);
    else {
        if (!g_ombra) g_fb = g_schermo;
        sporca_tutto();
    }
    a.larghezza = g_fb_w; a.altezza = g_fb_h; a.bit = g_fb_bit;
fine:
    if (a.larghezza == 0) { a.larghezza = g_fb_w; a.altezza = g_fb_h; a.bit = g_fb_bit; }
    (void)ipc_send(chi, WIN_MSG_SCHERMATO, &a, sizeof(a));
}

/* =============================================================================
 * telaio - WIN_MSG_TELAIO (wserver 0.020, voce 121): see win_proto.h.
 *
 * ! THE FRAME IT WAS CREATED WITH IS KEPT, and every change starts from it:
 * full screen, then no frame, then normal gives back the frame the program
 * asked for, not a mix. Title, border and grip go together; the grip would
 * be painted over the video.
 * ============================================================================= */
static void telaio(int idx, unsigned int modo)
{
    Finestra    *f;
    unsigned int via = WIN_ST_TITOLO | WIN_ST_BORDO | WIN_ST_RIDIM;
    int          prima = g_fuoco;

    if (idx < 0 || modo > WIN_TELAIO_NUDO) return;
    f = &g_fin[idx];
    if (!f->usata || f->padre || modo == f->telaio) return;
    if (f->stile & (WIN_ST_SFONDO | WIN_ST_SOPRA | WIN_ST_COMPARSA)) return;

    sporca_tutto();                         /* the frame, the taskbar, all of it */
    if (f->telaio == WIN_TELAIO_NORMALE) f->stile_vero = f->stile & via;
    if (g_trascino == idx) g_trascino = -1;
    if (g_ridim == idx) g_ridim = -1;

    if (modo == WIN_TELAIO_SCHERMO) {
        f->pieno_x = f->x; f->pieno_y = f->y;
        f->pieno_w = f->w; f->pieno_h = f->h;
        f->stile   &= ~via;
        f->telaio   = WIN_TELAIO_SCHERMO;
        f->sopra_da = g_prossimo_id - 1;
        if (f->ridotta) { f->ridotta = 0; f->stile |= WIN_ST_VISIBILE; }
        metti_e_misura(idx, 0, 0, g_fb_w, g_fb_h);
        in_cima(idx);                       /* the focus, and above the taskbar */
    } else {
        unsigned int era = f->telaio;

        f->telaio = modo;
        if (modo == WIN_TELAIO_NUDO) f->stile &= ~via;
        else f->stile = (f->stile & ~via) | f->stile_vero;
        if (era == WIN_TELAIO_SCHERMO)
            metti_e_misura(idx, f->pieno_x, f->pieno_y, f->pieno_w, f->pieno_h);
        riordina_sopra();
    }
    if (prima >= 0 && prima != g_fuoco && g_fin[prima].usata) sporca_barra(&g_fin[prima]);
    sporca_tutto();
    if (g_verboso)
        printf("wserver: la finestra %u ha il telaio %u (%ux%u a %u,%u)\n",
               f->id, f->telaio, f->w, f->h, f->x, f->y);
}

/* WIN_MSG_MUOVI (0.030, voce 168): the press inside the window becomes a
 * press on our own title bar (lati 0) or edge - the same state
 * mouse_agisci() sets, so the drag, the outline, the release and
 * WIN_MSG_POSTA are the ones every window has. */
static void muovi_chiesto(int idx, unsigned int lati)
{
    Finestra *f = &g_fin[idx];

    if (!(g_bottoni & MOUSE_BTN_SIN) || g_trascino >= 0 || g_ridim >= 0) return;
    if (f->padre || f->telaio == WIN_TELAIO_SCHERMO) return;
    if (lati & ~(unsigned int)(LATO_S | LATO_D | LATO_A | LATO_B)) return;

    /* its press is over: the release would come after the drag, and a
     * toolkit holding a button down misreads every click after it */
    if (g_giu_su == idx) {
        manda_evento(f, WIN_EV_MOUSE_SU, g_px, g_py, 0, g_mouse_mod);
        g_giu_su = -1;
    }
    f->massima = 0;
    if (lati) {
        g_ridim = idx;
        g_rlati = lati;
        g_rx = (int)f->x;
        g_ry = (int)f->y;
        g_rw = f->w;
        g_rh = f->h;
        g_r_px = g_px;
        g_r_py = g_py;
    } else {
        g_trascino = idx;
        g_tr_dx = g_px - (int)f->x;
        g_tr_dy = g_py - (int)f->y;
        g_tr_x  = (int)f->x;
        g_tr_y  = (int)f->y;
    }
    if (g_verboso)
        printf("wserver: la finestra %u si %s su richiesta\n", f->id, lati ? "ridimensiona" : "sposta");
}

static void distruggi(int idx)
{
    unsigned int k, j = 0;

    if (idx < 0) return;

    /* ! THE CHILDREN GO WITH THE PARENT (wserver 0.016): left behind they
     * would follow a parent that is not there, at its last place. */
    if (g_n_figlie && g_fin[idx].usata) {
        unsigned int id = g_fin[idx].id;

        for (k = 0; k < g_fin_posti; k++)
            if (g_fin[k].usata && g_fin[k].padre == id) distruggi((int)k);
        if (g_fin[idx].padre && g_n_figlie) g_n_figlie--;
    }

    /* What it covered is what changes — declared while it still exists. */
    if (g_fin[idx].usata && (g_fin[idx].stile & WIN_ST_VISIBILE))
        sporca_finestra(&g_fin[idx], g_fin[idx].x, g_fin[idx].y);

    if (g_fin[idx].zona_virt) shm_chiudi((void *)g_fin[idx].zona_virt);
    {
        /* The queue's memory stays with the slot, for the next window; the
         * title goes. */
        WinEvento   *coda  = g_fin[idx].coda;
        unsigned int posti = g_fin[idx].coda_posti;

        free(g_fin[idx].titolo);
        free(g_fin[idx].pzone);
        memset(&g_fin[idx], 0, sizeof(Finestra));
        g_fin[idx].coda       = coda;
        g_fin[idx].coda_posti = posti;
    }

    for (k = 0; k < g_n_ordine; k++)
        if (g_ordine[k] != (unsigned int)idx) g_ordine[j++] = g_ordine[k];
    g_n_ordine = j;
    if (g_trascino == idx) g_trascino = -1;
    if (g_ridim == idx) g_ridim = -1;
    if (g_giu_su == idx) g_giu_su = -1;

    /* ! CHI SE NE VA SI PORTA VIA IL FUOCO, e va ridato a qualcuno. Senza,
     * g_fuoco resterebbe l'indice di uno slot azzerato: i tasti finirebbero a
     * una finestra che non c'e' piu' — cioe' da nessuna parte, e chiudere un
     * editor renderebbe muto quello rimasto aperto. */
    if (g_fuoco == idx) {
        fuoco_ricalcola();
        if (g_fuoco >= 0) sporca_barra(&g_fin[g_fuoco]);
    }
}

/* -----------------------------------------------------------------------------
 * Le finestre dei client morti
 *
 * ! UN'APPLICAZIONE CHE ESCE NON DICE NIENTE AL SERVER, e non c'e' modo di
 * obbligarla: se muore per un errore non ha nemmeno la possibilita' di dirlo.
 * La sua finestra resta disegnata dov'era, con dentro l'ultima cosa che aveva
 * scritto — e chi la guarda ci clicca sopra e non capisce perche' non risponde.
 * Trovato provando il dialogo modale: dopo Ctrl+Q la shell dice «terminato» e
 * il rettangolo bianco dell'editor resta sullo schermo.
 *
 * ! SI CHIEDE AL KERNEL CHI E' VIVO, NON SI ASPETTA CHE ipc_send FALLISCA.
 * Aspettare l'errore vuol dire accorgersene solo quando c'e' qualcosa da
 * mandare, cioe' quando qualcuno clicca sul fantasma: la finestra sparirebbe
 * al primo clic, che e' PEGGIO di non farla sparire — sembrerebbe che il clic
 * abbia fatto qualcosa.
 *
 * ! GLI ZOMBIE CONTANO COME MORTI. Un processo uscito e non ancora raccolto dal
 * padre resta nell'elenco: e' li' solo perche' qualcuno legga il suo codice di
 * uscita, non ha piu' niente sullo schermo da difendere.
 *
 * ! E SE L'ELENCO NON CI STA, NON SI RACCOGLIE NIENTE. Un elenco troncato vuol
 * dire pid vivi che non risultano, cioe' finestre VIVE distrutte: il danno
 * peggiore possibile qui. Fra il non pulire e il pulire in base a un elenco di
 * cui non ci si fida, si non pulisce.
 * --------------------------------------------------------------------------- */
#define PROC_ZOMBIE     4
static void iscritti_togli_morti(const unsigned int *vivi, unsigned int n_vivi);
/* ! AS MANY AS THERE ARE (wserver 0.013). Every thread is a pid: Firefox
 * starts some 150, and on 24 October the list (64 then) overflowed and, by
 * the rule above, nothing was collected - the "loading" box, whose process
 * had exited, stayed on the screen for 3-4 minutes. 512 was the fix then;
 * since the kernel has no MAX_PROCESSES any more (0.282) a fixed number is
 * wrong again on a server with thousands of threads. The list grows by
 * doubling and is kept between calls. */
static void raccogli_morti(void)
{
    ProcInfo     v[PROCINFO_MAX_BATCH];
    static unsigned int *vivi = 0;
    static unsigned int  vivi_posti = 0;
    unsigned int n_vivi = 0, start = 0;
    int n, i, k;

    for (;;) {
        n = procinfo(v, PROCINFO_MAX_BATCH, start);
        if (n <= 0) break;

        for (i = 0; i < n; i++) {
            if (v[i].state == PROC_ZOMBIE) continue;
            if (n_vivi >= vivi_posti) {
                unsigned int  posti = vivi_posti ? vivi_posti * 2u : 256u;
                unsigned int *nuovo = (unsigned int *)realloc(vivi, posti * sizeof(unsigned int));

                if (!nuovo) return;     /* list incomplete: touch nothing */
                vivi = nuovo;
                vivi_posti = posti;
            }
            vivi[n_vivi++] = v[i].pid;
        }
        start += (unsigned int)n;
        if (n < PROCINFO_MAX_BATCH) break;
    }

    if (n_vivi == 0) return;        /* non ho saputo niente: non tocco niente */

    iscritti_togli_morti(vivi, n_vivi);

    if (g_occupato_pid) {           /* "busy" ends with whoever said it */
        for (k = 0; k < (int)n_vivi; k++) if (vivi[k] == g_occupato_pid) break;
        if (k == (int)n_vivi) g_occupato_pid = 0;
    }

    for (i = 0; i < (int)g_fin_posti; i++) {
        int vivo = 0;

        if (!g_fin[i].usata) continue;

        for (k = 0; k < (int)n_vivi; k++)
            if (vivi[k] == g_fin[i].pid) { vivo = 1; break; }

        if (!vivo) {
            if (g_verboso)
                printf("wserver: il pid %u non c'e' piu', tolgo la sua finestra\n",
                       g_fin[i].pid);
            distruggi(i);
        }
    }
}

/* Everything is ours here: this is the one place that reads the mailbox. */
/* =============================================================================
 * THE LIST FOR THE TASKBAR (see WIN_MSG_ELENCO in win_proto.h)
 *
 * ! IT IS REBUILT AND COMPARED AT EVERY LOOP, NOT SENT FROM EVERY PLACE THAT
 * CHANGES IT. Creation, death, title, minimize, restore, focus: six places
 * today, and the seventh added tomorrow would be the one that forgets. A
 * list of sixteen entries costs less to rebuild than a row of pixels, and
 * a comparison says exactly whether there is news.
 *
 * ! THE LAST SENT COPY CHANGES ONLY IF THE SEND WORKED. A full mailbox —
 * the taskbar busy drawing — makes the next loop try again, instead of
 * leaving the taskbar one change behind until the following one.
 * ============================================================================= */
/* ! EVERY SUBSCRIBER, NOT THE LAST ONE (wserver 0.013). Up to 0.012 there was
 * one: whoever asked last. A program that followed the list for itself took
 * it away from the taskbar, and when it exited the taskbar stayed frozen on
 * the last list it had seen - found with finestreprova, 29 October 2026.
 * Each subscriber has its own copy of what it was sent and its own place in
 * the sending; dead ones go with raccogli_morti. */
typedef struct {
    unsigned int  pid;
    WinVoce      *detta;        /* the list being sent, or last sent whole   */
    unsigned int  n_detta, posti;
    unsigned int  fatte;        /* entries of `detta` already in its mailbox */
    unsigned int  in_corso;     /* a list started and not finished           */
    unsigned int  nuovo;        /* just subscribed: send even if unchanged   */
} Iscritto;

static Iscritto     *g_iscr = 0;
static unsigned int  g_n_iscr = 0, g_iscr_posti = 0;

/* The list as it is now, rebuilt at every loop. */
static WinVoce     *g_voci = 0;
static unsigned int g_n_voci = 0, g_voci_posti = 0;

static unsigned int elenco_fai(void)
{
    unsigned int i, n = 0;

    if (g_voci_posti < g_fin_posti) {
        WinVoce *a = (WinVoce *)realloc(g_voci, g_fin_posti * sizeof(WinVoce));

        if (!a) return g_n_voci = 0;
        g_voci = a;
        g_voci_posti = g_fin_posti;
    }
    for (i = 0; i < g_fin_posti; i++) {
        const Finestra *f = &g_fin[i];
        WinVoce *v;

        /* (0.030) a window that took its frame off (WIN_TELAIO_NUDO: GTK's
         * headerbar) is still a window: its title bar is drawn by itself */
        if (!f->usata) continue;
        if (!(f->stile & WIN_ST_TITOLO) &&
            !(f->telaio == WIN_TELAIO_NUDO && (f->stile_vero & WIN_ST_TITOLO))) continue;
        if (f->stile & (WIN_ST_SFONDO | WIN_ST_SOPRA | WIN_ST_MODALE)) continue;
        if (!(f->stile & WIN_ST_VISIBILE) && !f->ridotta) continue;

        v = &g_voci[n++];
        memset(v, 0, sizeof(*v));
        v->id    = f->id;
        v->pid   = f->pid;
        v->stato = (f->ridotta ? WIN_VOCE_RIDOTTA : 0) |
                   ((int)i == g_fuoco ? WIN_VOCE_FUOCO : 0) |
                   (f->attenzione ? WIN_VOCE_ATTENZIONE : 0);
        strncpy(v->titolo, f->titolo ? f->titolo : "", WIN_TITOLO_LEN - 1);
    }

    /* Creation order: the slot index is not it (slots are reused), the id
     * is. Insertion sort: the list is almost always already in order. */
    for (i = 1; i < n; i++) {
        WinVoce t = g_voci[i];
        int j = (int)i - 1;

        while (j >= 0 && g_voci[j].id > t.id) { g_voci[j + 1] = g_voci[j]; j--; }
        g_voci[j + 1] = t;
    }
    return g_n_voci = n;
}

/* One piece starting at entry `da` of v[0..n): ELENCATA if it is the first,
 * SEGUE otherwise. The LAST piece is the one with fewer than WIN_ELENCO_MAX
 * entries - an empty one if the list is a multiple of it - so the toolkit
 * knows when it is whole (see win_proto.h). Returns the entries it carried,
 * or -1 if the mailbox would not take it. */
static int elenco_pezzo(unsigned int pid, const WinVoce *v, unsigned int n,
                        unsigned int da, unsigned int senza_attesa)
{
    WinElenco    el;
    unsigned int q = n - da;

    if (q > WIN_ELENCO_MAX) q = WIN_ELENCO_MAX;
    el.n = q;
    if (q) memcpy(el.v, &v[da], q * sizeof(WinVoce));
    if (ipc_send(pid, (da ? WIN_MSG_ELENCO_SEGUE : WIN_MSG_ELENCATA) |
                      (senza_attesa ? IPC_SENZA_ATTESA : 0u),
                 &el, (unsigned int)(sizeof(el.n) + q * sizeof(WinVoce))) < 0)
        return -1;
    return (int)q;
}

/* The whole list at once, to whoever asked for it once (WIN_MSG_ELENCO_UNA):
 * that one is waiting for the answer and reading it, so waiting is fine. */
static void elenco_invia_tutto(unsigned int pid)
{
    unsigned int fatte = 0;
    int          q;

    do {
        q = elenco_pezzo(pid, g_voci, g_n_voci, fatte, 0);
        if (q < 0) return;
        fatte += (unsigned int)q;
    } while (q == WIN_ELENCO_MAX);
}

/* ! TO A SUBSCRIBER, NEVER WAITING, AND GOING ON WHERE IT STOPPED. The
 * subscriber may be busy - finestreprova closing 40 windows sends 40
 * DISTRUGGI without reading - and a send that waits for its 4-place mailbox
 * froze the whole server ten seconds a piece, the screen with it. Without
 * waiting, a full mailbox only means �later�; and later goes on from the
 * piece that did not go, because starting again from the first, with 13
 * pieces and 4 places, would never end. If the list changes meanwhile, it
 * starts again with ELENCATA: the toolkit drops the half it had. */
static void elenco_a(Iscritto *s)
{
    int q;

    if (s->in_corso &&
        (s->n_detta != g_n_voci ||
         (g_n_voci && memcmp(s->detta, g_voci, g_n_voci * sizeof(WinVoce)) != 0)))
        s->in_corso = 0;                        /* changed: from the start */

    if (!s->in_corso) {
        if (!s->nuovo && s->n_detta == g_n_voci &&
            (g_n_voci == 0 || memcmp(s->detta, g_voci, g_n_voci * sizeof(WinVoce)) == 0))
            return;                             /* nothing new */
        if (s->posti < g_n_voci) {
            WinVoce *d = (WinVoce *)realloc(s->detta, g_voci_posti * sizeof(WinVoce));

            if (!d) return;
            s->detta = d;
            s->posti = g_voci_posti;
        }
        if (g_n_voci) memcpy(s->detta, g_voci, g_n_voci * sizeof(WinVoce));
        s->n_detta  = g_n_voci;
        s->fatte    = 0;
        s->in_corso = 1;
        s->nuovo    = 0;
    }

    do {
        q = elenco_pezzo(s->pid, s->detta, s->n_detta, s->fatte, 1);
        if (q < 0) return;                      /* full: the next loop */
        s->fatte += (unsigned int)q;
    } while (q == WIN_ELENCO_MAX);
    s->in_corso = 0;
}

static void elenco_manda(void)
{
    unsigned int i;

    if (!g_n_iscr) return;
    elenco_fai();
    for (i = 0; i < g_n_iscr; i++) elenco_a(&g_iscr[i]);
}

static void iscrivi(unsigned int pid)
{
    unsigned int i;

    for (i = 0; i < g_n_iscr; i++)
        if (g_iscr[i].pid == pid) { g_iscr[i].nuovo = 1; g_iscr[i].in_corso = 0; return; }
    if (g_n_iscr >= g_iscr_posti) {
        unsigned int posti = g_iscr_posti ? g_iscr_posti * 2u : 4u;
        Iscritto    *v = (Iscritto *)realloc(g_iscr, posti * sizeof(Iscritto));

        if (!v) return;
        g_iscr = v;
        g_iscr_posti = posti;
    }
    memset(&g_iscr[g_n_iscr], 0, sizeof(Iscritto));
    g_iscr[g_n_iscr].pid   = pid;
    g_iscr[g_n_iscr].nuovo = 1;
    g_n_iscr++;
}

/* Called by raccogli_morti with the pids alive. The order is kept: the first
 * subscriber is the taskbar, which gets WIN_MSG_SISTEMA. Its copy is freed
 * (with this allocator it is not given back, but it is the right thing). */
static void iscritti_togli_morti(const unsigned int *vivi, unsigned int n_vivi)
{
    unsigned int i = 0, k;

    while (i < g_n_iscr) {
        int vivo = 0;

        for (k = 0; k < n_vivi; k++)
            if (vivi[k] == g_iscr[i].pid) { vivo = 1; break; }
        if (vivo) { i++; continue; }
        free(g_iscr[i].detta);
        for (k = i + 1; k < g_n_iscr; k++) g_iscr[k - 1] = g_iscr[k];
        g_n_iscr--;
    }
}

/* Who gets Ctrl+Alt+Canc and the Windows key: the first subscriber still
 * there, the taskbar. 0 = nobody. */
static unsigned int barra_pid(void)
{
    return g_n_iscr ? g_iscr[0].pid : 0u;
}

static int tutto_mio(const IpcMessage *meta, void *dato)
{
    (void)meta; (void)dato;
    return IPC_MIO;
}

/* Returns 1 if it served a message, 0 if none came within `ms`.
 *
 * ! ms == IPC_SUBITO MEANS «ONLY WHAT IS ALREADY HERE», and it is why this
 * goes through ipc_scegli instead of ipc_recv_timeout: the PIT runs at
 * 100 Hz, so the shortest real timeout is a whole tick. Draining the queue
 * with a timeout paid up to 10 ms on the last, empty read of every loop. */
static int servi_messaggio(unsigned int ms)
{
    IpcMessage    meta;
    unsigned char buf[IPC_MSG_MAX_DATA];

    if (ipc_scegli(tutto_mio, 0, &meta, buf, sizeof(buf), ms) < 0) return 0;

    /* La risposta del mouse arriva nella stessa coda di tutto il resto: e'
     * qui che si distingue, e da nessun'altra parte. */
    if (meta.tipo == KBD_MSG_KEY) {
        unsigned int k = 0;
        if (meta.len >= sizeof(KbdTasto)) {
            KbdTasto t;
            memcpy(&t, buf, sizeof(t));
            kbd_tasto_lungo(&t);
        }
        else if (meta.len >= sizeof(k)) { memcpy(&k, buf, sizeof(k)); kbd_tasto(k); }
        else g_key_chiesta = 0;
        return 1;
    }

    if (meta.tipo == MOUSE_MSG_STATO) {
        MouseStato s;
        g_mouse_chiesto = 0;
        /* ! UN DRIVER DI PRIMA DELLA ROTELLA manda un messaggio piu' corto:
         * si accetta, e la rotella vale zero (kbd_proto.h). */
        if (meta.len >= MOUSE_STATO_VECCHIO) {
            memset(&s, 0, sizeof(s));
            memcpy(&s, buf, meta.len < sizeof(s) ? meta.len : sizeof(s));
            if (!s.dx && !s.dy && !s.dz && s.bottoni == g_bottoni) {
                g_mouse_vuoto = 1;
                g_mouse_vuoto_ms = uptime_ms();
            }
            mouse_stato(&s);
            comparse_chiudi();
            mouse_agisci();
            passaggio();
            rotella(s.dz);
        }
        return 1;
    }

    switch (meta.tipo) {
    case WIN_MSG_CREA:
        if (meta.len >= sizeof(WinCrea)) crea(meta.sender_pid, (WinCrea *)buf, meta.len);
        break;

    case WIN_MSG_CREA_FIGLIA:
        if (meta.len >= sizeof(WinCreaFiglia))
            crea_figlia(meta.sender_pid, (const WinCreaFiglia *)buf);
        break;

    case WIN_MSG_MOSTRA: {
        /* a child hidden or shown again, its id kept (win_proto.h) */
        const WinRegione *w = (const WinRegione *)buf;
        int idx;

        if (meta.len < sizeof(WinRegione)) break;
        idx = trova_id(w->id);
        if (idx < 0 || !g_fin[idx].padre || !suo(g_fin[idx].pid, meta.sender_pid)) break;
        segui_madri();
        if (w->x) g_fin[idx].stile |= WIN_ST_VISIBILE;
        else      g_fin[idx].stile &= ~WIN_ST_VISIBILE;
        sporca((int)g_fin[idx].x, (int)g_fin[idx].y, (int)g_fin[idx].w, (int)g_fin[idx].h);
        break;
    }

    /* =====================================================================
     * ! SI SPEGNE LA SCRIVANIA, e non e' la crocetta di una finestra.
     *
     * Fino a oggi «Esci» dal program manager chiudeva solo la scrivania e
     * lasciava acceso il server: la ragione scritta in pm.c era che il server
     * e' di chi lo ha avviato e poteva avere altre finestre aperte. Vera in
     * astratto; in pratica lasciava una macchina con la grafica accesa e
     * nessuno dentro, e per spegnerla davvero bisognava sapere cosa uccidere.
     *
     * ! ALLE APPLICAZIONI SI CHIEDE, NON LE SI UCCIDE. Va a ognuna lo stesso
     * WIN_EV_CHIUDI della crocetta — un messaggio che sanno gia' gestire —
     * cosi' chi ha qualcosa da salvare fa in tempo. Poi si aspetta: chi se ne
     * va libera la sua finestra, e `raccogli_morti` se ne accorge.
     *
     * ! E SI ASPETTA UN TEMPO DICHIARATO, non «finche' non sono uscite tutte».
     * Un'applicazione bloccata non deve poter tenere accesa la grafica per
     * sempre: dopo il tempo si va avanti lo stesso, e chi resta se lo porta
     * via la fine del server.
     * ===================================================================== */
    case WIN_MSG_SPEGNI: {
        int n, giri;

        log_seriale("wserver: spegnimento chiesto");

        /* Nell'elenco del server ci sono SOLO finestre di primo livello: i
         * controlli del toolkit vivono dentro il client e non si registrano
         * qui. Quindi ognuna di queste e' un'applicazione da avvisare. */
        for (n = 0; n < (int)g_fin_posti; n++)
            if (g_fin[n].usata && !g_fin[n].padre)
                manda_evento(&g_fin[n], WIN_EV_CHIUDI, 0, 0, 0, 0);

        for (giri = 0; giri < 100; giri++) {
            int vive = 0;

            for (n = 0; n < 16 && servi_messaggio(IPC_SUBITO); n++) { }
            raccogli_morti();

            for (n = 0; n < (int)g_fin_posti; n++)
                if (g_fin[n].usata) vive++;
            if (vive == 0) break;

            usleep(20000);
        }

        /* ! PRIMA SI RIMETTE LO SCHERMO, POI SI DICE CHE LA GRAFICA E'
         * FINITA.
         *
         * ! ONESTA': QUESTA NON E' LA CORREZIONE DEL GUASTO DEL 26 AGOSTO.
         * I colori casuali dopo l'uscita venivano dal PMM (vedi pmm_init,
         * Passo 1). Questa e' una finestra trovata mentre lo si cercava, e
         * chiusa perche' era aperta — non perche' si sia vista sbattere.
         *
         * `console_grafica(2)` non e' una pulizia: e' il SEGNALE che gli
         * altri aspettano. `exwin --attendi` interroga `console_grafica(0)`
         * ogni mezzo secondo apposta per accorgersene, e appena se ne accorge
         * chiama `console_switch()` — cioe' ridisegna una console intera.
         * Dandogli il segnale prima del ripristino lo si invitava a farlo
         * mentre la scheda stava cambiando modalita' sotto di lui.
         *
         * Dopo `modo_testo()` lo schermo e' gia' testo e la console e' gia'
         * ridisegnata: chi arriva adesso, arriva a cose fatte. */
        if (!g_resta) modo_testo();
        console_grafica(2);     /* la console non e' piu' della grafica */
        log_seriale("wserver: spento");
        exit(0);
    }

    case WIN_MSG_DISTRUGGI: {
        WinRegione *w = (WinRegione *)buf;
        int idx;
        if (meta.len < sizeof(WinRegione)) break;
        idx = trova_id(w->id);
        /* ! SI CONTROLLA CHE SIA SUA. Senza, un processo qualunque potrebbe
         * chiudere le finestre di un altro conoscendone il numero — e i
         * numeri sono piccoli e consecutivi. */
        if (idx >= 0 && suo(g_fin[idx].pid, meta.sender_pid)) distruggi(idx);
        break;
    }

    case WIN_MSG_SPOSTA: {
        WinRegione *w = (WinRegione *)buf;
        int idx;
        if (meta.len < sizeof(WinRegione)) break;
        idx = trova_id(w->id);
        if (idx >= 0 && suo(g_fin[idx].pid, meta.sender_pid)) {
            /* Where it was and where it is: nothing else changed. The old
             * one first, or the old frame stays painted (see the drag). */
            sporca_finestra(&g_fin[idx], g_fin[idx].x, g_fin[idx].y);
            if (g_fin[idx].padre) {
                /* a child: x, y in the parent, the screen follows */
                g_fin[idx].rx = w->x;
                g_fin[idx].ry = w->y;
                segui_madri();
            } else {
                g_fin[idx].x = w->x;
                g_fin[idx].y = w->y;
            }
            sporca_finestra(&g_fin[idx], g_fin[idx].x, g_fin[idx].y);
        }
        break;
    }

    /* ! LA MISURA LA PUO' CHIEDERE ANCHE IL CLIENT, e non solo il mouse:
     * un'applicazione che carica un documento piu' grande sa quanto spazio le
     * serve meglio di chi guarda. Passa dalla stessa funzione del
     * trascinamento — due strade per la stessa cosa vorrebbero dire due modi
     * di sbagliarla.
     *
     * ! E QUI NON SI GUARDA WIN_ST_RIDIM: quel bit dice se il SERVER puo'
     * cambiare la misura sotto i piedi al client. Chiederla da soli e'
     * un'altra cosa, e chi la chiede sa gia' come rispondersi. */
    case WIN_MSG_MISURA: {
        WinRegione *w = (WinRegione *)buf;
        int idx;
        if (meta.len < sizeof(WinRegione)) break;
        idx = trova_id(w->id);
        if (idx >= 0 && suo(g_fin[idx].pid, meta.sender_pid) &&
            w->larghezza && w->altezza)
            ridimensiona(idx, w->larghezza, w->altezza);
        break;
    }

    case WIN_MSG_TITOLO: {
        WinTitolo *t = (WinTitolo *)buf;
        int idx;
        if (meta.len < sizeof(WinTitolo)) break;
        idx = trova_id(t->id);
        if (idx >= 0 && suo(g_fin[idx].pid, meta.sender_pid)) {
            (void)titolo_metti(&g_fin[idx], t->titolo,
                               meta.len - (unsigned int)__builtin_offsetof(WinTitolo, titolo));
            sporca_finestra(&g_fin[idx], g_fin[idx].x, g_fin[idx].y);
        }
        break;
    }

    case WIN_MSG_CHIUDI_ALTRE: {
        int n;

        log_seriale("wserver: chiudo le applicazioni degli altri");
        for (n = 0; n < (int)g_fin_posti; n++) {
            if (!g_fin[n].usata || g_fin[n].padre || suo(g_fin[n].pid, meta.sender_pid)) continue;
            if (g_fin[n].ridotta) ripristina(n);
            manda_evento(&g_fin[n], WIN_EV_CHIUDI, 0, 0, 0, 0);
        }
        break;
    }

    case WIN_MSG_MUOVI: {
        WinRegione *w = (WinRegione *)buf;
        int idx;
        if (meta.len < sizeof(WinRegione)) break;
        idx = trova_id(w->id);
        if (idx >= 0 && suo(g_fin[idx].pid, meta.sender_pid)) muovi_chiesto(idx, w->x);
        break;
    }

    case WIN_MSG_CHIUDI: {
        WinRegione *w = (WinRegione *)buf;
        int n;

        if (meta.len < sizeof(WinRegione)) break;
        for (n = 0; n < (int)g_fin_posti; n++) {
            if (!g_fin[n].usata || g_fin[n].padre) continue;
            if (w->id != 0 ? g_fin[n].id != w->id : g_fin[n].pid != (unsigned int)w->x) continue;
            if (g_fin[n].ridotta) ripristina(n);
            manda_evento(&g_fin[n], WIN_EV_CHIUDI, 0, 0, 0, 0);
        }
        break;
    }

    case WIN_MSG_ELENCO:
        iscrivi(meta.sender_pid);
        break;

    case WIN_MSG_ELENCO_UNA: {
        elenco_fai();
        elenco_invia_tutto(meta.sender_pid);
        break;
    }

    case WIN_MSG_ATTIVA:
    case WIN_MSG_RIDUCI: {
        WinRegione *w = (WinRegione *)buf;
        int idx;
        if (meta.len < sizeof(WinRegione)) break;
        idx = radice(trova_id(w->id));     /* a child: its top-level */
        if (idx < 0) break;
        /* ! A WINDOW BLOCKED BY ITS MODAL IS ACTIVATED BY SHOWING THE
         * MODAL, as a click on it does: restoring the owner and leaving the
         * question hidden behind would give a program that does not answer. */
        if (meta.tipo == WIN_MSG_ATTIVA) {
            int md = modale_di(g_fin[idx].pid);
            ripristina(idx);
            if (md >= 0 && md != idx) porta_su(md);
        } else {
            riduci(idx);
        }
        break;
    }

    case WIN_MSG_TELAIO: {
        WinRegione *w = (WinRegione *)buf;
        int idx;
        if (meta.len < sizeof(WinRegione)) break;
        idx = trova_id(w->id);
        if (idx >= 0 && suo(g_fin[idx].pid, meta.sender_pid)) telaio(idx, w->x);
        break;
    }

    case WIN_MSG_PUNTATORE: {
        WinRegione *w = (WinRegione *)buf;
        unsigned int forma;
        int idx;
        if (meta.len < sizeof(WinRegione)) break;
        forma = w->x < EX_CUR_COUNT || w->x == WIN_PUNT_NESSUNO ? w->x : EX_CUR_ARROW;
        if (w->id == 0) {
            if (forma == WIN_PUNT_NESSUNO) break;   /* never the whole screen */
            /* the whole screen: taken by one pid, given back only by it */
            if (forma != EX_CUR_ARROW) { g_occupato_pid = meta.sender_pid; g_occupato_forma = forma; }
            else if (g_occupato_pid == meta.sender_pid) g_occupato_pid = 0;
            break;
        }
        idx = trova_id(w->id);
        if (idx < 0 || !suo(g_fin[idx].pid, meta.sender_pid)) break;
        /* a child's shape is its top-level window's (sotto() sees those) */
        while (g_fin[idx].padre) {
            int m = trova_id(g_fin[idx].padre);
            if (m < 0) break;
            idx = m;
        }
        g_fin[idx].puntatore = forma;
        break;
    }

    case WIN_MSG_PUNTATORE_MISURA: {
        const WinRegione *w = (const WinRegione *)buf;
        if (meta.len < sizeof(WinRegione)) break;
        g_punt_scelta = (w->x == 32 || w->x == 48) ? w->x : 0;
        punt_misura();
        break;
    }

    case WIN_MSG_PUNTATORE_ZONE: {
        const WinPuntZone *t = (const WinPuntZone *)buf;
        WinPuntZona *nuove = 0;
        unsigned int n;
        int idx;
        if (meta.len < sizeof(WinPuntZone)) break;
        n = t->n;
        if (n > (meta.len - sizeof(WinPuntZone)) / sizeof(WinPuntZona))
            n = (meta.len - sizeof(WinPuntZone)) / sizeof(WinPuntZona);
        idx = trova_id(t->id);
        if (idx < 0 || !suo(g_fin[idx].pid, meta.sender_pid)) break;
        if (n) {
            nuove = (WinPuntZona *)malloc(n * sizeof(WinPuntZona));
            if (!nuove) break;              /* keep the old list */
            memcpy(nuove, buf + sizeof(WinPuntZone), n * sizeof(WinPuntZona));
        }
        free(g_fin[idx].pzone);
        g_fin[idx].pzone = nuove;
        g_fin[idx].pzone_n = n;
        break;
    }

    case WIN_MSG_PASSAGGIO: {
        WinRegione *w = (WinRegione *)buf;
        int idx;
        if (meta.len < sizeof(WinRegione)) break;
        idx = trova_id(w->id);
        if (idx >= 0 && suo(g_fin[idx].pid, meta.sender_pid))
            g_fin[idx].passaggio = (w->x != 0);
        break;
    }

    case WIN_MSG_FUOCO: {
        WinRegione *w = (WinRegione *)buf;
        int idx;
        if (meta.len < sizeof(WinRegione)) break;
        idx = trova_id(w->id);
        if (idx < 0 || !suo(g_fin[idx].pid, meta.sender_pid)) break;
        g_fin[idx].fuoco_chiesto = (w->x != 0);
        /* the answer comes at once, either way: no change may come for ages,
         * and a toolkit guessing "focused" blinks a caret in a window in
         * the back (exwin.so 0.043) */
        if (w->x && idx == fuoco_per_tasti()) {
            manda_evento(&g_fin[idx], WIN_EV_FUOCO, g_px, g_py, 0, 1);
            g_fuoco_detto = g_fin[idx].id;
        } else if (w->x) {
            manda_evento(&g_fin[idx], WIN_EV_FUOCO, g_px, g_py, 0, 0);
        }
        break;
    }

    case WIN_MSG_MASSIMIZZA: {
        WinRegione *w = (WinRegione *)buf;
        int idx;
        if (meta.len < sizeof(WinRegione)) break;
        idx = trova_id(w->id);
        if (idx < 0 || !suo(g_fin[idx].pid, meta.sender_pid)) break;
        if (g_fin[idx].padre || g_fin[idx].telaio == WIN_TELAIO_SCHERMO) break;
        if ((w->x != 0) != (g_fin[idx].massima != 0) && puo_ingrandirsi_da_se(&g_fin[idx])) {
            if (g_fin[idx].ridotta) ripristina(idx);    /* a minimized one comes back first */
            massimizza_sempre(idx);
        }
        break;
    }

    case WIN_MSG_SCHERMO_MODO: {
        WinRegione w;
        if (meta.len < sizeof(WinRegione)) break;
        memcpy(&w, buf, sizeof(w));
        schermo_modo(meta.sender_pid, &w);
        break;
    }

    case WIN_MSG_ATTENZIONE: {
        WinRegione *w = (WinRegione *)buf;
        int idx;
        if (meta.len < sizeof(WinRegione)) break;
        idx = trova_id(w->id);
        if (idx < 0 || !suo(g_fin[idx].pid, meta.sender_pid)) break;
        g_fin[idx].attenzione = (w->x != 0 && idx != fuoco_per_tasti());
        break;
    }

    case WIN_MSG_FOTO:
        if (meta.len >= sizeof(WinFoto)) foto(meta.sender_pid, (const WinFoto *)buf);
        break;

    case WIN_MSG_APPUNTI_METTI:
        if (meta.len >= sizeof(WinAppunti)) appunti_metti(meta.sender_pid, buf, meta.len);
        break;

    case WIN_MSG_APPUNTI_CHIEDI:
        if (meta.len >= sizeof(WinAppunti)) appunti_chiedi(meta.sender_pid, (const WinAppunti *)buf);
        break;

    case WIN_MSG_TASTI_GIU:
        tasti_giu_rispondi(meta.sender_pid);
        break;

    case WIN_MSG_TASTI: {
        WinRegione *w = (WinRegione *)buf;
        int idx;
        if (meta.len < sizeof(WinRegione)) break;
        idx = trova_id(w->id);
        if (idx >= 0 && suo(g_fin[idx].pid, meta.sender_pid))
            g_fin[idx].tasti = (w->x != 0);
        break;
    }

    case WIN_MSG_PRIMO: {
        WinRegione *w = (WinRegione *)buf;
        int idx;
        if (meta.len < sizeof(WinRegione)) break;
        idx = radice(trova_id(w->id));     /* a child: its top-level */
        if (idx >= 0 && suo(g_fin[idx].pid, meta.sender_pid)) porta_su(idx);
        break;
    }

    case WIN_MSG_AGGIORNA: {
        WinRegione *w = (WinRegione *)buf;
        int idx;

        /* Il client ha finito di disegnare. Componendo a ogni giro non c'e'
         * niente da fare: resta nel protocollo perche' quando ci sara' la
         * lista delle regioni sporche sara' QUESTO il messaggio che la
         * riempie, e cambiare il protocollo dopo costa piu' che prevederlo.
         *
         * ! MA LA MISURA CHE PORTA DENTRO E' GIA' UTILE OGGI: e' la ricevuta
         * di WIN_MSG_MISURATA. Un client che disegna dichiarando la misura
         * NUOVA ha per forza aperto la zona nuova — non c'e' altro modo di
         * saperla — e quindi il messaggio e' arrivato e non va ripetuto. Non
         * serve un messaggio in piu' per dire una cosa che si sa gia'. */
        if (meta.len < sizeof(WinRegione)) break;
        idx = trova_id(w->id);
        if (idx < 0 || !suo(g_fin[idx].pid, meta.sender_pid)) break;

        /* `-conta`: who asks, and how much. The count of frames says the
         * desktop is busy; this line says who keeps it busy. */
        if (g_conta) {
            char riga[112];
            sprintf(riga, "wserver: aggiorna finestra %u (PID %u, '%s') %ux%u a %u,%u",
                    w->id, meta.sender_pid, g_fin[idx].titolo,
                    w->larghezza, w->altezza, w->x, w->y);
            log_seriale(riga);
        }

        /* ! ONLY THIS WINDOW, NOT THE SCREEN. Here was sporca_tutto(): every
         * key typed in the editor, every tick of the clock repainted
         * 800x600 — 5 to 10 ms each on the Acer (@GRAFICA-SCATTI). The
         * pixels that changed are inside this window; what covers it is
         * repainted over it by componi(), which draws the whole stack
         * inside the clip. With the frame, because the title bar is drawn
         * by us and a window with WIN_ST_RIDIM has its grip in the client
         * area. */
        {
            Finestra *f = &g_fin[idx];

            /* ! AND A PIECE OF IT, WHEN THE CLIENT SAYS WHICH. The rectangle
             * was always in the message and always the whole window; since
             * the toolkit of 22 September 2026 a control that redrew only
             * itself (a line in a terminal) sends its own. Clipped here to
             * the window: the zone is shared and the numbers are the
             * client's. A client that sends the whole window, or something
             * that makes no sense, gets the whole window with its frame. */
            if (w->larghezza && w->altezza &&
                w->x < f->w && w->y < f->h &&
                (w->x || w->y || w->larghezza != f->w || w->altezza != f->h)) {
                unsigned int l = w->larghezza, a = w->altezza;

                if (l > f->w - w->x) l = f->w - w->x;
                if (a > f->h - w->y) a = f->h - w->y;
                sporca((int)(f->x + w->x), (int)(f->y + w->y), (int)l, (int)a);
            } else {
                sporca_finestra(f, f->x, f->y);
            }
        }

        if (w->larghezza == g_fin[idx].w && w->altezza == g_fin[idx].h)
            g_fin[idx].da_dire = 0;
        break;
    }

    default:
        break;
    }
    return 1;
}

/* -----------------------------------------------------------------------------
 * main
 * --------------------------------------------------------------------------- */
int main(int argc, char **argv)
{
    VideoInfo v;
    MmioZona  m;
    int i, chiesta = -1;

    /* =========================================================================
     * ! «-i» SI RISPONDE E SI ESCE, PRIMA DI QUALUNQUE ALTRA COSA.
     *
     * `hwconfig -d` sceglie quali driver installare provandoli uno per uno con
     * `-i`: si aspetta che ognuno dica cosa fa e ritorni. Fino al 17 agosto
     * 2026 wserver non conosceva quel flag, lo ignorava, e PARTIVA PER DAVVERO
     * — e un server non esce mai. L'installazione dal CD si fermava li', dopo
     * aver gia' sostituito kernel e stage2: un disco a meta', e un log che
     * finiva con «wserver: entro nel ciclo» invece che con un errore.
     *
     * Non si e' mai visto installando dal floppy, che nel suo catalogo
     * wserver.drv non ce l'ha. E' bastato che l'installazione dal CD diventasse
     * una cosa che si prova.
     * ========================================================================= */
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-i") == 0) {
            printf("wserver: il server a finestre di EX-OS.\n");
            printf("         Nessuna periferica propria: usa il framebuffer\n");
            printf("         che ha impostato Stage 2. Serve solo a chi vuole\n");
            printf("         l'interfaccia grafica - si avvia con  exwin\n");
            return 0;
        }
    }

    /* ! CHI SIAMO E DOVE SIAMO, PRIMA DI DIRE QUALUNQUE COSA. Il primo
     * messaggio con lo schermo citava g_console mentre era ancora zero, e
     * diceva «console 0» di un processo che girava sulla 1: un numero
     * sbagliato dentro una diagnostica costa piu' di nessun numero, perche'
     * lo si crede. */
    {
        ConsoleInfo ci;

        g_mio_pid = (unsigned int)getpid();
        if (console_info(&ci) == 0) g_console = ci.mia;
    }

    log_seriale("wserver: sono partito");

    for (i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && argv[i][1] == 'v') g_verboso = 1;
        if (argv[i][0] == '-' && argv[i][1] == 't') g_forza_tastiera = 1;
        /* ! "-c" EXACTLY, NOT "ANYTHING STARTING WITH -c". It was matched on
         * the second letter, and when options starting with c arrived
         * (-conta, -contorno) the first one was taken for "-c" and ate the
         * next as its console number: `exwin -conta -contorno` ran without
         * the outline, silently. */
        if (strcmp(argv[i], "-c") == 0 && i + 1 < argc)
            chiesta = atoi(argv[++i]);
    }

    /* ! -c N: SI RIPARTE SU UN'ALTRA CONSOLE, E POI SI ESCE.
     *
     * E' il modo di stare su una console tutta propria mentre su un'altra
     * continua a girare una shell — con Alt+Fn si passa dall'una all'altra.
     * Una console non si puo' cambiare a se stessi: la si sceglie quando un
     * processo NASCE, ed e' per questo che serve rilanciarsi.
     *
     * ! E SI CONTROLLA DI NON ESSERCI GIA', o si rinascerebbe per sempre. */
    {
        ConsoleInfo ci;

        /* ! E L'AMBIENTE SI PASSA, o rinascere qui lo BUTTA VIA. `envp` nullo
         * non vuol dire «eredita»: nel kernel (syscall_impl.c) vuol dire
         * ambiente VUOTO, e al figlio resta solo il blocco [env] di
         * kernel.cfg. Siccome tutta la scrivania nasce da qui, l'effetto era
         * che un utente entrato come `tizio` — con `HOME=/home/tizio` messo da
         * login — vedeva `HOME=/` in ogni applicazione grafica, cioe' nessun
         * programma della scrivania sapeva dov'era la casa di chi lo stava
         * usando. Si e' visto quando il browser ha provato a tenersi la cache
         * in $HOME/.app/browser/cache e se l'e' ritrovata nella radice. */
        if (chiesta >= 0 && console_info(&ci) == 0 && ci.mia != (unsigned int)chiesta) {
            int pid = spawn_su_console(argv[0], argv, environ, 0, 0, chiesta);

            if (pid < 0) {
                printf("wserver: non riesco a nascere sulla console %d\n", chiesta);
                return 1;
            }
            printf("wserver: riparto sulla console %d (PID %d); "
                   "con Alt+F%d ci si va\n", chiesta, pid, chiesta + 1);
            return 0;
        }
    }

    if (video_info(&v) != 0) {
        log_seriale("wserver: video_info non risponde");
        printf("wserver: video_info non risponde\n");
        return 1;
    }
    if (v.larghezza == 0 || v.fisico == 0) {
        log_seriale("wserver: lo schermo e' in modo TESTO");
        printf("wserver: lo schermo e' in modo TESTO.\n");
        printf("         Scegli una risoluzione e riavvia:  /dev/svga.drv 800x600\n");
        return 1;
    }

    /* =====================================================================
     * ! SI CHIEDE fb_map(), NON PIU' mmio_map(), dal 17 agosto 2026.
     *
     * mmio_map mappa un indirizzo fisico QUALUNQUE scelto da chi chiama, e per
     * questo e' riservata a root: con i registri di un dispositivo si arriva
     * al DMA, e col DMA a tutta la RAM. Finche' bastava chiamarsi `.drv` per
     * ottenerla, un utente normale che eseguiva un driver possedeva la
     * macchina — i permessi sui file accanto a una porta che non chiedeva
     * niente.
     *
     * fb_map non prende argomenti: il framebuffer lo sa il kernel. Chi chiama
     * non puo' sbagliare indirizzo e chi attacca non puo' sceglierne uno. E'
     * anche cio' che permette a QUESTO server di girare senza privilegi —
     * cioe' alla grafica di esistere in multiutenza.
     * ===================================================================== */
    (void)m;
    g_fb = (unsigned char *)fb_map();
    if (g_fb == 0) {
        log_seriale("wserver: fb_map del framebuffer rifiutata");
        printf("wserver: non riesco a mappare il framebuffer (%s).\n",
               strerror(errno));
        printf("         Serve un modo grafico: /dev/svga.drv 800x600\n");
        return 1;
    }

    /* ! SI GUARDA UNA VOLTA SOLA, ALL'AVVIO. Chiedere CPUID a ogni riga
     * costerebbe piu' di quanto MMX faccia risparmiare. */
    g_mmx = mmx_c_e();

    /* =====================================================================
     * ! L'ACCELERATORE SI CERCA UNA VOLTA SOLA, E NON TROVARLO E' IL CASO
     * NORMALE.
     *
     * Su VESA, sul framebuffer generico, dentro QEMU — cioe' quasi sempre —
     * nessuno registra ACC_SERVIZIO, `ipc_lookup` rende un errore, e da li' in
     * poi si riempie con le primitive MMX qui sopra. Quel ramo non e' codice
     * di riserva tenuto per scrupolo: e' la strada che percorre la
     * stragrande maggioranza delle macchine.
     *
     * ! E NON SI RICERCA MAI PIU'. Un ipc_lookup dentro riempi() sarebbe una
     * ricerca per rettangolo — decine di migliaia al secondo — per una
     * risposta che non cambia: o il servizio c'e' dall'inizio, o non c'e'.
     *
     * ! SI DICE QUALE DELLE DUE STRADE SI E' PRESA, e non e' rumore: un
     * acceleratore che non si accende non da' nessun sintomo salvo essere
     * lento, ed e' proprio il genere di cosa di cui ci si accorge un mese
     * dopo. Una riga sola, all'avvio, che dice quale.
     * ===================================================================== */
    /* ! E SI DICE SUL SERIALE, NON CON printf. In modo grafico la console di
     * testo non la guarda nessuno: una riga stampata li' e' una riga che non
     * esiste. Le altre notizie d'avvio di questo server passano di li' per la
     * stessa ragione — vedi log_seriale() poco piu' sotto, per MMX. */
    g_acc = ipc_lookup(ACC_SERVIZIO);
    if (g_acc > 0) acc_collega(g_acc);
    else {
        g_acc = 0;
        log_seriale(g_mmx
            ? "wserver: nessun motore 2D, riempio da me con MMX"
            : "wserver: nessun motore 2D e niente MMX, riempio a 32 bit");
    }

    /* ! «-nommx» SPEGNE LA STRADA VELOCE, e non e' un'opzione per curiosi: la
     * strada di ripiego esiste per le macchine senza MMX, e su una macchina
     * CON MMX non verrebbe mai eseguita. Un codice che non si esegue mai e' un
     * codice di cui non si sa se funziona — e questo flag e' anche il modo di
     * provare che le due strade disegnano lo STESSO schermo, confrontando due
     * fotografie byte per byte. */
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-nommx") == 0) g_mmx = 0;
        if (strcmp(argv[i], "-conta") == 0) g_conta = 1;
        if (strcmp(argv[i], "-resta") == 0) g_resta = 1;
        if (strcmp(argv[i], "-contorno") == 0) g_tr_contorno = 1;
    }

    g_fb_passo = v.passo;
    g_fb_w     = v.larghezza;
    ex_cursor_size(v.larghezza > 1600 ? 48 : 32);      /* (0.024) until pm says */
    g_fb_h     = v.altezza;
    g_fb_bit   = v.bit;

    /* The shadow of the screen (see mostra). Without memory for it, or with
     * `-noombra`, we draw on the screen as before. */
    g_schermo = g_fb;
    {
        int vuole = 1;
        unsigned char *o;

        for (i = 1; i < argc; i++)
            if (strcmp(argv[i], "-noombra") == 0) vuole = 0;
        o = vuole ? (unsigned char *)malloc(g_fb_passo * g_fb_h) : 0;
        if (o) {
            memset(o, 0, g_fb_passo * g_fb_h);
            g_fb = o;
            g_ombra = 1;
            log_seriale("wserver: compongo in un'ombra in RAM e copio sullo schermo");
        } else {
            log_seriale("wserver: niente ombra, compongo direttamente sullo schermo");
        }
    }

    /* ! SULLA SERIALE, non con printf: questo processo gira su una console
     * sua, e un messaggio scritto li' non lo legge nessuno. E' lo stesso
     * motivo per cui esiste SYS_LOG. */
    log_seriale(g_mmx ? "wserver: MMX attivo, otto byte per volta"
                      : "wserver: MMX assente, quattro byte per volta");
    printf("wserver: schermo %ux%u a %u bit, framebuffer fisico 0x%x\n",
           g_fb_w, g_fb_h, g_fb_bit, v.fisico);
    {
        /* ! ANCHE SULLA SERIALE, perche' se giriamo su una console non
         * visibile la riga qui sopra non la legge nessuno. */
        char m[120];
        sprintf(m, "wserver: schermo %ux%u a %u bit, fb 0x%x, console %u",
                g_fb_w, g_fb_h, g_fb_bit, v.fisico, g_console);
        log_seriale(m);
    }

    win_nome_servizio(g_servizio, sizeof(g_servizio));

    if (ipc_register(g_servizio) < 0) {
        printf("wserver: ipc_register('%s') fallita - ce n'e' gia' uno?\n",
               g_servizio);
        return 1;
    }
    /* ! THE DESKTOP IS OF WHO STARTED IT (kernel 0.359, voce 111 4b): the
     * kernel refuses at ipc_send whoever is neither root nor this uid. Until
     * 0.358 any user found '<uid>:wserver' with ipc_lookup and opened windows
     * on somebody else's screen, or read its events. */
    ipc_filtro(IPC_FILTRO_MIO);

    {
        g_kbd_pid = ipc_lookup(KBD_SERVICE_NAME);
        if (g_kbd_pid < 0)
            printf("wserver: !  servizio 'kbd' assente: niente tastiera\n");
        else if (!g_forza_tastiera)
            printf("wserver: la tastiera e' mia solo in primo piano "
                   "(console %u); con -t la prendo comunque\n", g_console);
    }

    mouse_trova();
    if (g_mouse_pid < 0)
        printf("wserver: !  nessun mouse: le finestre non si potranno muovere\n");

    g_px = (int)g_fb_w / 2;
    g_py = (int)g_fb_h / 2;

    printf("wserver: servizio '%s' attivo\n", g_servizio);
    /* ! DA QUI IN AVANTI QUESTA CONSOLE E' DELLA GRAFICA, e il kernel lo sa:
     * il driver di tastiera glielo chiede per decidere se Alt+F<ultima> porti
     * da qualche parte. Prima di adesso non lo era davvero — il framebuffer
     * poteva ancora non essere mappato — e dirlo prima avrebbe aperto la porta
     * su una stanza non ancora arredata.
     *
     * ! E NON SERVE DISDIRLA MORENDO MALE: il kernel ricontrolla che chi l'ha
     * presa sia ancora vivo, quindi un wserver ucciso libera la console da
     * solo. La si lascia comunque all'uscita pulita, perche' una cosa che si
     * puo' dire subito non si fa scoprire a qualcun altro. */
    console_grafica(1);

    log_seriale("wserver: servizio attivo, entro nel ciclo");

    /* ! THE LOOP SLEEPS ON THE MAILBOX, NOT ON A TIMER. Until 22 September
     * 2026 it was usleep(20000) plus a 5 ms read: at most 40 frames a second,
     * and every event waited on average 12 ms before being looked at. Now
     * everything that matters arrives as a message — the mouse (asked with
     * attendi = 1), the keys (READKEY), the clients — and the first one
     * wakes the loop at once.
     *
     * ! THE WAIT STILL HAS A LIMIT, ATTESA_MS, because two things are not
     * messages: whether our console is the visible one (kbd_giro asks the
     * kernel), and the periodic jobs below. They are timed by the clock,
     * not by counting loops, since a loop no longer has a fixed length.
     *
     * ! AND FRAMES HAVE A FLOOR, FOTOGRAMMA_MS. A client that redraws
     * without pause would otherwise make us compose as fast as it sends, and
     * steal the CPU from the very client we are drawing. Moves in between
     * are not lost: the mouse sums them, the dirty rectangle grows. */
#define ATTESA_MS      20u
#define FOTOGRAMMA_MS  10u
    for (;;) {
        static unsigned int raccolto_ms = 0, detto_ms = 0, fotogramma_ms = 0;
        static unsigned int contato_ms = 0, acc_ms = 0;
        unsigned int attesa = ATTESA_MS, ora;
        int n;

        mouse_chiedi();
        kbd_giro();

        /* Something to draw: wait no longer than the next frame is due. */
        if (g_sporco && g_visibile) {
            unsigned int passati = uptime_ms() - fotogramma_ms;

            attesa = (passati >= FOTOGRAMMA_MS) ? IPC_SUBITO
                                                : FOTOGRAMMA_MS - passati;
        }

        /* ! SI SVUOTA LA CODA, NON SE NE PRENDE UNO PER GIRO. Lasciarci
         * dentro dei messaggi vuol dire tenerla piena, e una mailbox piena
         * fa fallire chi ci scrive — che qui vuol dire perdere i tasti e,
         * peggio, farsi rimettere la console in cooked dal servizio 'kbd'.
         * Il tetto c'e' perche' un client impazzito non ci tenga fermi. */
        if (servi_messaggio(attesa))
            for (n = 1; n < 16 && servi_messaggio(IPC_SUBITO); n++) { }

        svuota_code();
        fuoco_avvisa();

        ora = uptime_ms();

        /* ! UNA VOLTA AL SECONDO, NON A OGNI GIRO: procinfo e' una syscall
         * che copia una tabella, per una cosa che cambia quando
         * un'applicazione si chiude e non ha fretta. */
        if (ora - raccolto_ms >= 1000u) { raccolto_ms = ora; raccogli_morti(); }
        if (ora - acc_ms >= 2000u) { acc_ms = ora; acc_controlla(); }   /* 0.033 */

        elenco_manda();

        /* ! LA NOTIZIA DEL CAMBIO DI ZONA SI RIPETE FINCHE' NON ARRIVA,
         * cinque volte al secondo: piu' spesso la mailbox del client la si
         * riempirebbe con la cura stessa. Il perche' per esteso sta sopra
         * ridimensiona(). */
        if (ora - detto_ms >= 200u) {
            detto_ms = ora;
            for (n = 0; n < (int)g_fin_posti; n++) {
                if (!g_fin[n].usata || !g_fin[n].da_dire) continue;

                g_fin[n].da_dire--;
                if (g_fin[n].da_dire) dire_misura(&g_fin[n]);
                else if (g_verboso)
                    printf("wserver: la finestra %u non ha mai preso la misura "
                           "nuova: smetto di dirglielo\n", g_fin[n].id);
            }
        }

        punt_aggiorna(ora);

        if (g_sporco && g_visibile && ora - fotogramma_ms >= FOTOGRAMMA_MS) {
            fotogramma_ms = ora;
            componi();
        }

        /* `-conta`: once a second, on the SERIAL line only. A printf here
         * would go to our own console — the one the desktop is drawn on —
         * and scroll text over the windows (see @EXWIN-LOG). A quiet second
         * says nothing: the silence is the measure of an idle desktop. */
        if (g_conta && ora - contato_ms >= 1000u) {
            contato_ms = ora;
            if (g_conta_fot) {
                char riga[96];

                sprintf(riga, "wserver: %u fotogrammi, %u pixel al secondo",
                        g_conta_fot, g_conta_px);
                log_seriale(riga);
            }
            g_conta_fot = 0;
            g_conta_px = 0;
        }
    }
}
