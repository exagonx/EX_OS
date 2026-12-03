/* =============================================================================
 * exwin/bin/term/term.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Il terminale in finestra
 *
 *     /exwin/bin/term              apre una shell in una finestra
 *     /exwin/bin/term /bin/gfedit  apre quel programma invece della shell
 *
 * ! E' QUASI TUTTO NEL TOOLKIT, e questo file e' quello che ci sta intorno. Il
 * controllo «terminale» di ExWin apre due pipe, avvia il programma, fa l'eco
 * di cio' che si batte e disegna la griglia: qui c'e' una finestra della
 * misura giusta e la decisione di cosa fare quando il programma esce.
 *
 * ! LA SHELL GIRA SU UNA PIPE, NON SUL tty DELLA CONSOLE, ed e' tutto il punto
 * del terminale in finestra. Una shell che legge il descrittore 0 della
 * console si contende la tastiera con chiunque altro stia su quella console;
 * dietro una pipe quella domanda non esiste — i tasti li da' il server alla
 * finestra col fuoco, e da li' vanno nella pipe di QUELLA shell. E' cosi' che
 * se ne possono aprire due senza che si disturbino.
 * ============================================================================= */

#include "libc.h"
#include "exwin.h"
#include "exdlg.h"
#include "exinfo.h"

/* +0.001 a ogni modifica: `term -version` la stampa. Vedi EX_VERSIONE in libc.h. */
#define VERSIONE_APP "0.003"   /* 0.003: term programma argomenti... (ex_terminal_create, voce 146) */
EX_VERSIONE("term", VERSIONE_APP);

/* ! LA FINESTRA E' UN MULTIPLO ESATTO DELLA CELLA. Il font e' 8x16 e il
 * controllo calcola le colonne come larghezza/8 e le righe come altezza/16:
 * una misura qualunque lascerebbe una striscia nera in fondo e a destra, che
 * sembra un difetto di disegno e invece e' aritmetica. 80x25 celle. */
#define COLONNE     80
#define RIGHE       25
#define CAR_W       8
#define CAR_H       16

#define AREA_W      (COLONNE * CAR_W)   /* 640 */
#define AREA_H      (RIGHE * CAR_H)     /* 400 */
#define BORDO       2

/* ! LA BARRA DEI MENU SI PAGA IN ALTEZZA, e il conto va fatto qui: il toolkit
 * la mette in cima e larga quanto la finestra, ma NON restringe l'area del
 * client — chi scrive il programma deve lasciarle il posto. Venti pixel sono
 * MENU_BARRA_H di lib/exwin/exwin.c. */
#define MENU_H      20

#define FIN_W       (AREA_W + BORDO * 2)
#define FIN_H       (AREA_H + BORDO * 2 + MENU_H)

static ExWindow g_f;
static ExWindow g_t;                  /* il controllo «terminale» */
static const char *g_prog = "/bin/sh";
static char *const *g_argv;          /* term prog arg...: the program with its arguments */

#define ID_INFO   1

static long proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    switch (msg) {
    case EXM_CLOSE:
        ex_quit(0);
        return 0;

    /* =====================================================================
     * ! LA GRIGLIA SI ARROTONDA ALLA CELLA, E NON E' PIGNOLERIA. Il font e'
     * 8x16: un'area larga 645 pixel fa 80 colonne e avanza una striscia nera
     * di 5 pixel a destra, che sembra un difetto di disegno e invece e'
     * aritmetica. Si tira l'angolo dove si vuole e la griglia prende la misura
     * intera piu' vicina, sotto.
     *
     * ! E LA MISURA CHE ARRIVA E' QUELLA CONCESSA, non quella chiesta: se il
     * server ha stretto la finestra perche' non ci stava nello schermo, e'
     * questa la sola misura da cui partire. Leggerla da lp e non dal proprio
     * ricordo e' la differenza fra un terminale giusto e uno che disegna fuori
     * dalla propria zona di pixel.
     * ===================================================================== */
    case EXM_SIZE: {
        int w = EX_X(lp) - BORDO * 2;
        /* ! LA BARRA DEI MENU VA TOLTA ANCHE QUI, e dimenticarlo si vede solo
         * ridimensionando: la griglia crescerebbe di venti pixel oltre il
         * bordo di sotto, cioe' una riga e un quarto disegnata fuori. */
        int h = EX_Y(lp) - BORDO * 2 - MENU_H;

        w = (w / CAR_W) * CAR_W;
        h = (h / CAR_H) * CAR_H;
        if (w < CAR_W * 20) w = CAR_W * 20;
        if (h < CAR_H * 4)  h = CAR_H * 4;

        ex_resize(g_t, w, h);
        return 0;
    }

    /* ! QUANDO IL PROGRAMMA DENTRO ESCE, SI CHIUDE ANCHE LA FINESTRA. E'
     * l'unica risposta che non mente: una finestra di terminale intorno a una
     * shell morta accetta i tasti, li mostra nella griglia e non risponde —
     * sembra bloccata mentre e' semplicemente vuota. Battere `exit` in una
     * shell chiude il terminale, come su qualunque altro sistema. */
    case EXM_COMMAND:
        if (wp == ID_INFO) {
            char t[512];

            exinfo_testo(t, sizeof(t), "Terminale", VERSIONE_APP,
                         "Una console di EX-OS dentro una finestra.  Il testo, "
                         "la griglia e i tasti sono del controllo terminale; "
                         "qui dentro c'e' solo avviare il programma e chiudere "
                         "quando esce.");
            ex_dlg_avviso("Informazioni su", t);
        }
        return 0;

    case EXM_TERM_EXITED:
        printf("term: %s e' uscito, chiudo la finestra\n", g_prog);
        ex_quit(0);
        return 0;
    }

    return ex_default_proc(f, msg, wp, lp);
}

