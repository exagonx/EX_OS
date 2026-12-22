/* =============================================================================
 * exwin/bin/exsnake/exsnake.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * EXSnake, the crystal snake (voce 191, asked by the user on 22 December 2026:
 * "snake il designe stile ex-os serpente di cristallo e cristalli di vari
 * colori che ne allungano e danno punti con forme varie")
 *
 *     /exwin/bin/exsnake [-dimostra] [-bordi]
 *
 * A snake of cut gems. Six kinds of crystal, each with its shape, colour,
 * points and length; the snake takes the colour of what it eats, one gem of
 * the body for each step it grew. The two rare ones melt after a while. Every
 * eight crystals the snake is faster and the points are worth more.
 *
 * ! THE RULES LIVE ON THE BOARD, THE MOTION IS ONLY DRAWN: the snake is a list
 * of cells that moves one cell at a time; between two moves every gem is drawn
 * part of the way from its cell to the next. What is seen is never late by
 * more than one cell, and the rules need no fractions.
 *
 * -dimostra: the program plays (also from the menu). -bordi: open edges.
 * tools/prova_giochi_nuovi.sh uses it.
 * ============================================================================= */
#include "libc.h"
#include "exwin.h"
#include "exdlg.h"
#include "exinfo.h"
#include "kbd_proto.h"
#include "forme.h"

#define VERSIONE_APP "0.001"
EX_VERSIONE("exsnake", VERSIONE_APP);
#define NOME_CFG "exsnake"

#define LW       760
#define LH       520
#define CX       26                 /* the board, in cells */
#define CY       16
#define LATO     28
#define X0       ((LW - CX * LATO) / 2)
#define Y0       (LH - CY * LATO - 14)
#define CELLE    (CX * CY)
#define FOTO_MS  33u
#define OGNI     8                  /* crystals eaten for a level */

enum { TITOLO, GIOCO, ROTTO, FINITA };
enum { ID_NUOVA = 1, ID_PAUSA, ID_BORDI, ID_DEMO, ID_RECORD, ID_ESCI, ID_ISTR, ID_INFO };
enum { SU, DES, GIU, SIN };

/* corners as angle (degrees) and radius (% of half a cell) */
typedef struct {
    const char    *nome;
    unsigned int   c;
    int            punti, cresce, peso;     /* peso: how often it comes */
    unsigned int   dura_ms;                 /* 0 = stays */
    int            n;
    short          a[10], r[10];
} Tipo;

static const Tipo g_tipi[] = {
    { "Rombo",     0x38C8FF, 10, 1, 34, 0,     4, { 0, 90, 180, 270 }, { 66, 100, 66, 100 } },
    { "Esagono",   0x48E08C, 20, 1, 26, 0,     6, { 30, 90, 150, 210, 270, 330 }, { 92, 92, 92, 92, 92, 92 } },
    { "Triangolo", 0xFFB838, 30, 2, 18, 0,     3, { 30, 150, 270 }, { 100, 100, 100 } },
    { "Ottagono",  0x7C80FF, 40, 2, 12, 0,     8, { 22, 67, 112, 157, 202, 247, 292, 337 }, { 92, 92, 92, 92, 92, 92, 92, 92 } },
    { "Stella",    0xFF60D0, 70, 3, 6,  9000,  10, { 270, 306, 342, 18, 54, 90, 126, 162, 198, 234 },
                                                   { 104, 50, 104, 50, 104, 50, 104, 50, 104, 50 } },
    { "Goccia",    0xFF4A50, 120, 4, 4, 6500,  7, { 270, 330, 15, 60, 120, 165, 210 }, { 108, 62, 76, 86, 86, 76, 62 } },
};
#define N_TIPI  ((int)(sizeof(g_tipi) / sizeof(g_tipi[0])))
#define N_CRIST 3

typedef struct { int cella, tipo; unsigned int nato; } Cristallo;     /* cella < 0: none */
typedef struct { float x, y, vx, vy, ang, gira, r, vita, tutta; unsigned int c; int n; } Scheggia;
#define N_SCHEGGE 420

static ExWindow     g_f, g_menu;
static Tela         g_t, g_fondo;
static Scena        g_s;
static ExFont       g_font, g_medio, g_grande;
static short        g_corpo[CELLE];             /* cells, 0 = the head */
static unsigned int g_colore[CELLE];            /* of each gem */
static short        g_lascia;                   /* the cell the tail left */
static unsigned char g_occ[CELLE];
static int          g_n, g_cresci, g_dir, g_coda[3], g_ncoda;
static unsigned int g_cresci_c;
static Cristallo    g_cr[N_CRIST];
static Scheggia     g_sch[N_SCHEGGE];

static int   g_stato = TITOLO, g_pausa, g_demo, g_bordi, g_via, g_riquadro;
static int   g_punti, g_record, g_livello, g_mangiati, g_serie;
static unsigned int g_ora, g_mangiato_ora, g_da;    /* the game's clock: pauses do not count */
static float g_avanti;                          /* 0..1 between two moves */
static char  g_scritta[32];                     /* "+30", floating */
static float g_sx, g_sy, g_svita;
static unsigned int g_sc;

