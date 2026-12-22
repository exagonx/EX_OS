/* =============================================================================
 * exwin/bin/exlander/exlander.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * EXLander, the moon landing (voce 191, asked by the user on 22 December 2026:
 * "moon lander classico vecchio gioco per c64 ma con stile piu moderno")
 *
 *     /exwin/bin/exlander [-dimostra] [-livello N]
 *
 * The lander falls; the engine pushes it where it points, and burns fuel. It
 * must touch a lit pad with both feet, upright and slowly. The narrower the
 * pad, the more it is worth. Every level the ground is new, rougher, and
 * the pull a little stronger. Three landers; fuel saved is points and goes on
 * to the next level.
 *
 * ! THE MOTION FOLLOWS THE CLOCK, NOT THE FRAMES: small steps of PASSO_S
 * until the time gone by is used up. A slow machine draws fewer frames, the
 * lander falls just as fast.
 *
 * -dimostra: the program flies by itself (also from the menu, and from the
 * title after a while). It obeys the same physics: a level it lands on can be
 * landed on. tools/prova_giochi_nuovi.sh uses it.
 * ============================================================================= */
#include "libc.h"
#include "exwin.h"
#include "exdlg.h"
#include "exinfo.h"
#include "kbd_proto.h"
#include "forme.h"

#define VERSIONE_APP "0.001"
EX_VERSIONE("exlander", VERSIONE_APP);
#define NOME_CFG "exlander"

#define LW         760
#define LH         520
#define CIELO      46               /* the instruments are above */
#define FOTO_MS    33u
#define PASSO_S    0.01f

#define MOTORE     46.0f            /* pixels/s2 */
#define GIRO       130.0f           /* degrees/s */
#define PIENO      1000.0f
#define CONSUMO    62.0f            /* units/s at full engine */
#define VY_MAX     26.0f            /* what the legs can take */
#define VX_MAX     14.0f
#define ANG_MAX    9.0f
#define PIEDI      13.0f            /* half the distance between the feet */
#define ALTO       15.0f            /* from the centre to the feet */

enum { TITOLO, VOLO, ATTERRATO, SCHIANTO, FINITA };
enum { ID_NUOVA = 1, ID_PAUSA, ID_DEMO, ID_RECORD, ID_ESCI, ID_ISTR, ID_INFO };

typedef struct { int x0, x1, y, volte; } Piazzola;
typedef struct { float x, y, vx, vy, vita, tutta, r; unsigned int c; } Scintilla;

#define N_PIAZZOLE  4
#define N_SCINTILLE 260

static ExWindow  g_f, g_menu;
static Tela      g_t, g_fondo;
static Scena     g_s;
static ExFont    g_font, g_medio, g_grande;
static float     g_suolo[LW + 1];
static Piazzola  g_p[N_PIAZZOLE];
static Scintilla g_sc[N_SCINTILLE];

static int   g_stato = TITOLO, g_pausa, g_demo, g_via, g_riquadro;
static int   g_livello, g_navi, g_punti, g_record;
static int   g_presi, g_volte;              /* the last landing */
static float g_x, g_y, g_vx, g_vy, g_ang, g_ben, g_grav;
static float g_spinta;                      /* 0..1, the flame follows it */
static float g_da;                          /* seconds in this state */
static int   g_tocco_su, g_tocco_sin, g_tocco_des;  /* pressed since the last frame */
static const char *g_perche = "";

/* --- The ground ------------------------------------------------------------- */
static void suolo_nuovo(void)
{
    static const int larghe[N_PIAZZOLE] = { 96, 68, 50, 40 }, volte[N_PIAZZOLE] = { 1, 2, 3, 5 };
    float aspro = 95.0f + (float)(g_livello > 8 ? 8 : g_livello) * 9.0f;
    int   passo, i, k, ordine[N_PIAZZOLE];

    /* midpoint displacement on 512 steps, stretched to the width */
    {
        static float m[513];
        float a = aspro;

        m[0] = g_fra(LH - 170, LH - 60); m[512] = g_fra(LH - 170, LH - 60);
        for (passo = 512; passo > 1; passo /= 2, a *= 0.54f)
            for (i = passo / 2; i < 512; i += passo)
                m[i] = (m[i - passo / 2] + m[i + passo / 2]) / 2 + g_fra(-a, a);
        for (i = 0; i <= LW; i++) {
            float u = (float)i * 512.0f / LW;
            int   j = (int)u;

            g_suolo[i] = j >= 512 ? m[512] : m[j] + (m[j + 1] - m[j]) * (u - (float)j);
            if (g_suolo[i] < CIELO + 190) g_suolo[i] = CIELO + 190;
            if (g_suolo[i] > LH - 22) g_suolo[i] = LH - 22;
        }
    }
    /* one pad in each quarter of the width, which one is chance */
    for (i = 0; i < N_PIAZZOLE; i++) ordine[i] = i;
    for (i = N_PIAZZOLE - 1; i > 0; i--) {
        k = (int)caso_fino((unsigned int)i + 1);
        passo = ordine[i]; ordine[i] = ordine[k]; ordine[k] = passo;
    }
    for (i = 0; i < N_PIAZZOLE; i++) {
        int q = LW / N_PIAZZOLE, l = larghe[ordine[i]];
        Piazzola *p = &g_p[i];
        float y;

        if (g_livello > 4) l = l * 85 / 100;
        p->x0 = i * q + 20 + (int)caso_fino((unsigned int)(q - l - 40));
        p->x1 = p->x0 + l;
        p->volte = volte[ordine[i]];
        y = (g_suolo[p->x0] + g_suolo[p->x1]) / 2;
        p->y = (int)y;
        for (k = p->x0 - 3; k <= p->x1 + 3; k++) g_suolo[k] = (float)p->y;
        /* the sides slope to it: no wall one pixel wide next to a pad */
        for (k = 1; k < 26; k++) {
            float m = (float)k / 26.0f;

            if (p->x0 - 3 - k >= 0) g_suolo[p->x0 - 3 - k] = y + (g_suolo[p->x0 - 3 - k] - y) * m;
            if (p->x1 + 3 + k <= LW) g_suolo[p->x1 + 3 + k] = y + (g_suolo[p->x1 + 3 + k] - y) * m;
        }
    }
}

