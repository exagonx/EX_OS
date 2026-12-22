/* =============================================================================
 * lib/exgioco/forme.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * What a game that MOVES wants besides tela.c (voce 191: EXLander, EXSnake):
 * shapes with fractional corners, transparency, glows, and the frames.
 *
 * ! ONLY WHAT CHANGED IS SENT TO THE SCREEN. The still part (sky, ground,
 * board) is drawn once in a second picture; a frame puts it back where the
 * moving things were, draws them where they are, and sends that rectangle.
 * ============================================================================= */
#ifndef EXGIOCO_FORME_H
#define EXGIOCO_FORME_H

#include "exgioco.h"

#define G_PI 3.14159265f

float g_sin(float x);
float g_cos(float x);
float g_radq(float x);              /* square root, 0 for a negative */
float g_fra(float a, float b);      /* a random number from a to b */

/* A filled polygon, any shape (even-odd), up to 64 corners x,y,x,y...,
 * antialiased. Colour from c1 (its top) to c2 (its bottom), over what is
 * there by alfa (0..255). */
void forma_poligono(Tela *t, const float *xy, int n, unsigned int c1, unsigned int c2, int alfa);
/* A line `spesso` pixels thick. */
void forma_tratto(Tela *t, float x0, float y0, float x1, float y1, float spesso,
                  unsigned int c, int alfa);
/* Light ADDED around a point, fading to nothing at r: glows, flames, sparks.
 * forza 0..255. */
void forma_alone(Tela *t, float cx, float cy, float r, unsigned int c, int forza);
/* A cut gem: a polygon of n corners whose facets catch a light from the top
 * left, with a bright table in the middle. xy around the centre cx, cy. */
void forma_gemma(Tela *t, float cx, float cy, const float *xy, int n, unsigned int c, int alfa);

/* hue 0..359, saturation and value 0..255 */
unsigned int colore_hsv(int h, int s, int v);

/* --- Frames --------------------------------------------------------------- */
typedef struct {
    ExWindow f;
    Tela    *t, *fondo;             /* the frame, the still part */
    int      x0, y0, x1, y1;        /* touched in this frame */
    int      px0, py0, px1, py1;    /* and in the previous one */
} Scena;

void scena_inizia(Scena *s, ExWindow f, Tela *t, Tela *fondo);
void scena_tocca(Scena *s, float x, float y, float w, float h);   /* something is drawn here */
void scena_tutta(Scena *s);                     /* the whole picture (a new still part) */
void scena_pulisci(Scena *s);                   /* before drawing: the old place back */
void scena_mostra(Scena *s);                    /* after drawing: to the screen */

/* 1 if this window has the keyboard; giu = the keys held (libexwin). A
 * server that does not answer leaves things as they were: 1, no keys. */
int  tasti_tenuti(unsigned char giu[64]);
#define TENUTO(giu, sc)  (((giu)[(sc) >> 3] >> ((sc) & 7)) & 1)
/* PC set 1 codes, + 256 after 0xE0 */
enum { T_SPAZIO = 0x39, T_A = 0x1E, T_D = 0x20, T_W = 0x11,
       T_SU = 256 + 0x48, T_GIU = 256 + 0x50, T_SIN = 256 + 0x4B, T_DES = 256 + 0x4D };

#endif