/* --- The board ---------------------------------------------------------------- */
/* The cell next to c, or -1 past a closed edge. */
static int vicina(int c, int d)
{
    static const int dx[4] = { 0, 1, 0, -1 }, dy[4] = { -1, 0, 1, 0 };
    int x = c % CX + dx[d], y = c / CX + dy[d];

    if (g_bordi) { x = (x + CX) % CX; y = (y + CY) % CY; }
    else if (x < 0 || y < 0 || x >= CX || y >= CY) return -1;
    return y * CX + x;
}

static void cristallo_nuovo(Cristallo *k)
{
    int i, j, libere = 0, tot = 0, rari = 0, quale;
    static short l[CELLE];

    for (i = 0; i < CELLE; i++) {
        if (g_occ[i]) continue;
        for (j = 0; j < N_CRIST; j++) if (&g_cr[j] != k && g_cr[j].cella == i) break;
        if (j == N_CRIST) l[libere++] = (short)i;
    }
    k->cella = -1;
    if (!libere) return;
    for (j = 0; j < N_CRIST; j++) if (g_cr[j].cella >= 0 && g_tipi[g_cr[j].tipo].dura_ms) rari = 1;
    for (i = 0; i < N_TIPI; i++) if (!rari || !g_tipi[i].dura_ms) tot += g_tipi[i].peso;
    quale = (int)caso_fino((unsigned int)tot);
    for (i = 0; i < N_TIPI; i++) {
        if (rari && g_tipi[i].dura_ms) continue;
        if (quale < g_tipi[i].peso) break;
        quale -= g_tipi[i].peso;
    }
    k->tipo  = i < N_TIPI ? i : 0;
    k->cella = l[caso_fino((unsigned int)libere)];
    k->nato  = g_ora;
}

static void stato(int s) { g_stato = s; g_da = g_ora; scena_tutta(&g_s); }

static void comincia(int demo)
{
    int i;

    g_demo = demo; g_pausa = 0;
    ex_menu_check(g_menu, ID_PAUSA, 0);
    memset(g_occ, 0, sizeof(g_occ));
    memset(g_sch, 0, sizeof(g_sch));
    g_n = 5; g_cresci = 0; g_dir = DES; g_ncoda = 0;
    for (i = 0; i < g_n; i++) {
        g_corpo[i] = (short)(CY / 2 * CX + 8 - i);
        g_colore[i] = 0x58D0F0;
        g_occ[g_corpo[i]] = 1;
    }
    g_lascia = (short)(g_corpo[g_n - 1]);
    g_punti = g_mangiati = g_serie = 0; g_livello = 1; g_avanti = 0; g_svita = 0;
    g_mangiato_ora = g_ora;
    for (i = 0; i < N_CRIST; i++) g_cr[i].cella = -1;
    for (i = 0; i < N_CRIST; i++) cristallo_nuovo(&g_cr[i]);
    stato(GIOCO);
}

static unsigned int mossa_ms(void)
{
    int l = g_livello > 14 ? 14 : g_livello;

    return (unsigned int)(172 - l * 8);         /* 164 ms the first level, 60 the last */
}

static void centro(int cella, float *x, float *y)
{
    *x = (float)(X0 + cella % CX * LATO) + LATO / 2.0f;
    *y = (float)(Y0 + cella / CX * LATO) + LATO / 2.0f;
}

static void schegge(float x, float y, unsigned int c, int quante, float forza)
{
    static int dove;
    int i;

    for (i = 0; i < quante; i++) {
        Scheggia *s = &g_sch[dove];
        float a = g_fra(0, 2 * G_PI), v = g_fra(0.2f, 1) * forza;

        dove = (dove + 1) % N_SCHEGGE;
        s->x = x; s->y = y; s->vx = g_cos(a) * v; s->vy = g_sin(a) * v - forza * 0.3f;
        s->ang = g_fra(0, 6); s->gira = g_fra(-9, 9); s->r = g_fra(2.0f, 6.0f);
        s->vita = s->tutta = g_fra(0.4f, 1.1f); s->c = c; s->n = 3 + (int)caso_fino(3);
    }
}

static void record_salva(void)
{
    char t[96];

    snprintf(t, sizeof(t), "record = %d\nbordi = %d\n", g_record, g_bordi);
    gioco_cfg_scrivi(NOME_CFG, t);
}

static void rompi(void)
{
    int i;

    for (i = 0; i < g_n; i++) {
        float x, y;

        centro(g_corpo[i], &x, &y);
        schegge(x, y, g_colore[i], g_n > 80 ? 3 : 7, 150);
    }
    if (!g_demo && g_punti > g_record) { g_record = g_punti; record_salva(); g_serie = -1; }
    stato(ROTTO);
}