static void monti(float base, float a, unsigned int c1, unsigned int c2)
{
    float p[128];
    int   i, n = 0;

    p[n++] = 0; p[n++] = LH;
    for (i = 0; i <= 38; i++) { p[n++] = (float)i * 20; p[n++] = base - g_fra(0, a) - (i % 2 ? a * 0.5f : 0); }
    p[n++] = LW; p[n++] = LH;
    forma_poligono(&g_fondo, p, n / 2, c1, c2, 255);
}

/* The still part: sky, planet, mountains, ground, pads. */
static void fondo_disegna(void)
{
    int i, x, y;
    char s[16];

    tela_sfuma(&g_fondo, 0, 0, LW, LH / 2, 0x050818, 0x101A3C);
    tela_sfuma(&g_fondo, 0, LH / 2, LW, LH - LH / 2, 0x101A3C, 0x2A2C5E);
    forma_alone(&g_fondo, 150, 330, 330, 0x5030A0, 60);
    forma_alone(&g_fondo, 600, 260, 300, 0x105088, 60);
    for (i = 0; i < 190; i++) {
        float sx = g_fra(0, LW), sy = g_fra(CIELO, LH - 120);

        forma_alone(&g_fondo, sx, sy, g_fra(0.8f, 1.7f), 0xFFFFFF, 60 + (int)caso_fino(190));
        if (i < 9) {                            /* a few large ones, with a cross */
            unsigned int c = i % 2 ? 0x9FD8FF : 0xFFE2B0;

            forma_alone(&g_fondo, sx, sy, 7, c, 90);
            forma_tratto(&g_fondo, sx - 5, sy, sx + 5, sy, 0.8f, c, 130);
            forma_tratto(&g_fondo, sx, sy - 5, sx, sy + 5, 0.8f, c, 130);
        }
    }
    /* the planet: glow, disc lit from the left, two veils of cloud */
    forma_alone(&g_fondo, 612, 132, 104, 0x3C9CFF, 95);
    tela_disco(&g_fondo, 612, 132, 46, 0x2F7FD6, 1);
    for (i = 0; i < 5; i++) {
        float w = g_radq(46.0f * 46.0f - (float)((i * 16 - 32) * (i * 16 - 32))) - 3;
        float x0 = 612 - w * g_fra(0.4f, 1), x1 = 612 + w * g_fra(0.3f, 0.95f), h = g_fra(1.5f, 4), p[24];
        int   k;

        for (k = 0; k < 12; k++) {              /* a lens, thin at the ends */
            float s = g_sin((float)k * G_PI / 6), c = g_cos((float)k * G_PI / 6);

            p[2 * k] = (x0 + x1) / 2 + (x1 - x0) / 2 * c;
            p[2 * k + 1] = (float)(131 + i * 16 - 32) + h * s - 2 * c;
        }
        forma_poligono(&g_fondo, p, 12, 0xFFFFFF, 0xB0E0FF, 95);
    }
    monti(LH - 130, 90, 0x2B3270, 0x1A1E48);
    monti(LH - 90, 70, 0x232A5C, 0x12153A);

    for (x = 0; x < LW; x++) {
        int   y0 = (int)g_suolo[x];
        float pend = g_suolo[x + 1] - g_suolo[x > 0 ? x - 1 : 0];
        int   luce = 60 - (int)(pend * 34);         /* light from the left */
        unsigned int c;

        if (luce < 0) luce = 0;
        if (luce > 150) luce = 150;
        c = colore_mescola(0xE6ECFF, 0x6D7699, luce);
        for (y = y0; y < LH; y++) {
            int d = (y - y0) * 5 / 2;
            int g = (int)((unsigned int)(x * 7919 + y * 104729) * 2654435761u >> 29);   /* grain */

            g_fondo.px[y * LW + x] = colore_mescola(0x14172E, colore_scuro(c, g * 4), d > 235 ? 235 : d);
        }
    }
    for (i = 0; i < 26; i++) {                      /* craters */
        int   cx = 10 + (int)caso_fino(LW - 20);
        float cy = g_suolo[cx] + g_fra(14, 70), r = g_fra(4, 13), p[32];
        int   k;

        if (cy > LH - 6) continue;
        for (k = 0; k < 16; k++) { p[2 * k] = (float)cx + r * g_cos(k * G_PI / 8); p[2 * k + 1] = cy + r * 0.38f * g_sin(k * G_PI / 8); }
        forma_poligono(&g_fondo, p, 16, 0x0C0E22, 0x3A4064, 120);
    }
    for (x = 0; x < LW; x++)
        forma_tratto(&g_fondo, (float)x, g_suolo[x], (float)x + 1, g_suolo[x + 1], 1.6f, 0xCFE4FF, 190);

    for (i = 0; i < N_PIAZZOLE; i++) {
        static const unsigned int col[6] = { 0, 0x4CE0A0, 0x40C8FF, 0xC080FF, 0, 0xFFB040 };
        Piazzola    *p = &g_p[i];
        unsigned int c = col[p->volte];
        float        m = (float)(p->x0 + p->x1) / 2, l = (float)(p->x1 - p->x0);

        forma_alone(&g_fondo, m, (float)p->y, l * 0.8f, c, 90);
        tela_tondo(&g_fondo, p->x0, p->y - 1, p->x1 - p->x0, 7, 3, c);
        tela_rett(&g_fondo, p->x0 + 3, p->y, p->x1 - p->x0 - 6, 2, 0xFFFFFF);
        forma_alone(&g_fondo, (float)p->x0 + 3, (float)p->y, 10, 0xFFFFFF, 160);
        forma_alone(&g_fondo, (float)p->x1 - 3, (float)p->y, 10, 0xFFFFFF, 160);
        snprintf(s, sizeof(s), "x%d", p->volte);
        tela_testo_c(&g_fondo, g_font, (int)m, p->y + 9, s, 0xFFFFFFFF);
    }
    tela_sfuma(&g_fondo, 0, 0, LW, CIELO - 2, 0x1C2752, 0x0C1230);
    tela_rett(&g_fondo, 0, CIELO - 2, LW, 1, 0x5AA8E8);
    tela_rett(&g_fondo, 0, CIELO - 1, LW, 1, 0x1A3060);
}

