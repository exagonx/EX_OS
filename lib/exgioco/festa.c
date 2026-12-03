/* =============================================================================
 * lib/exgioco/festa.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * The celebration of a won game (voce 147): see exgioco.h for the three
 * kinds. Cards are sprites (carta_tela) drawn turned and scaled by inverse
 * mapping; a frame every FOTOGRAMMA_MS, the whole table laid each time.
 *
 * ! THE CLOCK DRIVES THE STEPS, NOT THE DRAWING: the first version stepped
 * once per drawn frame and stopped at DURATA_MAX_MS. In QEMU without KVM a
 * frame took hundreds of ms and the cap cut it halfway - the roses never
 * flew, EXCell never blew up. Now the motion takes one step per
 * FOTOGRAMMA_MS gone by and draws when it can: a slow PC sees fewer frames
 * of the same celebration, all of it.
 *
 * ! NO libm: the games link only the libc, so sine and cosine are a short
 * polynomial here. Good to a few millionths, far more than a pixel needs.
 * ============================================================================= */

#include "libc.h"
#include "exgioco.h"

#define FOTOGRAMMA_MS  40          /* 25 frames a second */
#define DURATA_MAX_MS  20000       /* whatever happens, it ends */
#define PI_F           3.14159265f

typedef struct {
    float x, y;                    /* centre of the card */
    float vx, vy;
    float ang, vang;               /* turn and its speed (radians, per frame) */
    float scala;
    int   carta;
    int   via;                     /* frame it starts moving */
    int   fuori;                   /* gone past the edges */
    int   sx, sy;                  /* where it lay (top left) */
    /* the rose and the circle */
    float cx, cy, fase, k, raggio;
} Volante;

typedef struct { float x, y, vx, vy; int vita; unsigned int c; } Scintilla;

/* --- Sine without libm ------------------------------------------------------ */
static float f_sin(float x)
{
    float x2;

    x -= 2.0f * PI_F * (float)(int)(x / (2.0f * PI_F));
    if (x > PI_F) x -= 2.0f * PI_F;
    else if (x < -PI_F) x += 2.0f * PI_F;
    if (x > PI_F / 2) x = PI_F - x;
    else if (x < -PI_F / 2) x = -PI_F - x;
    x2 = x * x;
    return x * (1.0f - x2 / 6.0f * (1.0f - x2 / 20.0f * (1.0f - x2 / 42.0f * (1.0f - x2 / 72.0f))));
}

static float f_cos(float x) { return f_sin(x + PI_F / 2); }

static float caso_f(void) { return (float)(caso() & 0xFFFF) / 65535.0f; }   /* 0..1 */

/* A card turned by ang and scaled, centred on (cx, cy). Each pixel of the
 * box asks the sprite where it comes from; transparent corners stay out. */
static void ruotata(Tela *t, const Tela *s, float cx, float cy, float ang, float sc)
{
    float c, sn, hw = s->w * 0.5f, hh = s->h * 0.5f, r;
    int   x0, y0, x1, y1, x, y;

    if (sc < 0.05f) return;
    c  = f_cos(ang) / sc;
    sn = f_sin(ang) / sc;
    r  = (hw + hh) * sc;                  /* more than the half diagonal */
    x0 = (int)(cx - r); y0 = (int)(cy - r);
    x1 = (int)(cx + r) + 1; y1 = (int)(cy + r) + 1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > t->w) x1 = t->w;
    if (y1 > t->h) y1 = t->h;
    for (y = y0; y < y1; y++) {
        float dy = (float)y + 0.5f - cy;
        unsigned int *riga = &t->px[y * t->w];
        for (x = x0; x < x1; x++) {
            float dx = (float)x + 0.5f - cx;
            float u = c * dx + sn * dy + hw, v = -sn * dx + c * dy + hh;
            unsigned int p, al;
            if (u < 0.0f || v < 0.0f || u >= (float)s->w || v >= (float)s->h) continue;
            p  = s->px[(int)v * s->w + (int)u];
            al = p >> 24;
            if (al == 255) riga[x] = p;
            else if (al) riga[x] = colore_mescola(p, riga[x], (int)al);
        }
    }
}

/* Each frame the table moves toward the background by `quanto` (0..255):
 * 255 clears it, less leaves a trail that fades. */
static void sfuma_verso(Tela *t, const Tela *sfondo, int quanto)
{
    int i, n = t->w * t->h;

    if (quanto >= 255) { memcpy(t->px, sfondo->px, (unsigned int)n * 4u); return; }
    for (i = 0; i < n; i++) t->px[i] = colore_mescola(sfondo->px[i], t->px[i], quanto);
}