static void mangia(int k)
{
    const Tipo *t = &g_tipi[g_cr[k].tipo];
    int   presi, volte;
    float x, y;

    /* eaten within three seconds of the last one: the points double, triple */
    g_serie = g_ora - g_mangiato_ora < 3000u ? g_serie + 1 : 0;
    volte = g_serie > 3 ? 4 : g_serie + 1;
    g_mangiato_ora = g_ora;
    presi = t->punti * volte + (g_livello - 1) * 2;
    g_punti += presi;
    g_cresci += t->cresce; g_cresci_c = t->c;
    if (++g_mangiati % OGNI == 0) g_livello++;
    centro(g_cr[k].cella, &x, &y);
    schegge(x, y, t->c, 22, 120);
    if (volte > 1) snprintf(g_scritta, sizeof(g_scritta), "+%d  x%d", presi, volte);
    else           snprintf(g_scritta, sizeof(g_scritta), "+%d", presi);
    g_sx = x; g_sy = y - 18; g_svita = 1; g_sc = t->c;
    cristallo_nuovo(&g_cr[k]);
}

/* --- The player of the demonstration ----------------------------------------- */
/* Distances from cell `da` over free cells; the cells of the body free
 * themselves as the tail goes on. Returns how many cells it reaches. */
static short g_dist[CELLE];
static int allaga(int da, const unsigned char *occ)
{
    static short fila[CELLE];
    int a = 0, b = 0, d;

    memset(g_dist, 0xFF, sizeof(g_dist));
    g_dist[da] = 0; fila[b++] = (short)da;
    while (a < b) {
        int c = fila[a++];

        for (d = 0; d < 4; d++) {
            int v = vicina(c, d);

            if (v < 0 || occ[v] || g_dist[v] >= 0) continue;
            g_dist[v] = (short)(g_dist[c] + 1);
            fila[b++] = (short)v;
        }
    }
    return b;
}

/* ! NEVER INTO A HOLE SMALLER THAN THE SNAKE: among the moves that leave
 * enough room, the nearest crystal; if none does, the one with most room. */
static int gioca_da_se(void)
{
    static unsigned char occ[CELLE];
    int d, k, meglio = g_dir, voto_m = -1000000;

    memcpy(occ, g_occ, sizeof(occ));
    /* the tail moves away, unless the snake grows: then it stays put, and
     * the bloody autopilot used to bite it */
    if (!g_cresci) occ[g_corpo[g_n - 1]] = 0;
    for (d = 0; d < 4; d++) {
        int v = vicina(g_corpo[0], d), spazio, vicino = 9999, voto;

        if (v < 0 || occ[v] || d == (g_dir + 2) % 4) continue;
        occ[v] = 1;
        spazio = allaga(v, occ);
        for (k = 0; k < N_CRIST; k++)
            if (g_cr[k].cella >= 0 && g_dist[g_cr[k].cella] >= 0) {
                int m = g_dist[g_cr[k].cella] * 10 - g_tipi[g_cr[k].tipo].punti / 6;

                if (m < vicino) vicino = m;
            }
        occ[v] = 0;
        voto = spazio >= g_n + 6 || g_dist[g_corpo[g_n - 1]] >= 0 ? 100000 - vicino * 10 + (d == g_dir) : spazio;
        if (voto > voto_m) { voto_m = voto; meglio = d; }
    }
    return meglio;
}

/* --- One move ------------------------------------------------------------------ */
static void mossa(void)
{
    int i, k, v;

    if (g_demo) g_dir = gioca_da_se();
    else if (g_ncoda) {
        g_dir = g_coda[0];
        g_coda[0] = g_coda[1]; g_coda[1] = g_coda[2];
        g_ncoda--;
    }
    v = vicina(g_corpo[0], g_dir);
    /* the cell the tail is leaving can be entered, unless it is growing */
    if (v < 0 || (g_occ[v] && !(v == g_corpo[g_n - 1] && g_cresci == 0))) { rompi(); return; }

    g_lascia = g_corpo[g_n - 1];
    if (g_cresci > 0 && g_n < CELLE) {
        g_cresci--;
        g_colore[g_n] = g_cresci_c;
        g_corpo[g_n] = g_corpo[g_n - 1];
        g_n++;
        for (i = g_n - 2; i > 0; i--) g_corpo[i] = g_corpo[i - 1];
    } else {
        g_occ[g_corpo[g_n - 1]] = 0;
        for (i = g_n - 1; i > 0; i--) g_corpo[i] = g_corpo[i - 1];
    }
    g_corpo[0] = (short)v;
    g_occ[v] = 1;
    for (k = 0; k < N_CRIST; k++) if (g_cr[k].cella == v) mangia(k);
    if (g_n >= CELLE - N_CRIST) rompi();        /* the board is full: the end of ends */
}