/* --- Sparks ------------------------------------------------------------------ */
static void scintilla(float x, float y, float vx, float vy, float vita, float r, unsigned int c)
{
    static int dove;
    Scintilla *s = &g_sc[dove];

    dove = (dove + 1) % N_SCINTILLE;
    s->x = x; s->y = y; s->vx = vx; s->vy = vy;
    s->vita = s->tutta = vita; s->r = r; s->c = c;
}

static void scoppio(void)
{
    static const unsigned int c[4] = { 0xFFF0B0, 0xFFA030, 0xFF5020, 0x80C0FF };
    int i;

    for (i = 0; i < 170; i++) {
        float a = g_fra(0, 2 * G_PI), v = g_fra(10, 150);

        scintilla(g_x, g_y, g_cos(a) * v + g_vx * 0.4f, g_sin(a) * v - 40, g_fra(0.5f, 2.0f),
                  g_fra(2, 8), c[caso_fino(4)]);
    }
}

/* --- The game ---------------------------------------------------------------- */
static void record_salva(void)
{
    char t[64];

    snprintf(t, sizeof(t), "record = %d\n", g_record);
    gioco_cfg_scrivi(NOME_CFG, t);
}

static void stato(int s) { g_stato = s; g_da = 0; scena_tutta(&g_s); }

static void nave_nuova(void)
{
    g_x = g_fra(120, LW - 120); g_y = CIELO + 34;
    g_vx = g_fra(-28, 28); g_vy = 4; g_ang = 0; g_spinta = 0;
    stato(VOLO);
}

static void livello_nuovo(void)
{
    g_grav = 13.0f + 1.4f * (float)(g_livello > 8 ? 8 : g_livello - 1);
    memset(g_sc, 0, sizeof(g_sc));
    suolo_nuovo();
    fondo_disegna();
    nave_nuova();
}

static void comincia(int demo, int livello)
{
    g_demo = demo; g_pausa = 0;
    g_livello = livello; g_navi = 3; g_punti = 0; g_ben = PIENO;
    ex_menu_check(g_menu, ID_PAUSA, 0);
    livello_nuovo();
}

static void perduta(const char *perche)
{
    g_perche = perche;
    g_navi--;
    scoppio();
    stato(SCHIANTO);
}

static float altezza(void)
{
    int x = (int)g_x;

    return g_suolo[x < 0 ? 0 : x > LW ? LW : x] - g_y - ALTO;
}

