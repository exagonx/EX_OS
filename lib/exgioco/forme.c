/* =============================================================================
 * lib/exgioco/forme.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 * Shapes, glows and frames for the games that move: see forme.h
 * ============================================================================= */
#include "libc.h"
#include "forme.h"

#define OPACO     0xFF000000u
#define ANGOLI    64
#define LARGA_MAX 2048              /* pixels of a row a polygon may cover */

extern int exwin_tasti_giu(unsigned char giu[64]);      /* libexwin.so */

float g_sin(float x)
{
    float q;

    x -= (float)(int)(x / (2 * G_PI)) * 2 * G_PI;
    if (x > G_PI) x -= 2 * G_PI;
    if (x < -G_PI) x += 2 * G_PI;
    if (x > G_PI / 2) x = G_PI - x;
    if (x < -G_PI / 2) x = -G_PI - x;
    q = x * x;
    return x * (1 - q / 6 * (1 - q / 20 * (1 - q / 42 * (1 - q / 72))));
}
float g_cos(float x) { return g_sin(x + G_PI / 2); }

float g_radq(float x)
{
    union { float f; unsigned int u; } v;
    int i;

    if (x <= 0) return 0;
    v.f = x;
    v.u = (v.u >> 1) + 0x1FC00000u;
    for (i = 0; i < 3; i++) v.f = 0.5f * (v.f + x / v.f);
    return v.f;
}

float g_fra(float a, float b) { return a + (b - a) * (float)(caso() & 0xFFFF) / 65535.0f; }

unsigned int colore_hsv(int h, int s, int v)
{
    int f, p, q, t, r, g, b;

    h %= 360; if (h < 0) h += 360;
    f = (h % 60) * 255 / 60;
    p = v * (255 - s) / 255;
    q = v * (255 - s * f / 255) / 255;
    t = v * (255 - s * (255 - f) / 255) / 255;
    switch (h / 60) {
    case 0:  r = v; g = t; b = p; break;
    case 1:  r = q; g = v; b = p; break;
    case 2:  r = p; g = v; b = t; break;
    case 3:  r = p; g = q; b = v; break;
    case 4:  r = t; g = p; b = v; break;
    default: r = v; g = p; b = q; break;
    }
    return OPACO | (unsigned int)(r << 16 | g << 8 | b);
}

static int pavimento(float v) { int i = (int)v; return (float)i > v ? i - 1 : i; }