static void passo(unsigned int ms)
{
    float dt = (float)ms / 1000.0f;
    int   i;

    g_ora += ms;
    for (i = 0; i < N_SCHEGGE; i++) {
        Scheggia *s = &g_sch[i];

        if (s->vita <= 0) continue;
        s->vita -= dt; s->x += s->vx * dt; s->y += s->vy * dt;
        s->vy += 260 * dt; s->ang += s->gira * dt;
    }
    if (g_svita > 0) { g_svita -= dt * 1.1f; g_sy -= 26 * dt; }
    if (g_stato == ROTTO && g_ora - g_da > 1300u) { stato(FINITA); return; }
    if (g_stato != GIOCO) return;
    for (i = 0; i < N_CRIST; i++) {
        unsigned int d = g_cr[i].cella >= 0 ? g_tipi[g_cr[i].tipo].dura_ms : 0;

        if (g_cr[i].cella < 0) cristallo_nuovo(&g_cr[i]);
        else if (d && g_ora - g_cr[i].nato > d) {
            float x, y;

            centro(g_cr[i].cella, &x, &y);
            schegge(x, y, colore_scuro(g_tipi[g_cr[i].tipo].c, 90), 8, 50);
            cristallo_nuovo(&g_cr[i]);
        }
    }
    g_avanti += (float)ms / (float)mossa_ms();
    while (g_avanti >= 1 && g_stato == GIOCO) { g_avanti -= 1; mossa(); }
}

/* --- The picture ---------------------------------------------------------------- */
static void fondo_disegna(void)
{
    int x, y, i;

    tela_sfuma(&g_fondo, 0, 0, LW, LH, 0x0A1440, 0x10244E);
    forma_alone(&g_fondo, 120, 460, 380, 0x1878C0, 80);
    forma_alone(&g_fondo, 660, 130, 360, 0x6038B0, 80);
    /* big faint facets, as light inside a block of glass */
    for (i = 0; i < 16; i++) {
        float p[6];

        p[0] = g_fra(-60, LW + 60); p[1] = g_fra(-60, LH + 60);
        p[2] = p[0] + g_fra(-190, 190); p[3] = p[1] + g_fra(-150, 150);
        p[4] = p[0] + g_fra(-190, 190); p[5] = p[1] + g_fra(-150, 150);
        forma_poligono(&g_fondo, p, 3, 0x9CD8FF, 0x5070E0, 13);
    }
    for (y = 0; y < CY; y++)
        for (x = 0; x < CX; x++) {
            int a = X0 + x * LATO, b = Y0 + y * LATO;

            tela_velo(&g_fondo, a, b, LATO, LATO, (x + y) & 1 ? 0xBFE4FF : 0x000820, (x + y) & 1 ? 13 : 45);
            tela_velo(&g_fondo, a, b, LATO, 1, 0xFFFFFF, 14);
            tela_velo(&g_fondo, a, b, 1, LATO, 0xFFFFFF, 10);
        }
    /* the frame: a rod of glass, dashed when the edges are open */
    for (i = 0; i < 6; i++) {
        unsigned int c = i == 1 ? 0xE8FAFF : i == 0 || i == 5 ? 0x1C4C90 : 0x4CB0F0;
        int a = X0 - 6 + i, b = Y0 - 6 + i, w = CX * LATO + 12 - 2 * i, h = CY * LATO + 12 - 2 * i, k;

        if (!g_bordi) { tela_bordo(&g_fondo, a, b, w, h, c); continue; }
        for (k = 0; k < w; k += 28) { tela_rett(&g_fondo, a + k, b, k + 14 > w ? w - k : 14, 1, c); tela_rett(&g_fondo, a + k, b + h - 1, k + 14 > w ? w - k : 14, 1, c); }
        for (k = 0; k < h; k += 28) { tela_rett(&g_fondo, a, b + k, 1, k + 14 > h ? h - k : 14, c); tela_rett(&g_fondo, a + w - 1, b + k, 1, k + 14 > h ? h - k : 14, c); }
    }
}

static void gemma_tipo(int tipo, float x, float y, float r, float gira, int alfa)
{
    const Tipo *t = &g_tipi[tipo];
    float p[20];
    int   i;

    for (i = 0; i < t->n; i++) {
        float a = (float)t->a[i] * G_PI / 180 + gira, q = r * (float)t->r[i] / 100;

        p[2 * i] = q * g_cos(a); p[2 * i + 1] = q * g_sin(a);
    }
    forma_gemma(&g_t, x, y, p, t->n, t->c, alfa);
}