static void toccato(void)
{
    int i;

    for (i = 0; i < N_PIAZZOLE; i++) {
        Piazzola *p = &g_p[i];

        if (g_x - PIEDI < (float)p->x0 - 2 || g_x + PIEDI > (float)p->x1 + 2) continue;
        if (g_ang > ANG_MAX || g_ang < -ANG_MAX) { perduta("Era inclinato"); return; }
        if (g_vy > VY_MAX) { perduta("Troppo veloce in discesa"); return; }
        if (g_vx > VX_MAX || g_vx < -VX_MAX) { perduta("Troppo veloce di lato"); return; }
        /* 100 the landing, up to 60 for softness, times the pad; the fuel */
        g_volte = p->volte;
        g_presi = (100 + (int)(60.0f * (1.0f - g_vy / VY_MAX))) * p->volte + (int)(g_ben / 10);
        g_punti += g_presi;
        g_y = (float)p->y - ALTO; g_ang = 0; g_vx = g_vy = 0; g_spinta = 0;
        if (!g_demo && g_punti > g_record) { g_record = g_punti; record_salva(); }
        for (i = 0; i < 26; i++)
            scintilla(g_x + g_fra(-16, 16), (float)p->y - 2, g_fra(-60, 60), g_fra(-26, 0), g_fra(0.4f, 1.0f),
                      g_fra(3, 7), 0x9098B8);
        stato(ATTERRATO);
        return;
    }
    perduta("Fuori dalla piazzola");
}

/* ! THE PILOT OF THE DEMONSTRATION reads what the player reads, and has the
 * same three keys: over the pad first, then down as slowly as it must. */
static void pilota(int *su, int *sin, int *des)
{
    int   i, meglio = 0;
    float m, dx, h, vy_ok, vuole_vx, vuole_ang, alto = 1e9f;
    int   a, b, x;

    for (i = 1; i < N_PIAZZOLE; i++) {
        float da = (float)(g_p[i].x0 + g_p[i].x1) / 2 - g_x, qui = (float)(g_p[meglio].x0 + g_p[meglio].x1) / 2 - g_x;

        if (da < 0) da = -da;
        if (qui < 0) qui = -qui;
        if (da - (float)(g_p[i].x1 - g_p[i].x0) < qui - (float)(g_p[meglio].x1 - g_p[meglio].x0)) meglio = i;
    }
    m  = (float)(g_p[meglio].x0 + g_p[meglio].x1) / 2;
    dx = m - g_x;
    /* the highest ground between here and the pad: stay above it */
    a = (int)(dx > 0 ? g_x - 16 : m); b = (int)(dx > 0 ? m : g_x + 16);
    for (x = a < 0 ? 0 : a; x <= b && x <= LW; x++) if (g_suolo[x] < alto) alto = g_suolo[x];
    h = (dx < 14 && dx > -14 ? (float)g_p[meglio].y : alto - 26) - ALTO - g_y;

    vuole_vx = dx * 0.55f;
    if (vuole_vx > 34) vuole_vx = 34;
    if (vuole_vx < -34) vuole_vx = -34;
    vuole_ang = (vuole_vx - g_vx) * 1.7f;
    if (vuole_ang > 28) vuole_ang = 28;
    if (vuole_ang < -28) vuole_ang = -28;
    vy_ok = h > 0 ? 9 + h * 0.24f : -9;
    if (vy_ok > 42) vy_ok = 42;
    if (h < 16 && dx < 14 && dx > -14 && g_vx < 6 && g_vx > -6) vuole_ang = 0;
    *sin = g_ang > vuole_ang + 2; *des = g_ang < vuole_ang - 2;
    *su  = g_vy > vy_ok || ((vuole_ang > 8 || vuole_ang < -8) && g_vy > vy_ok - 9 &&
                            g_ang * vuole_ang > 0 && g_vy > -8);
}

static void passo(float dt, int su, int sin, int des)
{
    int i;

    g_da += dt;
    for (i = 0; i < N_SCINTILLE; i++) {
        Scintilla *s = &g_sc[i];

        if (s->vita <= 0) continue;
        s->vita -= dt;
        s->x += s->vx * dt; s->y += s->vy * dt; s->vy += g_grav * 2 * dt;
        if (s->x >= 0 && s->x <= LW && s->y > g_suolo[(int)s->x]) { s->y = g_suolo[(int)s->x]; s->vy *= -0.35f; s->vx *= 0.6f; }
    }
    if (g_stato != VOLO) return;

    if (sin) g_ang -= GIRO * dt;
    if (des) g_ang += GIRO * dt;
    if (g_ang > 90) g_ang = 90;
    if (g_ang < -90) g_ang = -90;
    if (g_ben <= 0) su = 0;
    g_spinta += ((su ? 1.0f : 0.0f) - g_spinta) * dt * 14;
    if (su) {
        float r = g_ang * G_PI / 180, sn = g_sin(r), cs = g_cos(r);

        g_vx += MOTORE * sn * dt; g_vy -= MOTORE * cs * dt;
        g_ben -= CONSUMO * dt;
        if (g_ben < 0) g_ben = 0;
        if (caso_fino(100) < 60)
            scintilla(g_x - sn * 16 + g_fra(-3, 3), g_y + cs * 16, g_vx - sn * g_fra(70, 130) + g_fra(-14, 14),
                      g_vy + cs * g_fra(70, 130), g_fra(0.15f, 0.5f), g_fra(2, 5), caso_fino(2) ? 0xFFB040 : 0x60B0FF);
        if (altezza() < 46 && caso_fino(100) < 40)      /* the dust it raises */
            scintilla(g_x + g_fra(-14, 14), g_y + ALTO + altezza() - 1, g_fra(-90, 90), g_fra(-22, 0),
                      g_fra(0.3f, 0.8f), g_fra(3, 7), 0x7880A0);
    }
    g_vy += g_grav * dt;
    g_x += g_vx * dt; g_y += g_vy * dt;
    if (g_x < PIEDI) { g_x = PIEDI; if (g_vx < 0) g_vx = 0; }
    if (g_x > LW - PIEDI) { g_x = LW - PIEDI; if (g_vx > 0) g_vx = 0; }
    if (g_y < CIELO + 20) { g_y = CIELO + 20; if (g_vy < 0) g_vy = 0; }
    /* the two feet, turned with the lander, and the nose */
    {
        float r = g_ang * G_PI / 180, sn = g_sin(r), cs = g_cos(r);
        float px[3] = { g_x - PIEDI * cs - ALTO * sn, g_x + PIEDI * cs - ALTO * sn, g_x + 13 * sn };
        float py[3] = { g_y - PIEDI * sn + ALTO * cs, g_y + PIEDI * sn + ALTO * cs, g_y - 13 * cs };

        for (i = 0; i < 3; i++) {
            int x = (int)px[i];

            if (x < 0) x = 0;
            if (x > LW) x = LW;
            if (py[i] >= g_suolo[x]) { toccato(); return; }
        }
    }
}