/* Four lines a pixel row; on each, exact horizontal coverage. */
void forma_poligono(Tela *t, const float *xy, int n, unsigned int c1, unsigned int c2, int alfa)
{
    static float cop[LARGA_MAX + 2];
    float minx = 1e9f, maxx = -1e9f, miny = 1e9f, maxy = -1e9f;
    int   i, x, y, sx0, sx1, sy0, sy1;

    if (n < 3 || n > ANGOLI || alfa <= 0) return;
    for (i = 0; i < n; i++) {
        if (xy[2 * i] < minx) minx = xy[2 * i];
        if (xy[2 * i] > maxx) maxx = xy[2 * i];
        if (xy[2 * i + 1] < miny) miny = xy[2 * i + 1];
        if (xy[2 * i + 1] > maxy) maxy = xy[2 * i + 1];
    }
    if (maxx < 0 || maxy < 0 || minx >= (float)t->w || miny >= (float)t->h) return;
    sx0 = minx < 0 ? 0 : pavimento(minx);
    sy0 = miny < 0 ? 0 : pavimento(miny);
    sx1 = maxx >= (float)t->w ? t->w - 1 : pavimento(maxx);
    sy1 = maxy >= (float)t->h ? t->h - 1 : pavimento(maxy);
    if (sx1 - sx0 >= LARGA_MAX) sx1 = sx0 + LARGA_MAX - 1;

    for (y = sy0; y <= sy1; y++) {
        unsigned int *riga = &t->px[y * t->w], c;
        int           k, larga = sx1 - sx0 + 1;

        for (x = 0; x < larga; x++) cop[x] = 0;
        for (k = 0; k < 4; k++) {
            float ly = (float)y + (k + 0.5f) / 4.0f, inc[ANGOLI];
            int   m = 0, j;

            for (i = 0; i < n; i++) {
                const float *a = &xy[2 * i], *b = &xy[2 * ((i + 1) % n)];

                if ((a[1] <= ly) == (b[1] <= ly)) continue;
                inc[m] = a[0] + (ly - a[1]) * (b[0] - a[0]) / (b[1] - a[1]);
                for (j = m++; j > 0 && inc[j - 1] > inc[j]; j--) {
                    float s = inc[j]; inc[j] = inc[j - 1]; inc[j - 1] = s;
                }
            }
            for (j = 0; j + 1 < m; j += 2) {
                float da = inc[j] - (float)sx0, a = inc[j + 1] - (float)sx0;
                int   p, q;

                if (da < 0) da = 0;
                if (a > (float)larga) a = (float)larga;
                if (a <= da) continue;
                p = (int)da; q = (int)a;
                if (p == q) { cop[p] += (a - da) * 0.25f; continue; }
                cop[p] += ((float)(p + 1) - da) * 0.25f;
                for (x = p + 1; x < q; x++) cop[x] += 0.25f;
                if (q < larga) cop[q] += (a - (float)q) * 0.25f;
            }
        }
        c = c1 == c2 || maxy - miny < 1 ? c1
          : colore_mescola(c2, c1, (int)(((float)y + 0.5f - miny) * 255.0f / (maxy - miny)));
        for (x = 0; x < larga; x++) {
            int a = (int)(cop[x] * (float)alfa + 0.5f);

            if (a > 0) riga[sx0 + x] = colore_mescola(c, riga[sx0 + x], a > 255 ? 255 : a);
        }
    }
}

void forma_tratto(Tela *t, float x0, float y0, float x1, float y1, float spesso,
                  unsigned int c, int alfa)
{
    float dx = x1 - x0, dy = y1 - y0, l = g_radq(dx * dx + dy * dy), p[8];

    if (l < 0.01f) return;
    dx = dx / l * spesso / 2; dy = dy / l * spesso / 2;
    p[0] = x0 - dy; p[1] = y0 + dx; p[2] = x1 - dy; p[3] = y1 + dx;
    p[4] = x1 + dy; p[5] = y1 - dx; p[6] = x0 + dy; p[7] = y0 - dx;
    forma_poligono(t, p, 4, c, c, alfa);
}

void forma_alone(Tela *t, float cx, float cy, float r, unsigned int c, int forza)
{
    int cr = (int)(c >> 16 & 255), cg = (int)(c >> 8 & 255), cb = (int)(c & 255);
    int x, y, x0 = pavimento(cx - r), x1 = pavimento(cx + r), y0 = pavimento(cy - r), y1 = pavimento(cy + r);

    if (r < 0.5f || forza <= 0) return;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= t->w) x1 = t->w - 1;
    if (y1 >= t->h) y1 = t->h - 1;
    for (y = y0; y <= y1; y++)
        for (x = x0; x <= x1; x++) {
            float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy;
            float k = 1.0f - (dx * dx + dy * dy) / (r * r);
            unsigned int *p = &t->px[y * t->w + x];
            int f, rr, gg, bb;

            if (k <= 0) continue;
            f = (int)(k * k * (float)forza);
            rr = (int)(*p >> 16 & 255) + cr * f / 255;
            gg = (int)(*p >> 8 & 255) + cg * f / 255;
            bb = (int)(*p & 255) + cb * f / 255;
            *p = OPACO | (unsigned int)((rr > 255 ? 255 : rr) << 16 | (gg > 255 ? 255 : gg) << 8 |
                                        (bb > 255 ? 255 : bb));
        }
}