static void cristalli_disegna(void)
{
    int i;

    for (i = 0; i < N_CRIST; i++) {
        Cristallo  *k = &g_cr[i];
        const Tipo *t;
        float x, y, eta, r, fase;
        int   alfa = 255;

        if (k->cella < 0) continue;
        t = &g_tipi[k->tipo];
        eta = (float)(g_ora - k->nato) / 1000.0f;
        centro(k->cella, &x, &y);
        fase = (float)(g_ora % 100000u) / 1000.0f + (float)i * 2;
        r = 12.0f * (eta < 0.25f ? eta * 4 : 1) + 0.7f * g_sin(fase * 4);
        forma_alone(&g_t, x, y, 25 + 4 * g_sin(fase * 3), t->c, 105);
        if (t->dura_ms) {                       /* the time it has left, as a ring of light */
            float resta = 1 - (float)(g_ora - k->nato) / (float)t->dura_ms;
            int   j, n = (int)(resta * 20);

            for (j = 0; j < n; j++)
                forma_alone(&g_t, x + 17 * g_sin((float)j * G_PI / 10), y - 17 * g_cos((float)j * G_PI / 10), 2.6f, t->c, 255);
            if (resta < 0.3f && (g_ora / 130 & 1)) alfa = 120;
        }
        gemma_tipo(k->tipo, x, y, r, 0.16f * g_sin(fase * 1.6f), alfa);
        /* the sparkle that runs over it now and then */
        {
            float b = fase * 0.7f - (float)(int)(fase * 0.7f);

            if (b < 0.18f) {
                float l = 9 * g_sin(b / 0.18f * G_PI), sx = x - 4, sy = y - 5;

                forma_tratto(&g_t, sx - l, sy, sx + l, sy, 1.1f, 0xFFFFFF, 230);
                forma_tratto(&g_t, sx, sy - l, sx, sy + l, 1.1f, 0xFFFFFF, 230);
            }
        }
    }
}

/* Where gem i is now: from its cell before the last move to the one it is in.
 * Through an open edge it does not cross the board: it comes from outside. */
static void dove(int i, float *x, float *y, float *dx, float *dy)
{
    int   ora = g_corpo[i], prima = i + 1 < g_n ? g_corpo[i + 1] : g_lascia;
    float ax, ay;

    centro(ora, x, y);
    centro(prima, &ax, &ay);
    *dx = *x - ax; *dy = *y - ay;
    if (*dx > LATO + 1) *dx = -LATO;
    if (*dx < -LATO - 1) *dx = LATO;
    if (*dy > LATO + 1) *dy = -LATO;
    if (*dy < -LATO - 1) *dy = LATO;
    if (g_stato == GIOCO) { *x -= *dx * (1 - g_avanti); *y -= *dy * (1 - g_avanti); }
}

static void serpente_disegna(void)
{
    static const float gem[]  = { -13, -5, -8, -11, 6, -11, 13, 0, 6, 11, -8, 11, -13, 5 };
    static const float capo[] = { -14, -7, -7, -13, 7, -11, 17, -4, 17, 4, 7, 11, -7, 13, -14, 7 };
    float dx, dy, x, y, p[16];
    int   i, j;

    for (i = g_n - 1; i >= 0; i--) {
        float k = 1, sn, cs;
        int   da_coda = g_n - 1 - i, nq = i ? 7 : 8;
        const float *q = i ? gem : capo;

        dove(i, &x, &y, &dx, &dy);
        cs = dx > 1 ? 1 : dx < -1 ? -1 : 0;
        sn = dy > 1 ? 1 : dy < -1 ? -1 : 0;
        if (cs == 0 && sn == 0) cs = 1;
        if (da_coda < 4 && i) k = 0.48f + 0.13f * (float)da_coda;       /* it thins to the tail */
        for (j = 0; j < nq; j++) {
            float a = q[2 * j] * k, b = q[2 * j + 1] * k;

            p[2 * j] = a * cs - b * sn; p[2 * j + 1] = a * sn + b * cs;
        }
        /* a wave of light runs along the body */
        {
            float o = g_sin((float)(g_ora % 100000u) / 160.0f - (float)i * 0.55f);
            unsigned int c = i ? g_colore[i] : 0x86F4FF;

            if (o > 0) c = colore_mescola(0xFFFFFF, c, (int)(o * 70));
            if (i == 0) forma_alone(&g_t, x, y, 30, 0x40C0FF, 110);
            forma_gemma(&g_t, x, y, p, nq, c, i ? 232 : 255);
        }
        if (i == 0) {                           /* eyes and tongue */
            float l = g_ora / 90 % 12 < 5 ? 9.0f : 0;

            if (l > 0) forma_tratto(&g_t, x + 16 * cs, y + 16 * sn, x + (16 + l) * cs, y + (16 + l) * sn, 2, 0xFF5080, 255);
            for (j = -1; j <= 1; j += 2) {
                float ex = x + 6 * cs - 6 * (float)j * sn, ey = y + 6 * sn + 6 * (float)j * cs;

                tela_disco(&g_t, (int)(ex + 0.5f), (int)(ey + 0.5f), 4, 0xFFFFFF, 0);
                tela_disco(&g_t, (int)(ex + 1.6f * cs + 0.5f), (int)(ey + 1.6f * sn + 0.5f), 2, 0x101838, 0);
            }
        }
    }
}

