/* =============================================================================
 * exwin/bin/excell/excell.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * EXCell, the solitaire of the four free cells (voce 147, asked by the user on
 * 1 December 2026: "excell clone di freecell")
 *
 *     /exwin/bin/excell [-partita N] [-festa]
 *
 * Eight columns dealt face up, four free cells that hold one card each, four
 * foundations from ace to king. Columns build down in alternating colours;
 * an empty column takes any card. Cards are dragged with the mouse; a click
 * sends a card to a foundation, else to a column, else to a free cell.
 *
 * ! THE DEALS ARE NUMBERED, and number N is the deal every free-cell player
 * knows by that number (the public linear congruential shuffle of 1991: game
 * 1 starts JD 2D 9H JC 5D 7H 7C 5H). A number can be typed in, so a game can
 * be replayed or compared. Kept in $HOME/.exwin/config/excell.cfg with the
 * statistics.
 *
 * ! MORE CARDS THAN ONE MOVE TOGETHER, as long as free cells and empty columns
 * could carry them one by one: (free cells + 1) x 2^(empty columns), an empty
 * destination column not counted. The program does the shuffling, the
 * player sees one move.
 *
 * ! A CARD THAT NOTHING CAN NEED GOES HOME BY ITSELF: an ace, a two, or a
 * card whose value is at most one more than both foundations of the other
 * colour. Never one a player might still want to build on.
 *
 * -festa: the deal is solved at once and the victory plays (tools/
 * prova_festa.sh takes pictures of it); -partita N starts deal N.
 * ============================================================================= */

#include "libc.h"
#include "exwin.h"
#include "exdlg.h"
#include "exinfo.h"
#include "kbd_proto.h"
#include "exgioco.h"

#define VERSIONE_APP "0.001"
EX_VERSIONE("excell", VERSIONE_APP);

#define NOME_CFG  "excell"

#define CW        71
#define CH        96
#define GAP       12
#define TAV_W     (8 * CW + 9 * GAP)
#define TAV_H     520
#define STATO_H   20
#define RIGA_Y    10
#define COL_Y     (RIGA_Y + CH + 18)
#define PASSO_SU  24                /* offset of a card in a column */
#define SOGLIA    4                 /* pixels before a press becomes a drag */
#define PARTITE   1000000           /* deals 1 .. PARTITE */

enum { CELLA0 = 0, BASE0 = 4, COL0 = 8, N_PILE = 16 };

enum {
    ID_NUOVA = 1, ID_SCEGLI, ID_RICOMINCIA, ID_ANNULLA, ID_STAT, ID_ESCI,
    ID_ISTR, ID_INFO
};

typedef struct {
    signed char   c[N_PILE][52];
    unsigned char n[N_PILE];
    unsigned int  mosse;
} Stato;

static ExWindow g_f, g_menu;
static Tela     g_t, g_base;
static ExFont   g_font;
static Stato    g_s;
static unsigned int g_numero;       /* the deal being played */

#define STORIA_MAX 400
static Stato   *g_storia;
static int      g_nstoria;

static int      g_partite, g_vinte, g_serie, g_serie_max;
static unsigned int g_inizio_ms;    /* 0 = the clock has not started */
static unsigned int g_secondi;
static int      g_finita;

/* The press and the drag. */
static int g_premuto, g_tira;
static int g_da, g_da_i;
static int g_px, g_py, g_ox, g_oy, g_tx, g_ty;
static int g_rx0, g_ry0, g_rx1, g_ry1;

/* --- Places on the table --------------------------------------------------- */
static int pila_x(int p)
{
    if (p < COL0) return GAP + p * (CW + GAP);     /* cells 0..3, foundations 4..7 */
    return GAP + (p - COL0) * (CW + GAP);
}

static int pila_y(int p) { return p < COL0 ? RIGA_Y : COL_Y; }

/* Shorter offsets in a long column, so it never reaches the status bar. */
static int passo(int p)
{
    int n = g_s.n[p], spazio = TAV_H - STATO_H - 6 - COL_Y - CH;

    if (p < COL0 || n <= 1) return PASSO_SU;
    if ((n - 1) * PASSO_SU > spazio) return spazio / (n - 1) < 8 ? 8 : spazio / (n - 1);
    return PASSO_SU;
}

static int carta_y(int p, int i) { return p < COL0 ? RIGA_Y : COL_Y + i * passo(p); }