/* A click or a key ends it; a close request ends it and is handed back. */
static int interrotta(ExWindow f, ExMsg *chiudi, int *da_chiudere)
{
    ExMsg m;

    while (ex_peek_message(&m)) {
        if (m.msg == EXM_CLOSE && m.window == f) { *chiudi = m; *da_chiudere = 1; return 1; }
        if (m.msg == EXM_KEY || m.msg == EXM_MOUSE_DOWN) return 1;
        /* paint and timer: the next frame redraws everything anyway */
    }
    return 0;
}

static int fuori_tavolo(const Tela *t, float x, float y, float margine)
{
    return x < -margine || y < -margine || x > t->w + margine || y > t->h + margine;
}

/* --- FESTA_ROSE: rhodonea curves r = R cos(k theta), one per foundation ---- */
static void rose_prepara(Volante *v, int n, const Tela *t)
{
    int i;

    for (i = 0; i < n; i++) {
        int pila = i / 13 < 4 ? i / 13 : 3;   /* who calls gives 13 per foundation */
        float r = t->w * 0.11f;
        if (r > t->h * 0.3f) r = t->h * 0.3f;
        v[i].k      = 2.0f + (float)pila;     /* 2, 3, 4, 5 petals */
        v[i].raggio = r;
        v[i].cx     = t->w * (0.125f + 0.25f * (float)pila);   /* four roses side by side */
        v[i].cy     = t->h * 0.56f;
        v[i].fase   = (float)(i % 13) * (2.0f * PI_F / 13.0f);
        v[i].via    = (12 - i % 13) * 4 + pila;   /* the king, on top, leaves first */
        v[i].scala  = 0.5f;
    }
}

/* Phase 1 (frames 0..ROSE_GIRI): each card runs its rose leaving a trail that
 * fades slowly - the petals draw themselves. Phase 2: the cards fly out from
 * the rose's centre. (Keeping every stamp was a tangle of 1400 cards.) */
#define ROSE_GIRI 110

static void rose_passo(Volante *v, int n, int fot, const Tela *t)
{
    int i;

    for (i = 0; i < n; i++) {
        float th, r;
        if (fot < v[i].via) continue;
        if (fot < ROSE_GIRI) {
            th = v[i].fase + (float)(fot - v[i].via) * 0.07f;
            r  = v[i].raggio * f_cos(v[i].k * th);
            v[i].x   = v[i].cx + r * f_cos(th);
            v[i].y   = v[i].cy + r * f_sin(th);
            v[i].ang = th * 2.0f;
            if (fot == ROSE_GIRI - 1) {
                float dx = v[i].x - v[i].cx, dy = v[i].y - v[i].cy;
                float d = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy) + 1.0f;
                v[i].vx = dx / d * (6.0f + 6.0f * caso_f());
                v[i].vy = dy / d * (6.0f + 6.0f * caso_f()) - 2.0f;
                v[i].vang = 0.25f * (caso_f() - 0.5f);
            }
        } else {
            v[i].vx *= 1.06f; v[i].vy *= 1.06f;
            v[i].x += v[i].vx; v[i].y += v[i].vy;
            v[i].ang += v[i].vang;
            v[i].scala += 0.01f;
            if (fuori_tavolo(t, v[i].x, v[i].y, 80.0f)) v[i].fuori = 1;
        }
    }
}

/* --- FESTA_GIRO: a widening circle round the middle ------------------------ */
static void giro_prepara(Volante *v, int n, const Tela *t)
{
    int i;

    for (i = 0; i < n; i++) {
        v[i].cx     = t->w * 0.5f;
        v[i].cy     = t->h * 0.5f;
        v[i].fase   = (float)i * (2.0f * PI_F / 13.0f);
        v[i].raggio = 10.0f;
        v[i].via    = n > 60 ? i : i * 2;   /* 104 cards of Spider: one a frame */
        v[i].scala  = 0.8f;
    }
}