void forma_gemma(Tela *t, float cx, float cy, const float *xy, int n, unsigned int c, int alfa)
{
    float p[2 * ANGOLI];
    int   i;

    if (n < 3 || n > ANGOLI) return;
    for (i = 0; i < n; i++) {
        const float *a = &xy[2 * i], *b = &xy[2 * ((i + 1) % n)];
        float mx = a[0] + b[0], my = a[1] + b[1], l = g_radq(mx * mx + my * my);
        float luce = l > 0.01f ? -(mx * 0.55f + my * 0.83f) / l : 0;    /* 1 = facing it */
        unsigned int f = luce > 0 ? colore_mescola(0xFFFFFF, c, (int)(luce * 150))
                                  : colore_mescola(0x000018, c, (int)(-luce * 130));

        p[0] = cx; p[1] = cy;
        p[2] = cx + a[0]; p[3] = cy + a[1];
        p[4] = cx + b[0]; p[5] = cy + b[1];
        forma_poligono(t, p, 3, f, f, alfa);
    }
    for (i = 0; i < n; i++) { p[2 * i] = cx + xy[2 * i] * 0.5f; p[2 * i + 1] = cy + xy[2 * i + 1] * 0.5f; }
    forma_poligono(t, p, n, colore_mescola(0xFFFFFF, c, 150), c, alfa * 3 / 4);
    for (i = 0; i < n; i++) {               /* the edge, thin and bright */
        const float *a = &xy[2 * i], *b = &xy[2 * ((i + 1) % n)];

        forma_tratto(t, cx + a[0], cy + a[1], cx + b[0], cy + b[1], 1.0f,
                     colore_mescola(0xFFFFFF, c, 120), alfa * 3 / 5);
    }
}

/* --- Frames --------------------------------------------------------------- */
void scena_inizia(Scena *s, ExWindow f, Tela *t, Tela *fondo)
{
    s->f = f; s->t = t; s->fondo = fondo;
    s->px0 = s->py0 = s->px1 = s->py1 = 0;
    scena_tutta(s);
}

void scena_tutta(Scena *s) { s->x0 = s->y0 = 0; s->x1 = s->t->w; s->y1 = s->t->h; }

void scena_tocca(Scena *s, float x, float y, float w, float h)
{
    int a = pavimento(x) - 1, b = pavimento(y) - 1, c = pavimento(x + w) + 2, d = pavimento(y + h) + 2;

    if (a < 0) a = 0;
    if (b < 0) b = 0;
    if (c > s->t->w) c = s->t->w;
    if (d > s->t->h) d = s->t->h;
    if (a >= c || b >= d) return;
    if (s->x1 <= s->x0) { s->x0 = a; s->y0 = b; s->x1 = c; s->y1 = d; return; }
    if (a < s->x0) s->x0 = a;
    if (b < s->y0) s->y0 = b;
    if (c > s->x1) s->x1 = c;
    if (d > s->y1) s->y1 = d;
}

/* ! AFTER scena_tocca: what this frame will touch and what the last one
 * touched, both from the still part, or the shapes would pile up. */
void scena_pulisci(Scena *s)
{
    int x0 = s->x0, y0 = s->y0, x1 = s->x1, y1 = s->y1;

    if (s->px1 > s->px0) scena_tocca(s, (float)s->px0 + 1, (float)s->py0 + 1,
                                     (float)(s->px1 - s->px0 - 3), (float)(s->py1 - s->py0 - 3));
    s->px0 = x0; s->py0 = y0; s->px1 = x1; s->py1 = y1;
    if (s->x1 > s->x0)
        tela_copia(s->t, s->x0, s->y0, s->fondo, s->x0, s->y0, s->x1 - s->x0, s->y1 - s->y0, 0);
}

void scena_mostra(Scena *s)
{
    if (s->x1 > s->x0) {
        tela_mostra(s->f, s->t, s->x0, s->y0, s->x1 - s->x0, s->y1 - s->y0);
        ex_update_rect(s->f, s->x0, GIOCO_MENU_H + s->y0, s->x1 - s->x0, s->y1 - s->y0);
    }
    s->x0 = s->y0 = s->x1 = s->y1 = 0;
}

int tasti_tenuti(unsigned char giu[64])
{
    int r = exwin_tasti_giu(giu);

    return r != 0;
}