/* --- Rules ----------------------------------------------------------------- */
static int celle_vuote(void)
{
    int p, k = 0;
    for (p = CELLA0; p < BASE0; p++) if (!g_s.n[p]) k++;
    return k;
}

static int colonne_vuote(int tranne)
{
    int p, k = 0;
    for (p = COL0; p < N_PILE; p++) if (!g_s.n[p] && p != tranne) k++;
    return k;
}

/* How many cards one move can carry to `dest`. */
static int portata(int dest)
{
    return (celle_vuote() + 1) << colonne_vuote(dest);
}

/* From card i to the top: down by one, colours alternating? */
static int fila_buona(int p, int i)
{
    int k;
    for (k = i; k + 1 < g_s.n[p]; k++) {
        int a = g_s.c[p][k], b = g_s.c[p][k + 1];
        if (ROSSA(a) == ROSSA(b) || VALORE(a) != VALORE(b) + 1) return 0;
    }
    return 1;
}

static int si_prende(int p, int i)
{
    if (i < 0 || i >= g_s.n[p]) return 0;
    if (p >= BASE0 && p < COL0) return 0;          /* what is home stays home */
    if (p < COL0) return 1;                        /* a free cell: its one card */
    return fila_buona(p, i);
}

static int puo_andare(int carta, int dest, int quante)
{
    int n = g_s.n[dest], cima = n ? g_s.c[dest][n - 1] : -1;

    if (dest < BASE0) return quante == 1 && !n;
    if (dest < COL0) {
        if (quante != 1) return 0;
        if (!n) return VALORE(carta) == 0;
        return SEME(cima) == SEME(carta) && VALORE(cima) + 1 == VALORE(carta);
    }
    if (quante > portata(dest)) return 0;
    if (!n) return 1;
    return ROSSA(cima) != ROSSA(carta) && VALORE(cima) == VALORE(carta) + 1;
}

/* --- Deals ------------------------------------------------------------------ */
/* The numbered shuffle: a 31-bit LCG, card c = rank c/4, suit c%4 in the order
 * clubs, diamonds, hearts, spades; card k of the deck to column k % 8. */
static void distribuisci(unsigned int numero)
{
    static const int SEME_DA[4] = { 3, 2, 1, 0 };     /* C D H S -> fiori quadri cuori picche */
    unsigned int seme = numero;
    int t[52], i, j, x;

    memset(&g_s, 0, sizeof(g_s));
    for (i = 0; i < 52; i++) t[i] = 51 - i;
    for (i = 0; i < 51; i++) {
        seme = (seme * 214013u + 2531011u) & 0x7FFFFFFFu;
        j = 51 - (int)((seme >> 16) % (unsigned int)(52 - i));
        x = t[i]; t[i] = t[j]; t[j] = x;
    }
    for (i = 0; i < 52; i++) {
        int p = COL0 + i % 8, c = t[i];
        g_s.c[p][g_s.n[p]++] = (signed char)(SEME_DA[c % 4] * 13 + c / 4);
    }
}

/* --- History ---------------------------------------------------------------- */
static void ricorda(void)
{
    if (!g_storia) return;
    if (g_nstoria == STORIA_MAX) {
        memmove(g_storia, g_storia + 1, sizeof(Stato) * (STORIA_MAX - 1));
        g_nstoria--;
    }
    g_storia[g_nstoria++] = g_s;
}

static void avvia_orologio(void)
{
    if (!g_inizio_ms) g_inizio_ms = uptime_ms() - g_secondi * 1000u;
}

/* --- Drawing --------------------------------------------------------------- */
static void disegna_stato(void)
{
    char t[160], tempo[16];
    int  y = TAV_H - STATO_H;

    tela_sfuma(&g_t, 0, y, TAV_W, STATO_H, 0x1B5E31, 0x134A26);
    gioco_tempo_testo(tempo, g_secondi);
    snprintf(t, sizeof(t), "Partita n. %u    Mosse: %u    Tempo: %s",
             g_numero, g_s.mosse, tempo);
    tela_testo(&g_t, g_font, 8, y + 3, t, 0xE6F2E8);
    snprintf(t, sizeof(t), "Vinte %d su %d", g_vinte, g_partite);
    tela_testo(&g_t, g_font, TAV_W - 8 - ex_text_width(g_font, t), y + 3, t, 0xE6F2E8);
}