static void giro_passo(Volante *v, int n, int fot, const Tela *t)
{
    int i;

    for (i = 0; i < n; i++) {
        float th, partenza_x, partenza_y, quota;
        if (fot < v[i].via || v[i].fuori) continue;
        th = v[i].fase + (float)(fot - v[i].via) * 0.12f;
        v[i].raggio += 2.6f + (float)(i & 3) * 0.4f;
        partenza_x = v[i].cx + v[i].raggio * f_cos(th);
        partenza_y = v[i].cy + v[i].raggio * f_sin(th) * 0.8f;
        /* the first frames slide from where the card lay into the circle */
        quota = (float)(fot - v[i].via) / 12.0f;
        if (quota < 1.0f) {
            v[i].x = v[i].x + (partenza_x - v[i].x) * quota;
            v[i].y = v[i].y + (partenza_y - v[i].y) * quota;
        } else {
            v[i].x = partenza_x;
            v[i].y = partenza_y;
        }
        v[i].ang = th + PI_F / 2;
        if (fuori_tavolo(t, v[i].x, v[i].y, 70.0f)) v[i].fuori = 1;
    }
}

/* --- FESTA_BOTTO: gather, tremble, flash, explode -------------------------- */
#define BOTTO_RACCOLTA 18
#define BOTTO_TREMA    34

static void botto_prepara(Volante *v, int n, const Tela *t)
{
    int i;

    for (i = 0; i < n; i++) {
        float a = caso_f() * 2.0f * PI_F, vel = 3.0f + 7.0f * caso_f();
        v[i].cx    = t->w * 0.5f;
        v[i].cy    = t->h * 0.45f;
        v[i].vx    = vel * f_cos(a);
        v[i].vy    = vel * f_sin(a) - 4.0f;
        v[i].vang  = 0.3f * (caso_f() - 0.5f);
        v[i].scala = 1.0f;
        v[i].fase  = caso_f() * 2.0f * PI_F;
    }
}

static void botto_passo(Volante *v, int n, int fot, const Tela *t)
{
    int i;

    for (i = 0; i < n; i++) {
        if (v[i].fuori) continue;
        if (fot < BOTTO_RACCOLTA) {
            float q = 0.2f;
            v[i].x += (v[i].cx - v[i].x) * q;
            v[i].y += (v[i].cy - v[i].y) * q;
            v[i].ang = v[i].fase * (1.0f - (float)fot / BOTTO_RACCOLTA);
        } else if (fot < BOTTO_TREMA) {
            float forza = 1.0f + (float)(fot - BOTTO_RACCOLTA) * 0.4f;
            v[i].x = v[i].cx + forza * (caso_f() - 0.5f) * 2.0f;
            v[i].y = v[i].cy + forza * (caso_f() - 0.5f) * 2.0f;
            v[i].ang = 0.08f * (caso_f() - 0.5f) * forza;
        } else {
            v[i].x += v[i].vx;
            v[i].y += v[i].vy;
            v[i].vy += 0.18f;                    /* gravity, light: they float a while */
            v[i].ang += v[i].vang;
            v[i].scala += 0.012f;
            if (fuori_tavolo(t, v[i].x, v[i].y, 90.0f)) v[i].fuori = 1;
        }
    }
}

static const unsigned int COLORI_SCINTILLA[6] = {
    0xFFF2A0, 0xFFC040, 0xFF7030, 0xFFFFFF, 0x90E0FF, 0xFF60C0
};