/* --- The picture ------------------------------------------------------------- */
static void gira(float *p, int n, float sn, float cs)
{
    int i;

    for (i = 0; i < n; i++) {
        float x = p[2 * i], y = p[2 * i + 1];

        p[2 * i] = g_x + x * cs - y * sn; p[2 * i + 1] = g_y + x * sn + y * cs;
    }
}
static void pezzo(const float *q, int n, float sn, float cs, unsigned int c1, unsigned int c2, int alfa)
{
    float p[32];

    memcpy(p, q, (unsigned int)n * 2 * sizeof(float));
    gira(p, n, sn, cs);
    forma_poligono(&g_t, p, n, c1, c2, alfa);
}
static void asta(float x0, float y0, float x1, float y1, float sp, float sn, float cs, unsigned int c)
{
    float p[4] = { x0, y0, x1, y1 };

    gira(p, 2, sn, cs);
    forma_tratto(&g_t, p[0], p[1], p[2], p[3], sp, c, 255);
}

static void nave_disegna(void)
{
    static const float corpo[] = { -10, -1, -6, -4, 6, -4, 10, -1, 10, 6, 7, 9, -7, 9, -10, 6 };
    static const float testa[] = { -6, -13, 6, -13, 9, -8, 7, -4, -7, -4, -9, -8 };
    static const float oro[]   = { -10, 3, 10, 3, 10, 6, 7, 9, -7, 9, -10, 6 };
    static const float vetro[] = { -4, -11.5f, 3, -11.5f, 5, -8, 3, -5.5f, -4, -5.5f, -6, -8 };
    static const float ugello[] = { -3, 9, 3, 9, 5, 13, -5, 13 };
    float r = g_ang * G_PI / 180, sn = g_sin(r), cs = g_cos(r);

    if (g_spinta > 0.06f) {
        float l = (14 + g_fra(0, 9)) * g_spinta, f1[] = { -5, 13, 5, 13, 0, 13 }, f2[] = { -2.6f, 13, 2.6f, 13, 0, 13 };

        f1[5] = 13 + l * 1.5f; f2[5] = 13 + l;
        forma_alone(&g_t, g_x - sn * 20, g_y + cs * 20, 34 * g_spinta, 0xFF9030, 150);
        pezzo(f1, 3, sn, cs, 0xFFC860, 0xFF5018, 210);
        pezzo(f2, 3, sn, cs, 0xFFFFFF, 0xA0D8FF, 240);
    }
    forma_alone(&g_t, g_x, g_y, 30, 0x5090FF, 45);
    asta(-9, 5, -PIEDI, 14, 1.8f, sn, cs, 0xB8C4E0);  asta(9, 5, PIEDI, 14, 1.8f, sn, cs, 0xB8C4E0);
    asta(-6, 9, -PIEDI, 14, 1.2f, sn, cs, 0x8A96B8);  asta(6, 9, PIEDI, 14, 1.2f, sn, cs, 0x8A96B8);
    asta(-PIEDI - 3, ALTO - 0.6f, -PIEDI + 3, ALTO - 0.6f, 2, sn, cs, 0xE8F0FF);
    asta(PIEDI - 3, ALTO - 0.6f, PIEDI + 3, ALTO - 0.6f, 2, sn, cs, 0xE8F0FF);
    pezzo(ugello, 4, sn, cs, 0x9AA4C0, 0x4A5270, 255);
    pezzo(corpo, 8, sn, cs, 0xF4F7FF, 0x98A4C8, 255);
    pezzo(oro, 6, sn, cs, 0xFFD870, 0xB07818, 255);
    pezzo(testa, 6, sn, cs, 0xFFFFFF, 0xA8B4D6, 255);
    pezzo(vetro, 6, sn, cs, 0x9CF0FF, 0x1870C8, 255);
    asta(-3, -11, 1, -11, 1.2f, sn, cs, 0xFFFFFF);
    asta(0, -13, 0, -18, 1, sn, cs, 0xC8D2EC);
    if (((int)(g_da * 2.5f) & 1) == 0)
        forma_alone(&g_t, g_x + 18.5f * sn, g_y - 18.5f * cs, 6, 0xFF4040, 255);
}