static void disegna_tavolo(int via, int via_i)
{
    int p, i;

    tela_sfuma(&g_t, 0, 0, TAV_W, TAV_H - STATO_H, 0x2E8B4A, 0x1D6B36);
    for (p = 0; p < COL0; p++) {
        int n = g_s.n[p];
        if (via == p) n = via_i;
        if (n) carta_disegna(&g_t, pila_x(p), RIGA_Y, g_s.c[p][n - 1]);
        else   carta_posto(&g_t, pila_x(p), RIGA_Y, p < BASE0 ? "" : "A");
    }
    for (p = COL0; p < N_PILE; p++) {
        int n = g_s.n[p];
        if (via == p) n = via_i;
        if (!g_s.n[p]) carta_posto(&g_t, pila_x(p), COL_Y, "");
        for (i = 0; i < n; i++) carta_disegna(&g_t, pila_x(p), carta_y(p, i), g_s.c[p][i]);
    }
    disegna_stato();
}

static void ridisegna(void)
{
    disegna_tavolo(-1, 0);
    tela_mostra(g_f, &g_t, 0, 0, TAV_W, TAV_H);
    gioco_annuncia(g_f, 1);
}

/* --- Moves ------------------------------------------------------------------ */
static void sposta(int da, int i, int a)
{
    int k, quante = g_s.n[da] - i;

    for (k = 0; k < quante; k++) g_s.c[a][g_s.n[a] + k] = g_s.c[da][i + k];
    g_s.n[a] = (unsigned char)(g_s.n[a] + quante);
    g_s.n[da] = (unsigned char)i;
    g_s.mosse++;
    avvia_orologio();
}

/* The top foundation value of a suit, -1 if empty. */
static int base_di(int seme)
{
    int p;
    for (p = BASE0; p < COL0; p++)
        if (g_s.n[p] && SEME(g_s.c[p][0]) == seme) return VALORE(g_s.c[p][g_s.n[p] - 1]);
    return -1;
}

/* Nobody can need this card any more: the two foundations of the other
 * colour are at most one below it. */
static int sicura(int carta)
{
    int v = VALORE(carta), s1, s2;

    if (v <= 1) return 1;
    if (ROSSA(carta)) { s1 = base_di(0); s2 = base_di(3); }   /* picche, fiori */
    else              { s1 = base_di(1); s2 = base_di(2); }   /* cuori, quadri */
    return s1 >= v - 1 && s2 >= v - 1;
}

static void a_casa_da_sole(void)
{
    int mosso = 1;

    while (mosso) {
        int p, b;
        mosso = 0;
        for (p = 0; p < N_PILE && !mosso; p++) {
            int n = g_s.n[p], carta;
            if ((p >= BASE0 && p < COL0) || !n) continue;
            carta = g_s.c[p][n - 1];
            if (!sicura(carta)) continue;
            for (b = BASE0; b < COL0; b++)
                if (puo_andare(carta, b, 1)) {
                    sposta(p, n - 1, b);
                    g_s.mosse--;                  /* the program's move, not the player's */
                    mosso = 1;
                    break;
                }
        }
    }
}

static int vinta(void)
{
    int p;
    for (p = BASE0; p < COL0; p++) if (g_s.n[p] != 13) return 0;
    return 1;
}

static void statistiche_salva(void)
{
    char t[300];

    snprintf(t, sizeof(t),
             "# EXCell: le partite. Le riscrive il programma.\n"
             "partite   = %d\nvinte     = %d\nserie     = %d\nserie_max = %d\n",
             g_partite, g_vinte, g_serie, g_serie_max);
    gioco_cfg_scrivi(NOME_CFG, t);
}

static void nuova(unsigned int numero);

/* The fifty-two cards from the foundations, where they lie. */
static void festeggia(void)
{
    FestaCarta fc[52];
    int p, i, n = 0;

    for (p = BASE0; p < COL0; p++)
        for (i = 0; i < g_s.n[p]; i++) {
            fc[n].carta = g_s.c[p][i];
            fc[n].x = pila_x(p);
            fc[n].y = RIGA_Y;
            n++;
        }
    /* the background: the table with the foundations empty */
    for (p = BASE0; p < COL0; p++) g_s.n[p] = 0;
    disegna_tavolo(-1, 0);
    for (p = BASE0; p < COL0; p++) g_s.n[p] = 13;
    festa(g_f, &g_t, FESTA_BOTTO, fc, n);
}