static void testata(void)
{
    char s[48];
    int  i, x = 330;

    tela_testo(&g_t, g_font, X0, 8, "PUNTI", 0xFF8FC8F0);
    snprintf(s, sizeof(s), "%d", g_punti);   tela_testo(&g_t, g_medio, X0, 24, s, 0xFFFFFFFF);
    tela_testo(&g_t, g_font, X0 + 90, 8, "RECORD", 0xFF8FC8F0);
    snprintf(s, sizeof(s), "%d", g_record);  tela_testo(&g_t, g_medio, X0 + 90, 24, s, 0xFFFFFFFF);
    tela_testo(&g_t, g_font, X0 + 180, 8, "LIVELLO", 0xFF8FC8F0);
    snprintf(s, sizeof(s), "%d", g_livello); tela_testo(&g_t, g_medio, X0 + 180, 24, s, 0xFFFFFFFF);
    tela_testo(&g_t, g_font, X0 + 250, 8, "LUNGO", 0xFF8FC8F0);
    snprintf(s, sizeof(s), "%d", g_n);       tela_testo(&g_t, g_medio, X0 + 250, 24, s, 0xFFFFFFFF);
    for (i = 0; i < N_TIPI; i++, x += 69) {     /* what each crystal is worth */
        gemma_tipo(i, (float)x + 12, 25, 11, 0, 255);
        snprintf(s, sizeof(s), "%d", g_tipi[i].punti);
        tela_testo(&g_t, g_font, x + 29, 18, s, 0xFFFFFFFF);
    }
}

static void riquadro(const char *titolo, unsigned int c, const char *r1, const char *r2, const char *r3)
{
    int w = 420, h = 172, x = (LW - w) / 2, y = 190;

    tela_velo(&g_t, x + 2, y + 2, w - 4, h - 4, 0x0A1238, 205);
    tela_velo(&g_t, x + 2, y + 2, w - 4, 40, 0xFFFFFF, 18);
    tela_bordo(&g_t, x, y, w, h, 0x5AC0F8);
    tela_bordo(&g_t, x + 1, y + 1, w - 2, h - 2, 0x24508C);
    tela_testo_c(&g_t, g_grande, LW / 2, y + 18, titolo, 0xFF000000u | c);
    if (r1) tela_testo_c(&g_t, g_medio, LW / 2, y + 74, r1, 0xFFFFFFFF);
    if (r2) tela_testo_c(&g_t, g_medio, LW / 2, y + 100, r2, 0xFFC8E4FF);
    if (r3) tela_testo_c(&g_t, g_font, LW / 2, y + 138, r3, 0xFF8FC8F0);
}

static void fotogramma(void)
{
    float x, y, dx, dy, p[12];
    int   i, j, con = g_stato == TITOLO || g_stato == FINITA || g_pausa;
    char  s[96];

    scena_tocca(&g_s, 0, 0, LW, Y0 - 8);
    for (i = 0; i < N_CRIST; i++)
        if (g_cr[i].cella >= 0) { centro(g_cr[i].cella, &x, &y); scena_tocca(&g_s, x - 30, y - 30, 60, 60); }
    if (g_stato != ROTTO && g_stato != FINITA)
        for (i = 0; i < g_n; i++) { dove(i, &x, &y, &dx, &dy); scena_tocca(&g_s, x - 31, y - 31, 62, 62); }
    for (i = 0; i < N_SCHEGGE; i++)
        if (g_sch[i].vita > 0) scena_tocca(&g_s, g_sch[i].x - 7, g_sch[i].y - 7, 14, 14);
    if (g_svita > 0) scena_tocca(&g_s, g_sx - 60, g_sy - 4, 120, 30);
    if (con || g_riquadro) scena_tocca(&g_s, 165, 185, 430, 182);
    if (g_demo) scena_tocca(&g_s, X0, LH - 40, 260, 26);
    g_riquadro = con;
    scena_pulisci(&g_s);

    testata();
    cristalli_disegna();
    if (g_stato != ROTTO && g_stato != FINITA) serpente_disegna();
    for (i = 0; i < N_SCHEGGE; i++) {
        Scheggia *k = &g_sch[i];

        if (k->vita <= 0) continue;
        for (j = 0; j < k->n; j++) {
            float a = k->ang + (float)j * 2 * G_PI / (float)k->n;

            p[2 * j] = k->x + k->r * g_cos(a); p[2 * j + 1] = k->y + k->r * g_sin(a);
        }
        forma_poligono(&g_t, p, k->n, 0xFFFFFF, k->c, (int)(240 * k->vita / k->tutta));
    }
    if (g_svita > 0)
        tela_testo_c(&g_t, g_medio, (int)g_sx, (int)g_sy, g_scritta,
                     (unsigned int)(g_svita > 0.5f ? 255 : (int)(g_svita * 510)) << 24 | (colore_mescola(0xFFFFFF, g_sc, 130) & 0xFFFFFF));
    if (g_demo) tela_testo(&g_t, g_font, X0 + 8, LH - 34, "Dimostrazione: Invio per giocare", 0xFFFFE090);
    if (con) {
        if (g_pausa) riquadro("Pausa", 0xFFE090, "P o Spazio per riprendere", 0, 0);
        else if (g_stato == TITOLO)
            riquadro("EXSnake", 0x9CF0FF, "Mangia i cristalli, non toccare te stesso",
                     g_bordi ? "I bordi sono aperti" : "I bordi sono di vetro: non si passa", "Invio, Spazio o una freccia per cominciare");
        else {
            snprintf(s, sizeof(s), "%d punti, %d cristalli, livello %d", g_punti, g_mangiati, g_livello);
            riquadro("In frantumi", 0xFFA080, s, g_demo ? "Era una dimostrazione" : g_serie < 0 ? "E' il nuovo record!" : 0,
                     "Invio o Spazio per una partita nuova");
        }
    }
    scena_mostra(&g_s);
}