static void strumento(int x, const char *nome, const char *val, unsigned int c)
{
    tela_testo(&g_t, g_font, x, 5, nome, 0xFF8FB4E8);
    tela_testo(&g_t, g_font, x, 22, val, 0xFF000000u | c);
}

static void strumenti(void)
{
    char s[48];
    unsigned int bene = 0x70F0A8, male = 0xFF7060;
    float vx = g_vx < 0 ? -g_vx : g_vx, a = g_ang < 0 ? -g_ang : g_ang, h = altezza();
    int   i, l;

    snprintf(s, sizeof(s), "%d", g_punti);          strumento(12, "PUNTI", s, 0xFFFFFF);
    snprintf(s, sizeof(s), "%d", g_record);         strumento(92, "RECORD", s, 0xFFFFFF);
    snprintf(s, sizeof(s), "%d", g_livello);        strumento(172, "LIVELLO", s, 0xFFFFFF);
    tela_testo(&g_t, g_font, 246, 5, "NAVI", 0xFF8FB4E8);
    for (i = 0; i < g_navi && i < 6; i++) {
        float p[] = { 0, -6, 5, 0, 5, 5, -5, 5, -5, 0 };

        forma_gemma(&g_t, 252.0f + (float)i * 14, 30, p, 5, 0x60B8FF, 255);
    }
    tela_testo(&g_t, g_font, 312, 5, "CARBURANTE", 0xFF8FB4E8);
    tela_tondo(&g_t, 312, 24, 142, 12, 5, 0x0A1028);
    l = (int)(138.0f * g_ben / PIENO);
    if (l > 138) l = 138;
    if (l > 1) {
        unsigned int c = g_ben > 500 ? 0x3CD890 : g_ben > 220 ? 0xF0B838 : 0xF05040;

        tela_tondo(&g_t, 314, 26, l, 8, 4, c);
        tela_velo(&g_t, 317, 27, l > 6 ? l - 6 : 0, 2, 0xFFFFFF, 110);
    }
    snprintf(s, sizeof(s), "%d", h > 0 ? (int)h : 0);  strumento(474, "QUOTA", s, 0xFFFFFF);
    snprintf(s, sizeof(s), "%s%d", g_vy < 0 ? "-" : "", (int)(g_vy < 0 ? -g_vy : g_vy));
    strumento(540, "DISCESA", s, g_vy > VY_MAX ? male : bene);
    snprintf(s, sizeof(s), "%s%d", g_vx < -0.5f ? "< " : g_vx > 0.5f ? "> " : "", (int)vx);
    strumento(620, "LATO", s, vx > VX_MAX ? male : bene);
    snprintf(s, sizeof(s), "%s%d", g_ang < -0.5f ? "< " : g_ang > 0.5f ? "> " : "", (int)a);
    strumento(680, "ANGOLO", s, a > ANG_MAX ? male : bene);
}

/* A glass panel in the middle, a title and up to three lines. */
static void riquadro(const char *titolo, unsigned int c, const char *r1, const char *r2, const char *r3)
{
    int w = 420, h = 172, x = (LW - w) / 2, y = 170;

    scena_tocca(&g_s, (float)x, (float)y, (float)w, (float)h);
    tela_velo(&g_t, x + 2, y + 2, w - 4, h - 4, 0x0A1238, 190);
    tela_velo(&g_t, x + 2, y + 2, w - 4, 40, 0xFFFFFF, 18);
    tela_bordo(&g_t, x, y, w, h, 0x5AA8E8);
    tela_bordo(&g_t, x + 1, y + 1, w - 2, h - 2, 0x24407C);
    tela_testo_c(&g_t, g_grande, LW / 2, y + 18, titolo, 0xFF000000u | c);
    if (r1) tela_testo_c(&g_t, g_medio, LW / 2, y + 74, r1, 0xFFFFFFFF);
    if (r2) tela_testo_c(&g_t, g_medio, LW / 2, y + 100, r2, 0xFFC8DCFF);
    if (r3) tela_testo_c(&g_t, g_font, LW / 2, y + 138, r3, 0xFF8FB4E8);
}