static void controlla_fine(void)
{
    char t[200], tempo[16];

    if (g_finita) return;
    a_casa_da_sole();
    if (!vinta()) return;

    g_finita = 1;
    g_vinte++;
    g_serie++;
    if (g_serie > g_serie_max) g_serie_max = g_serie;
    statistiche_salva();
    ridisegna();
    festeggia();
    ridisegna();
    gioco_tempo_testo(tempo, g_secondi);
    snprintf(t, sizeof(t), "Hai vinto la partita n. %u in %u mosse e %s.\n\nUn'altra partita?",
             g_numero, g_s.mosse, tempo);
    if (ex_dlg_conferma("EXCell", t, "Nuova partita", "Basta cosi'")) nuova(0);
    else ridisegna();
}

/* A click: a foundation, a column with cards, a free cell, an empty column. */
static int manda(int p, int i)
{
    int a, carta = g_s.c[p][i], quante = g_s.n[p] - i;

    if (quante == 1)
        for (a = BASE0; a < COL0; a++)
            if (puo_andare(carta, a, 1)) { ricorda(); sposta(p, i, a); return 1; }
    for (a = COL0; a < N_PILE; a++)
        if (a != p && g_s.n[a] && puo_andare(carta, a, quante)) { ricorda(); sposta(p, i, a); return 1; }
    if (quante == 1 && p >= COL0)
        for (a = CELLA0; a < BASE0; a++)
            if (!g_s.n[a]) { ricorda(); sposta(p, i, a); return 1; }
    /* a whole column to an empty one is no move at all */
    if (p >= COL0 && i == 0) return 0;
    for (a = COL0; a < N_PILE; a++)
        if (a != p && !g_s.n[a] && puo_andare(carta, a, quante)) { ricorda(); sposta(p, i, a); return 1; }
    return 0;
}

/* --- Hit testing ------------------------------------------------------------ */
static int dentro(int x, int y, int rx, int ry, int rw, int rh)
{
    return x >= rx && y >= ry && x < rx + rw && y < ry + rh;
}

static int trova(int x, int y, int *pila, int *ind)
{
    int p, i;

    for (p = 0; p < COL0; p++)
        if (dentro(x, y, pila_x(p), RIGA_Y, CW, CH)) { *pila = p; *ind = g_s.n[p] - 1; return 1; }
    for (p = COL0; p < N_PILE; p++) {
        if (x < pila_x(p) || x >= pila_x(p) + CW) continue;
        for (i = g_s.n[p] - 1; i >= 0; i--)
            if (dentro(x, y, pila_x(p), carta_y(p, i), CW, CH)) { *pila = p; *ind = i; return 1; }
        if (!g_s.n[p] && dentro(x, y, pila_x(p), COL_Y, CW, CH)) { *pila = p; *ind = -1; return 1; }
    }
    return 0;
}

static int destinazione(int mx, int my)
{
    int p, cx = g_tx + CW / 2, cy = g_ty + CH / 3;

    for (p = 0; p < N_PILE; p++) {
        int x = pila_x(p), y = pila_y(p), h = CH;
        if (p >= COL0 && g_s.n[p]) h = carta_y(p, g_s.n[p] - 1) - y + CH;
        if (dentro(cx, cy, x, y, CW, h) || dentro(mx, my, x, y, CW, h)) return p;
    }
    return -1;
}

/* --- The drag -------------------------------------------------------------- */
static void tira_disegna(void)
{
    int k, n = g_s.n[g_da] - g_da_i, ps = g_da >= COL0 ? passo(g_da) : 0;
    int x0 = g_tx, y0 = g_ty, x1 = g_tx + CW, y1 = g_ty + CH + (n - 1) * ps;
    int ux0, uy0, ux1, uy1;

    tela_copia(&g_t, g_rx0, g_ry0, &g_base, g_rx0, g_ry0, g_rx1 - g_rx0, g_ry1 - g_ry0, 0);
    for (k = 0; k < n; k++) carta_disegna(&g_t, g_tx, g_ty + k * ps, g_s.c[g_da][g_da_i + k]);

    ux0 = x0 < g_rx0 ? x0 : g_rx0;  uy0 = y0 < g_ry0 ? y0 : g_ry0;
    ux1 = x1 > g_rx1 ? x1 : g_rx1;  uy1 = y1 > g_ry1 ? y1 : g_ry1;
    tela_mostra(g_f, &g_t, ux0, uy0, ux1 - ux0, uy1 - uy0);
    gioco_annuncia(g_f, 0);
    g_rx0 = x0; g_ry0 = y0; g_rx1 = x1; g_ry1 = y1;
}