static void pausa(int si)
{
    if (g_stato != GIOCO) si = 0;
    if (si == g_pausa) return;
    g_pausa = si;
    ex_menu_check(g_menu, ID_PAUSA, si);
}

static void bordi(int si)
{
    g_bordi = si;
    ex_menu_check(g_menu, ID_BORDI, si);
    fondo_disegna();
    scena_tutta(&g_s);
}

/* --- The window ------------------------------------------------------------------ */
static void istruzioni(void)
{
    char t[1900];
    int  i, n;

    n = snprintf(t, sizeof(t),
        "LO SCOPO\n"
        "Guidare il serpente di cristallo a mangiare gli altri cristalli. Ognuno da' "
        "punti e lo allunga, e il corpo prende il suo colore.\n"
        "\n"
        "I CRISTALLI\n");
    for (i = 0; i < N_TIPI; i++)
        n += snprintf(t + n, sizeof(t) - (unsigned int)n, "%s: %d punti, allunga di %d%s.\n", g_tipi[i].nome,
                      g_tipi[i].punti, g_tipi[i].cresce, g_tipi[i].dura_ms ? ", ma si scioglie presto" : "");
    snprintf(t + n, sizeof(t) - (unsigned int)n,
        "Uno dopo l'altro entro tre secondi, i punti valgono doppio, triplo, fino a "
        "quattro volte.\n"
        "\n"
        "I LIVELLI\n"
        "Ogni otto cristalli il serpente va piu' veloce.\n"
        "\n"
        "LA FINE\n"
        "Il serpente va in frantumi se tocca se stesso o il bordo. Con Partita > "
        "Bordi aperti esce da una parte e rientra dall'altra.\n"
        "\n"
        "I TASTI\n"
        "Frecce, o W A S D: la direzione.  P o Spazio: pausa.  F2: nuova partita.  "
        "F4: dimostrazione.  Ctrl+Q: esci.\n"
        "Se un'altra finestra prende la tastiera, il gioco va in pausa.");
    ex_dlg_testo("Istruzioni di EXSnake", t);
}

static void informazioni(void)
{
    char t[640];

    exinfo_testo(t, sizeof(t), "EXSnake", VERSIONE_APP,
                 "Il serpente di cristallo: sei forme, sei colori, sempre piu' lungo.");
    ex_dlg_avviso("Informazioni su", t);
}

static void volta(int d)
{
    int ultima = g_ncoda ? g_coda[g_ncoda - 1] : g_dir;

    /* two quick turns are both kept, one a move; back on itself is not a turn */
    if (d == ultima || d == (ultima + 2) % 4 || g_ncoda >= 3) return;
    g_coda[g_ncoda++] = d;
}

static int tasto(unsigned int wp)
{
    unsigned int c = wp & KBD_KEY_MASK;
    int d = -1;

    if (wp & KBD_MOD_CTRL) {
        if ((c | 32) == 'q') { g_via = 1; return 1; }
        if ((c | 32) == 'n') { comincia(0); return 1; }
        return 0;
    }
    if (c == KBD_K_F(2)) { comincia(0); return 1; }
    if (c == KBD_K_F(4)) { comincia(1); return 1; }
    if (c == KBD_K_UP || (c | 32) == 'w') d = SU;
    else if (c == KBD_K_RIGHT || c == 'd' || c == 'D') d = DES;
    else if (c == KBD_K_DOWN || c == 's' || c == 'S') d = GIU;
    else if (c == KBD_K_LEFT || c == 'a' || c == 'A') d = SIN;
    if (g_demo) { if (c == '\r' || c == '\n') { comincia(0); return 1; } return 0; }
    if ((c | 32) == 'p' && g_stato == GIOCO) { pausa(!g_pausa); return 1; }
    if (c == ' ' || c == '\r' || c == '\n') {
        if (g_stato == GIOCO) { if (g_pausa || c == ' ') pausa(!g_pausa); }
        else if (g_stato != ROTTO) comincia(0);
        return 1;
    }
    if (d < 0) return 0;
    if (g_stato == TITOLO) comincia(0);
    if (g_stato == GIOCO) { pausa(0); volta(d); }
    return 1;
}