static void fotogramma(void)
{
    int  i, con = 0;
    char s[96];

    scena_tocca(&g_s, 0, 0, LW, CIELO - 3);
    if (g_stato == VOLO || g_stato == ATTERRATO) scena_tocca(&g_s, g_x - 40, g_y - 40, 80, 100);
    for (i = 0; i < N_SCINTILLE; i++)
        if (g_sc[i].vita > 0) scena_tocca(&g_s, g_sc[i].x - g_sc[i].r, g_sc[i].y - g_sc[i].r, 2 * g_sc[i].r, 2 * g_sc[i].r);
    if (g_stato == TITOLO || g_pausa || g_stato == FINITA || g_da > 0.7f) con = g_stato != VOLO || g_pausa;
    if (con || g_riquadro) scena_tocca(&g_s, 160, 160, 440, 200);
    g_riquadro = con;
    scena_pulisci(&g_s);

    for (i = 0; i < N_SCINTILLE; i++) {
        Scintilla *k = &g_sc[i];

        if (k->vita > 0 && k->y > CIELO) forma_alone(&g_t, k->x, k->y, k->r, k->c, (int)(230 * k->vita / k->tutta));
    }
    if (g_stato == VOLO || g_stato == ATTERRATO) nave_disegna();
    strumenti();
    if (con) {
        if (g_pausa) riquadro("Pausa", 0xFFE090, "P o Spazio per riprendere", 0, 0);
        else if (g_stato == TITOLO)
            riquadro("EXLander", 0x9CE4FF, "Porta il modulo su una piazzola, piano e dritto",
                     "Frecce: gira e accende il motore", "Invio o Spazio per cominciare");
        else if (g_stato == ATTERRATO) {
            snprintf(s, sizeof(s), "+%d punti  (piazzola x%d)", g_presi, g_volte);
            riquadro("Atterrato!", 0x80F8B0, s, "Riparte col carburante che resta, piu' un rifornimento",
                     "Spazio per il prossimo livello");
        } else if (g_stato == SCHIANTO) {
            snprintf(s, sizeof(s), "Moduli rimasti: %d", g_navi);
            riquadro("Perduto", 0xFF8870, g_perche, s, "Spazio per riprovare");
        } else if (g_stato == FINITA) {
            snprintf(s, sizeof(s), "%d punti, livello %d", g_punti, g_livello);
            riquadro("Missione finita", 0xFFC070, s,
                     g_demo ? "Era una dimostrazione" : g_punti && g_punti >= g_record ? "E' il nuovo record!" : 0,
                     "Invio o Spazio per una partita nuova");
        }
    }
    if (g_demo) tela_testo(&g_t, g_font, 12, CIELO + 6, "Dimostrazione: Invio per giocare", 0xFFFFE090);
    if (g_demo) scena_tocca(&g_s, 8, CIELO, 260, 26);
    scena_mostra(&g_s);
}

/* What comes after a landing, a crash, the end. */
static void avanti(void)
{
    switch (g_stato) {
    case TITOLO: case FINITA:
        comincia(0, 1);
        break;
    case ATTERRATO:
        if (g_da < 0.7f) return;
        g_livello++;
        g_ben += 420;
        if (g_ben > PIENO) g_ben = PIENO;
        livello_nuovo();
        break;
    case SCHIANTO:
        if (g_da < 0.7f) return;
        if (g_navi <= 0) { stato(FINITA); return; }
        if (g_ben < 500) g_ben = 500;
        nave_nuova();
        break;
    }
}

static void pausa(int si)
{
    if (g_stato != VOLO) si = 0;
    if (si == g_pausa) return;
    g_pausa = si;
    ex_menu_check(g_menu, ID_PAUSA, si);
}

/* --- The window -------------------------------------------------------------- */
static void istruzioni(void)
{
    ex_dlg_testo("Istruzioni di EXLander",
        "LO SCOPO\n"
        "Posare il modulo lunare su una delle quattro piazzole accese. Ognuna "
        "moltiplica i punti: piu' e' stretta, piu' vale (x1, x2, x3, x5).\n"
        "\n"
        "COME SI ATTERRA\n"
        "Tutti e due i piedi sulla piazzola, dritto (meno di 9 gradi), piano in "
        "discesa (meno di 26) e quasi fermo di lato (meno di 14). In alto DISCESA, "
        "LATO e ANGOLO sono verdi quando vanno bene e rossi quando no.\n"
        "\n"
        "IL MOTORE\n"
        "Spinge dalla parte dove guarda la punta: per frenare di lato bisogna "
        "inclinarsi. Consuma carburante, e quando finisce si cade. Ogni atterraggio "
        "ne rende un po'.\n"
        "\n"
        "I LIVELLI\n"
        "Il suolo cambia, diventa piu' aspro e la gravita' cresce. I moduli sono tre.\n"
        "\n"
        "I TASTI\n"
        "Freccia su, W o Spazio: motore.  Frecce sinistra e destra, A e D: gira.\n"
        "P: pausa.  F2: nuova partita.  F4: dimostrazione.  Ctrl+Q: esci.\n"
        "Se un'altra finestra prende la tastiera, il gioco va in pausa.");
}

static void informazioni(void)
{
    char t[640];

    exinfo_testo(t, sizeof(t), "EXLander", VERSIONE_APP,
                 "L'atterraggio sulla luna: motore, gravita' e quattro piazzole.");
    ex_dlg_avviso("Informazioni su", t);
}