static void tira_inizia(void)
{
    g_tira = 1;
    disegna_tavolo(g_da, g_da_i);
    tela_copia(&g_base, 0, 0, &g_t, 0, 0, TAV_W, TAV_H, 0);
    g_rx0 = g_rx1 = g_tx;
    g_ry0 = g_ry1 = g_ty;
    tira_disegna();
}

static void mouse_giu(int x, int y, int doppio)
{
    int p, i;

    y -= GIOCO_MENU_H;
    if (g_finita || !trova(x, y, &p, &i)) return;
    if (doppio || !si_prende(p, i)) return;
    g_premuto = 1;
    g_tira = 0;
    g_da = p;
    g_da_i = i;
    g_px = x; g_py = y;
    g_tx = pila_x(p);
    g_ty = carta_y(p, i);
    g_ox = x - g_tx;
    g_oy = y - g_ty;
}

static void mouse_mosso(int x, int y)
{
    y -= GIOCO_MENU_H;
    if (!g_premuto) return;
    if (!g_tira) {
        if ((x - g_px) * (x - g_px) + (y - g_py) * (y - g_py) < SOGLIA * SOGLIA) return;
        tira_inizia();
    }
    g_tx = x - g_ox;
    g_ty = y - g_oy;
    tira_disegna();
}

static void mouse_su(int x, int y)
{
    int dest, quante;

    y -= GIOCO_MENU_H;
    if (!g_premuto) return;
    g_premuto = 0;
    if (!g_tira) {
        if (manda(g_da, g_da_i)) { ridisegna(); controlla_fine(); ridisegna(); }
        return;
    }
    g_tira = 0;
    dest = destinazione(x, y);
    quante = g_s.n[g_da] - g_da_i;
    if (dest >= 0 && dest != g_da && puo_andare(g_s.c[g_da][g_da_i], dest, quante)) {
        ricorda();
        sposta(g_da, g_da_i, dest);
    } else if (dest >= COL0 && dest != g_da && quante > portata(dest)) {
        char t[200];
        ridisegna();
        snprintf(t, sizeof(t), "Con le celle e le colonne libere di adesso si possono "
                 "spostare al massimo %d carte insieme, non %d.", portata(dest), quante);
        ex_dlg_avviso("EXCell", t);
    }
    ridisegna();
    controlla_fine();
    ridisegna();
}

/* --- Games ------------------------------------------------------------------ */
static void nuova(unsigned int numero)
{
    /* a game left with moves made and not won breaks the series */
    if (!g_finita && g_s.mosse > 0) { g_serie = 0; }
    g_numero = numero ? numero : 1u + caso_fino(PARTITE);
    distribuisci(g_numero);
    g_nstoria = 0;
    g_inizio_ms = 0;
    g_secondi = 0;
    g_premuto = g_tira = 0;
    g_finita = 0;
    g_partite++;
    statistiche_salva();
    a_casa_da_sole();
    ridisegna();
}

static void scegli(void)
{
    char v[32];
    unsigned int n;

    snprintf(v, sizeof(v), "%u", g_numero);
    if (!ex_dlg_chiedi("EXCell", "Il numero della partita (da 1 a 1000000):", "Gioca", v, sizeof(v))) {
        ridisegna();
        return;
    }
    n = (unsigned int)strtoul(v, NULL, 10);
    if (n < 1 || n > PARTITE) {
        ex_dlg_avviso("EXCell", "Il numero va da 1 a 1000000.");
        ridisegna();
        return;
    }
    nuova(n);
}

static void annulla(void)
{
    if (!g_nstoria || g_finita) return;
    g_s = g_storia[--g_nstoria];
    g_s.mosse++;
    ridisegna();
}

static void statistiche(void)
{
    char t[300];

    snprintf(t, sizeof(t), "Partite giocate: %d\nPartite vinte: %d\nPercentuale: %d%%\n"
             "Vittorie di fila: %d (la migliore: %d)",
             g_partite, g_vinte, g_partite ? g_vinte * 100 / g_partite : 0, g_serie, g_serie_max);
    ex_dlg_avviso("Statistiche", t);
}