static long proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    switch (msg) {
    case EXM_CLOSE:
        g_via = 1;
        return 0;
    case EXM_PAINT:
        ex_default_proc(f, msg, wp, lp);
        tela_mostra(f, &g_t, 0, 0, LW, LH);
        return 0;
    case EXM_COMMAND:
        switch (wp) {
        case ID_NUOVA:  comincia(0); break;
        case ID_PAUSA:  if (!g_demo) pausa(!g_pausa); break;
        case ID_BORDI:  bordi(!g_bordi); record_salva(); break;
        case ID_DEMO:   comincia(1); break;
        case ID_RECORD: {
            char t[80];

            snprintf(t, sizeof(t), "Il record e' di %d punti.", g_record);
            ex_dlg_avviso("EXSnake", t);
            break; }
        case ID_ESCI:   g_via = 1; break;
        case ID_ISTR:   istruzioni(); break;
        case ID_INFO:   informazioni(); break;
        }
        return 0;
    case EXM_KEY:
        if (tasto(wp)) return EX_NO_REDRAW;
        break;
    }
    return ex_default_proc(f, msg, wp, lp);
}

int main(int argc, char **argv)
{
    unsigned int prima, conta = 0;
    int          i, demo = 0;
    ExMsg        m;

    caso_semina();
    g_record = gioco_cfg_intero(NOME_CFG, "record", 0);
    g_bordi  = gioco_cfg_intero(NOME_CFG, "bordi", 0) != 0;
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-dimostra") == 0) demo = 1;
        else if (strcmp(argv[i], "-bordi") == 0) g_bordi = 1;
    }
    if (!tela_crea(&g_t, LW, LH) || !tela_crea(&g_fondo, LW, LH)) {
        printf("exsnake: memoria insufficiente.\n");
        return 1;
    }
    tela_rett(&g_t, 0, 0, LW, LH, 0x0A1440);
    g_font   = ex_font_find(EX_FAMILY_SANS, 13, 0, 0);
    g_medio  = ex_font_find(EX_FAMILY_SANS, 16, 0, 0);
    g_grande = ex_font_find(EX_FAMILY_SANS, 32, 1, 0);
    g_f = ex_create("window", "EXSnake", EX_CAPTION | EX_BORDER | EX_CLOSEBOX,
                    EX_AUTO, EX_AUTO, LW, GIOCO_MENU_H + LH, 0, 0, proc);
    if (!g_f) {
        printf("exsnake: il server a finestre non risponde.\n");
        printf("         Avvialo con:  exwin\n");
        return 1;
    }
    g_menu = ex_menu_bar(g_f);
    ex_menu_add_item(g_menu, "Partita", "Nuova\tF2", ID_NUOVA);
    ex_menu_add_item(g_menu, "Partita", "Pausa\tP", ID_PAUSA);
    ex_menu_add_item(g_menu, "Partita", "Bordi aperti", ID_BORDI);
    ex_menu_add_item(g_menu, "Partita", "Dimostrazione\tF4", ID_DEMO);
    ex_menu_add_item(g_menu, "Partita", "Record", ID_RECORD);
    ex_menu_add_item(g_menu, "Partita", "-", 0);
    ex_menu_add_item(g_menu, "Partita", "Esci\tCtrl+Q", ID_ESCI);
    ex_menu_add_item(g_menu, "Info", "Istruzioni", ID_ISTR);
    ex_menu_add_item(g_menu, "Info", "Informazioni su", ID_INFO);
    ex_default_proc(g_f, EXM_PAINT, 0, 0);

    scena_inizia(&g_s, g_f, &g_t, &g_fondo);
    bordi(g_bordi);
    comincia(demo);
    if (!demo) { stato(TITOLO); g_avanti = 1; }
    fotogramma();
    ex_update(g_f);

    prima = uptime_ms();
    while (!g_via) {
        unsigned char giu[64];
        unsigned int  ora, d;

        while (!g_via && ex_peek_message(&m)) ex_dispatch(&m);
        ora = uptime_ms();
        d = ora - prima > 100u ? 100u : ora - prima;    /* a dialog kept us: no leap */
        prima = ora;
        if (g_stato == GIOCO && !g_demo && !g_pausa && ++conta % 8 == 0 && !tasti_tenuti(giu)) pausa(1);
        if (!g_pausa) passo(d);
        if (g_demo && g_stato == FINITA && g_ora - g_da > 3000u) {
            printf("exsnake: punti %d, cristalli %d, lungo %d, livello %d\n", g_punti, g_mangiati, g_n, g_livello);
            comincia(1);
        }
        fotogramma();
        ora = uptime_ms() - ora;
        usleep((ora + 5u < FOTO_MS ? FOTO_MS - ora : 5u) * 1000u);
    }
    return 0;
}