static int tasto(unsigned int wp)
{
    unsigned int c = wp & KBD_KEY_MASK;

    if (wp & KBD_MOD_CTRL) {
        if ((c | 32) == 'q') { g_via = 1; return 1; }
        if ((c | 32) == 'n') { comincia(0, 1); return 1; }
        return 0;
    }
    if (c == KBD_K_F(2)) { comincia(0, 1); return 1; }
    if (c == KBD_K_F(4)) { comincia(1, 1); return 1; }
    if (c == '\r' || c == '\n') {
        if (g_demo) comincia(0, 1);
        else if (g_pausa) pausa(0);
        else avanti();
        return 1;
    }
    if (g_demo) return 0;
    if ((c | 32) == 'p') { pausa(!g_pausa); return 1; }
    if (g_pausa) { if (c == ' ') { pausa(0); return 1; } return 0; }
    if (g_stato != VOLO) { if (c == ' ') { avanti(); return 1; } return 0; }
    if (c == ' ' || c == KBD_K_UP || (c | 32) == 'w') { g_tocco_su = 1; return 1; }
    if (c == KBD_K_LEFT || (c | 32) == 'a') { g_tocco_sin = 1; return 1; }
    if (c == KBD_K_RIGHT || (c | 32) == 'd') { g_tocco_des = 1; return 1; }
    return 0;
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
        case ID_NUOVA:  comincia(0, 1); break;
        case ID_PAUSA:  if (!g_demo) pausa(!g_pausa); break;
        case ID_DEMO:   comincia(1, 1); break;
        case ID_RECORD: {
            char t[80];

            snprintf(t, sizeof(t), "Il record e' di %d punti.", g_record);
            ex_dlg_avviso("EXLander", t);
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
    float        resto = 0;
    int          i, demo = 0, livello = 1;
    ExMsg        m;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-dimostra") == 0) demo = 1;
        else if (strcmp(argv[i], "-livello") == 0 && i + 1 < argc) livello = atoi(argv[++i]);
    }
    if (livello < 1) livello = 1;
    caso_semina();
    g_record = gioco_cfg_intero(NOME_CFG, "record", 0);
    if (!tela_crea(&g_t, LW, LH) || !tela_crea(&g_fondo, LW, LH)) {
        printf("exlander: memoria insufficiente.\n");
        return 1;
    }
    tela_rett(&g_t, 0, 0, LW, LH, 0x050818);
    g_font   = ex_font_find(EX_FAMILY_SANS, 13, 0, 0);
    g_medio  = ex_font_find(EX_FAMILY_SANS, 16, 0, 0);
    g_grande = ex_font_find(EX_FAMILY_SANS, 32, 1, 0);
    g_f = ex_create("window", "EXLander", EX_CAPTION | EX_BORDER | EX_CLOSEBOX,
                    EX_AUTO, EX_AUTO, LW, GIOCO_MENU_H + LH, 0, 0, proc);
    if (!g_f) {
        printf("exlander: il server a finestre non risponde.\n");
        printf("          Avvialo con:  exwin\n");
        return 1;
    }
    g_menu = ex_menu_bar(g_f);
    ex_menu_add_item(g_menu, "Partita", "Nuova\tF2", ID_NUOVA);
    ex_menu_add_item(g_menu, "Partita", "Pausa\tP", ID_PAUSA);
    ex_menu_add_item(g_menu, "Partita", "Dimostrazione\tF4", ID_DEMO);
    ex_menu_add_item(g_menu, "Partita", "Record", ID_RECORD);
    ex_menu_add_item(g_menu, "Partita", "-", 0);
    ex_menu_add_item(g_menu, "Partita", "Esci\tCtrl+Q", ID_ESCI);
    ex_menu_add_item(g_menu, "Info", "Istruzioni", ID_ISTR);
    ex_menu_add_item(g_menu, "Info", "Informazioni su", ID_INFO);
    ex_default_proc(g_f, EXM_PAINT, 0, 0);

    scena_inizia(&g_s, g_f, &g_t, &g_fondo);
    g_livello = livello; g_navi = 3; g_ben = PIENO;
    livello_nuovo();
    if (demo) comincia(1, livello);
    else stato(TITOLO);
    fotogramma();
    ex_update(g_f);

    prima = uptime_ms();
    while (!g_via) {
        unsigned char giu[64];
        unsigned int  ora;
        int           su, sin, des;

        while (!g_via && ex_peek_message(&m)) ex_dispatch(&m);
        ora = uptime_ms();
        /* a dialog kept us, or the machine did: no leap forward */
        resto += (float)(ora - prima > 100u ? 100u : ora - prima) / 1000.0f;
        prima = ora;

        if (!tasti_tenuti(giu)) { if (!g_demo) pausa(1); }
        su  = g_tocco_su  | TENUTO(giu, T_SU) | TENUTO(giu, T_SPAZIO) | TENUTO(giu, T_W);
        sin = g_tocco_sin | TENUTO(giu, T_SIN) | TENUTO(giu, T_A);
        des = g_tocco_des | TENUTO(giu, T_DES) | TENUTO(giu, T_D);
        g_tocco_su = g_tocco_sin = g_tocco_des = 0;
        if (g_pausa) resto = 0;
        while (resto >= PASSO_S) {
            if (g_demo && g_stato == VOLO) pilota(&su, &sin, &des);
            passo(PASSO_S, su, sin, des);
            resto -= PASSO_S;
        }
        if (g_demo && g_stato != VOLO && g_da > 2.5f) {
            if (g_stato == FINITA) comincia(1, 1);
            else avanti();
        }
        fotogramma();
        if (g_demo && ++conta % 300 == 0) printf("exlander: livello %d, punti %d, navi %d\n", g_livello, g_punti, g_navi);
        ora = uptime_ms() - ora;
        /* at least 5 ms asleep: the server and the others work too */
        usleep((ora + 5u < FOTO_MS ? FOTO_MS - ora : 5u) * 1000u);
    }
    return 0;
}