static void informazioni(void)
{
    char t[640];

    exinfo_testo(t, sizeof(t), "EXCell", VERSIONE_APP,
                 "Il solitario delle quattro celle libere: otto colonne scoperte, "
                 "quattro celle e quattro basi dall'asso al re.");
    ex_dlg_avviso("Informazioni su", t);
}

static void istruzioni(void)
{
    ex_dlg_testo("Istruzioni di EXCell",
        "LO SCOPO\n"
        "Portare tutte le carte sulle quattro basi in alto a destra, una per seme, "
        "dall'asso al re.\n"
        "\n"
        "LE COLONNE\n"
        "Tutte le carte sono scoperte. Su una colonna una carta va sopra una di valore "
        "piu' alto di uno e di colore diverso: un 6 rosso su un 7 nero. Una colonna "
        "vuota prende qualunque carta.\n"
        "\n"
        "LE CELLE LIBERE\n"
        "Le quattro caselle in alto a sinistra tengono una carta ciascuna, per "
        "toglierla di mezzo.\n"
        "\n"
        "PIU' CARTE INSIEME\n"
        "Una fila ordinata si sposta in un colpo se le celle e le colonne libere "
        "basterebbero a spostarla una carta alla volta: (celle libere + 1) per 2 "
        "alla quante colonne vuote.\n"
        "\n"
        "IL MOUSE\n"
        "Si trascina una carta (o una fila) dove deve andare. Un clic la manda da "
        "sola: su una base, se puo', poi su una colonna, poi in una cella libera.\n"
        "Le carte che non possono piu' servire a nessuno vanno sulle basi da sole.\n"
        "\n"
        "LE PARTITE\n"
        "Ogni partita ha un numero, da 1 a 1000000: Partita > Scegli la partita... "
        "la rigioca. Quasi tutte si possono vincere.\n"
        "\n"
        "I TASTI\n"
        "F2 o Ctrl+N: nuova partita.  F3: scegli la partita.  Ctrl+Z: annulla "
        "l'ultima mossa.  Ctrl+Q: esci.");
}

static void esci(void) { statistiche_salva(); ex_quit(0); }

static int tasto(unsigned int wp)
{
    unsigned int c = wp & KBD_KEY_MASK;

    if (wp & KBD_MOD_CTRL) {
        switch (c | 32) {
        case 'n': nuova(0); return 1;
        case 'z': annulla(); return 1;
        case 'q': esci(); return 1;
        }
        return 0;
    }
    if (c == KBD_K_F(2)) { nuova(0); return 1; }
    if (c == KBD_K_F(3)) { scegli(); return 1; }
    return 0;
}

static long proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    switch (msg) {
    case EXM_CLOSE:
        esci();
        return 0;

    case EXM_PAINT:
        ex_default_proc(f, msg, wp, lp);
        if (g_tira) disegna_tavolo(g_da, g_da_i);
        else        disegna_tavolo(-1, 0);
        tela_mostra(f, &g_t, 0, 0, TAV_W, TAV_H);
        return 0;

    case EXM_TIMER:
        gioco_tempo(f);
        if (g_inizio_ms && !g_finita) {
            unsigned int s = (uptime_ms() - g_inizio_ms) / 1000u;
            if (s != g_secondi && !g_tira) {
                g_secondi = s;
                disegna_stato();
                tela_mostra(f, &g_t, 0, TAV_H - STATO_H, TAV_W, STATO_H);
                gioco_annuncia(f, 0);
            }
        }
        return EX_NO_REDRAW;

    case EXM_MOUSE_DOWN:
        mouse_giu(EX_X(lp), EX_Y(lp), 0);
        return EX_NO_REDRAW;
    case EXM_DOUBLE_CLICK:
        mouse_giu(EX_X(lp), EX_Y(lp), 1);
        return EX_NO_REDRAW;

    case EXM_MOUSE_MOVE: {
        ExMsg m2;
        int   x = EX_X(lp), y = EX_Y(lp), altro = 0;

        while (ex_peek_message(&m2)) {
            if (m2.msg == EXM_MOUSE_MOVE && m2.window == f) { x = EX_X(m2.lp); y = EX_Y(m2.lp); continue; }
            altro = 1;
            break;
        }
        mouse_mosso(x, y);
        if (altro) ex_dispatch(&m2);
        return EX_NO_REDRAW;
    }

    case EXM_MOUSE_UP:
        mouse_su(EX_X(lp), EX_Y(lp));
        return EX_NO_REDRAW;

    case EXM_COMMAND:
        switch (wp) {
        case ID_NUOVA:      nuova(0); break;
        case ID_SCEGLI:     scegli(); break;
        case ID_RICOMINCIA: g_partite--; nuova(g_numero); break;
        case ID_ANNULLA:    annulla(); break;
        case ID_STAT:       statistiche(); ridisegna(); break;
        case ID_ESCI:       esci(); break;
        case ID_ISTR:       istruzioni(); ridisegna(); break;
        case ID_INFO:       informazioni(); ridisegna(); break;
        }
        return 0;

    case EXM_KEY:
        if (tasto(wp)) return EX_NO_REDRAW;
        break;
    }
    return ex_default_proc(f, msg, wp, lp);
}