int main(int argc, char **argv)
{
    ExMsg        m;
    ExWindow   t;
    unsigned int sw = 0, sh = 0;
    int          x, y;
    char         titolo[96];

    if (argc >= 2) g_prog = argv[1];
    if (argc >= 3) g_argv = argv + 1;   /* argv ends with 0, as spawn wants */

    /* ! LA POSIZIONE LA SCEGLIE IL SERVER, dal 18 agosto 2026. Qui c'era «in
     * mezzo allo schermo», con accanto scritto che due terminali si sarebbero
     * sovrapposti esattamente: era vero, e restava vero. Il server li mette a
     * cascata perche' e' l'unico a sapere quante finestre ci sono gia'. */
    ex_screen_size(&sw, &sh);
    x = EX_AUTO;
    y = EX_AUTO;
    (void)sw; (void)sh;

    /* ! IL TRATTINO E' QUELLO CORTO, ED E' UNA REGOLA NON UN GUSTO. Il font
     * del server e' a 256 caratteri, uno per byte: una stringa in UTF-8 esce a
     * schermo come i suoi byte, e il trattino lungo diventava «ZCO». Nei
     * commenti si scrive come si vuole; in cio' che va a schermo, ASCII. */
    sprintf(titolo, "Terminale - %s", g_prog);

    /* ! EX_RESIZABLE SI CHIEDE, e chi lo chiede si impegna a gestire EXM_SIZE:
     * senza quella risposta la griglia resterebbe 80x25 dentro una finestra
     * grande il doppio. Vedi exwin.h accanto allo stile. */
    g_f = ex_create("window", titolo,
                  EX_CAPTION | EX_BORDER | EX_CLOSEBOX | EX_RESIZABLE,
                  x, y, FIN_W, FIN_H, 0, 0, proc);
    if (g_f == 0) {
        printf("term: il server a finestre non risponde.\n");
        printf("      Avvialo con:  exwin\n");
        return 1;
    }

    {
        ExWindow menu = ex_menu_bar(g_f);

        ex_menu_add_item(menu, "Info", "Informazioni su", ID_INFO);
    }

    /* ! IL TITOLO DEL CONTROLLO E' IL PROGRAMMA DA AVVIARE, non un'etichetta:
     * e' la convenzione del controllo «terminale», ed e' scritta in exwin.h
     * accanto all'elenco delle classi. */
    if (g_argv)
        g_t = ex_terminal_create(g_argv, EX_CHILD,
                                 BORDO, BORDO + MENU_H, AREA_W, AREA_H, g_f, 0);
    else
        g_t = ex_create("terminal", g_prog, EX_CHILD,
                      BORDO, BORDO + MENU_H, AREA_W, AREA_H, g_f, 0, 0);
    t = g_t;
    if (t == 0) {
        printf("term: non riesco ad avviare %s nella finestra\n", g_prog);
        ex_destroy(g_f);
        return 1;
    }

    ex_default_proc(g_f, EXM_PAINT, 0, 0);
    ex_update(g_f);

    printf("term: %s aperto in una finestra %dx%d (%d colonne per %d righe)\n",
           g_prog, FIN_W, FIN_H, COLONNE, RIGHE);

    while (ex_get_message(&m)) ex_dispatch(&m);
    return 0;
}

/* =============================================================================
 * QUELLO CHE MANCA, DICHIARATO
 *
 * ! NIENTE Ctrl+C, e non e' una dimenticanza: mandare un segnale attraverso
 * una pipe non si puo'. Finche' non c'e' un modo di chiedere al kernel
 * «interrompi quel processo», un programma avviato qui dentro si ferma solo
 * uscendo da se' — o chiudendo la finestra, che lo lascia orfano.
 *
 * ! NIENTE CRONOLOGIA NE' FRECCE. Dietro una pipe non esistono: le fa la line
 * discipline, e una pipe non ne ha nessuna. L'editing di riga lo fa il
 * controllo, e si ferma al Backspace.
 *
 * ! LA FINESTRA SI RIDIMENSIONA, dal 18 agosto 2026: si tira l'angolo in basso
 * a destra e le colonne cambiano davvero — anche per il programma dentro, che
 * la misura nuova la trova nel pty. Quello che NON si puo' ancora fare e'
 * accorgersene mentre si e' fermi ad aspettare: non c'e' un SIGWINCH, quindi un
 * programma a schermo pieno rilegge la misura quando gli pare — in pratica al
 * prossimo tasto. La shell lo fa al prompt.
 *
 * ! E IL TESTO NON SI RIMANDA A CAPO quando la finestra si stringe. Le righe
 * gia' scritte restano tagliate dov'erano: rifluirle vorrebbe dire tenere il
 * testo per righe logiche e non per celle, che e' un terminale diverso da
 * questo.
 * ============================================================================= */