void festa(ExWindow f, Tela *t, int tipo, const FestaCarta *c, int n)
{
    Tela       sfondo;
    Volante   *v;
    int       *ordine;
    Scintilla *sc = NULL;
    int        n_sc = 0, i, fot, da_chiudere = 0, lampo = 0, cw = carte_w(), ch = carte_h();
    unsigned int inizio = uptime_ms(), prossimo, passo_ms = FOTOGRAMMA_MS, durata;
    const char  *lento = getenv("EXGIOCO_FESTA_MS");
    ExMsg      chiudi;

    if (n <= 0 || !tela_crea(&sfondo, t->w, t->h)) return;
    /* slow motion for tools/prova_festa.sh: a QEMU screenshot costs ~3 s */
    if (lento && atoi(lento) > 0) passo_ms = (unsigned int)atoi(lento);
    durata = DURATA_MAX_MS / FOTOGRAMMA_MS * passo_ms;
    v = (Volante *)calloc((unsigned int)n, sizeof(Volante));
    ordine = (int *)calloc((unsigned int)n, sizeof(int));
    if (!v || !ordine) { free(v); free(ordine); tela_libera(&sfondo); return; }
    memcpy(sfondo.px, t->px, (unsigned int)(t->w * t->h) * 4u);
    for (i = 0; i < n; i++) {
        v[i].carta = c[i].carta;
        v[i].sx = c[i].x;
        v[i].sy = c[i].y;
        v[i].x = (float)c[i].x + cw * 0.5f;
        v[i].y = (float)c[i].y + ch * 0.5f;
        v[i].scala = 1.0f;
    }
    if (tipo == FESTA_ROSE) rose_prepara(v, n, t);
    else if (tipo == FESTA_GIRO) giro_prepara(v, n, t);
    else {
        botto_prepara(v, n, t);
        n_sc = 160;
        sc = (Scintilla *)calloc((unsigned int)n_sc, sizeof(Scintilla));
        if (!sc) n_sc = 0;
    }
    /* drawing order: the later a card leaves, the sooner it is drawn, so
     * the next to go is on top of its pile (insertion sort, n <= 104) */
    for (i = 0; i < n; i++) {
        int j = i;
        while (j > 0 && v[ordine[j - 1]].via < v[i].via) { ordine[j] = ordine[j - 1]; j--; }
        ordine[j] = i;
    }

    fot = 0;
    for (;;) {
        unsigned int ora = uptime_ms();
        int dovuti = (int)((ora - inizio) / passo_ms), vivi = 0;

        if (ora - inizio >= durata) break;
        /* the steps the clock asks for: always at least one, so a machine
         * that cannot keep up still moves; never drawn in between */
        do {
            if (tipo == FESTA_ROSE) rose_passo(v, n, fot, t);
            else if (tipo == FESTA_GIRO) giro_passo(v, n, fot, t);
            else botto_passo(v, n, fot, t);
            if (tipo == FESTA_BOTTO) {
                if (fot == BOTTO_TREMA)
                    for (i = 0; i < n_sc; i++) {
                        float a = caso_f() * 2.0f * PI_F, vel = 3.0f + 14.0f * caso_f();
                        sc[i].x = t->w * 0.5f; sc[i].y = t->h * 0.45f;
                        sc[i].vx = vel * f_cos(a); sc[i].vy = vel * f_sin(a);
                        sc[i].vita = 25 + (int)(caso_f() * 35.0f);
                        sc[i].c = COLORI_SCINTILLA[caso_fino(6)];
                    }
                for (i = 0; i < n_sc; i++) {
                    if (sc[i].vita <= 0) continue;
                    sc[i].x += sc[i].vx; sc[i].y += sc[i].vy;
                    sc[i].vx *= 0.96f; sc[i].vy = sc[i].vy * 0.96f + 0.25f;
                    sc[i].vita--;
                }
            }
            fot++;
        } while (fot <= dovuti);

        /* the frame: the trail fades toward the table, then the cards */
        if (tipo == FESTA_ROSE) sfuma_verso(t, &sfondo, fot < ROSE_GIRI ? 30 : 90);
        else if (tipo == FESTA_GIRO) sfuma_verso(t, &sfondo, 90);
        else sfuma_verso(t, &sfondo, fot < BOTTO_TREMA ? 255 : 70);

        for (i = 0; i < n; i++) {
            const Tela *s;
            int k = ordine[i];
            if (v[k].fuori) continue;
            vivi++;
            if (fot <= v[k].via) {
                /* not gone yet: still on its pile, as it lay */
                carta_disegna(t, v[k].sx, v[k].sy, v[k].carta);
                continue;
            }
            s = carta_tela(v[k].carta);
            if (s) ruotata(t, s, v[k].x, v[k].y, v[k].ang, v[k].scala);
        }
        if (tipo == FESTA_BOTTO) {
            /* the flash: white over everything, fading in a few frames;
             * shown once even if the clock skipped its frames */
            if (fot > BOTTO_TREMA && lampo < 6) {
                tela_velo(t, 0, 0, t->w, t->h, 0xFFFFFF, 230 - lampo * 38);
                lampo++;
            }
            for (i = 0; i < n_sc; i++) {
                if (sc[i].vita <= 0) continue;
                vivi++;
                tela_disco(t, (int)sc[i].x, (int)sc[i].y, sc[i].vita > 15 ? 3 : 2, sc[i].c, 0);
            }
        }

        tela_mostra(f, t, 0, 0, t->w, t->h);
        gioco_annuncia(f, 1);
        if (!vivi && fot > 10) break;
        if (interrotta(f, &chiudi, &da_chiudere)) break;
        prossimo = inizio + (unsigned int)fot * passo_ms;
        ora = uptime_ms();
        if ((int)(prossimo - ora) > 0) usleep((prossimo - ora) * 1000u);
    }

    free(sc);
    free(ordine);
    free(v);
    tela_libera(&sfondo);
    if (da_chiudere) ex_dispatch(&chiudi);
}