/* -festa: every card home, then the end of a won game as the player sees it. */
static void risolvi_subito(void)
{
    int s, v;

    memset(&g_s, 0, sizeof(g_s));
    for (s = 0; s < 4; s++)
        for (v = 0; v < 13; v++) g_s.c[BASE0 + s][g_s.n[BASE0 + s]++] = (signed char)(s * 13 + v);
    g_s.mosse = 52;
    controlla_fine();
}

int main(int argc, char **argv)
{
    ExMsg m;
    int   i, prova_festa = 0;
    unsigned int numero = 0;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-festa") == 0) prova_festa = 1;
        else if (strcmp(argv[i], "-partita") == 0 && i + 1 < argc) numero = (unsigned int)strtoul(argv[++i], NULL, 10);
    }
    if (numero > PARTITE) numero = 0;
    caso_semina();
    g_partite   = gioco_cfg_intero(NOME_CFG, "partite", 0);
    g_vinte     = gioco_cfg_intero(NOME_CFG, "vinte", 0);
    g_serie     = gioco_cfg_intero(NOME_CFG, "serie", 0);
    g_serie_max = gioco_cfg_intero(NOME_CFG, "serie_max", 0);

    if (!tela_crea(&g_t, TAV_W, TAV_H) || !tela_crea(&g_base, TAV_W, TAV_H)) {
        printf("excell: memoria insufficiente.\n");
        return 1;
    }
    g_storia = (Stato *)malloc(sizeof(Stato) * STORIA_MAX);
    carte_misura(CW, CH);
    g_font = ex_font_find(EX_FAMILY_SANS, 13, 0, 0);

    g_f = ex_create("window", "EXCell", EX_CAPTION | EX_BORDER | EX_CLOSEBOX,
                    EX_AUTO, EX_AUTO, TAV_W, GIOCO_MENU_H + TAV_H, 0, 0, proc);
    if (!g_f) {
        printf("excell: il server a finestre non risponde.\n");
        printf("        Avvialo con:  exwin\n");
        return 1;
    }

    g_menu = ex_menu_bar(g_f);
    ex_menu_add_item(g_menu, "Partita", "Nuova\tF2", ID_NUOVA);
    ex_menu_add_item(g_menu, "Partita", "Scegli la partita...\tF3", ID_SCEGLI);
    ex_menu_add_item(g_menu, "Partita", "Ricomincia la stessa", ID_RICOMINCIA);
    ex_menu_add_item(g_menu, "Partita", "Annulla la mossa\tCtrl+Z", ID_ANNULLA);
    ex_menu_add_item(g_menu, "Partita", "-", 0);
    ex_menu_add_item(g_menu, "Partita", "Statistiche", ID_STAT);
    ex_menu_add_item(g_menu, "Partita", "Esci\tCtrl+Q", ID_ESCI);
    ex_menu_add_item(g_menu, "Info", "Istruzioni", ID_ISTR);
    ex_menu_add_item(g_menu, "Info", "Informazioni su", ID_INFO);

    ex_default_proc(g_f, EXM_PAINT, 0, 0);
    ex_set_timer(g_f, 200);
    g_finita = 1;                       /* the first game breaks no series */
    nuova(numero);
    if (prova_festa) risolvi_subito();

    while (ex_get_message(&m)) ex_dispatch(&m);
    return 0;
}
