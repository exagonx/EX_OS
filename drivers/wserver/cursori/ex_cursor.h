/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ex_cursor.h - cursori "cristallo" per ExWin (EX-OS)
 *
 * Cursore software con canale alfa: niente libc, solo <stdint.h>,
 * <stdbool.h>, <stddef.h>. Funziona in kernel o in userspace.
 *
 * Due modi d'uso:
 *   A) framebuffer diretto  -> ex_cursor_init/set/move/tick/hide/show
 *      (salva i pixel sotto il cursore e li ripristina: "save-under")
 *   B) compositor con back buffer -> ex_cursor_compose() per ultimo
 *      in ogni frame, ex_cursor_frame_at() per l'animazione.
 */
#ifndef EX_CURSOR_H
#define EX_CURSOR_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define EX_CURSOR_MAX 64            /* lato massimo di un cursore in pixel */

typedef enum {
    EX_CUR_ARROW = 0,               /* puntatore normale                  */
    EX_CUR_TEXT,                    /* I-beam sopra il testo              */
    EX_CUR_BUSY,                    /* freccia + clessidra: sistema carico */
    EX_CUR_WAIT,                    /* clessidra animata: caricamento     */
    EX_CUR_HAND,                    /* mano: un collegamento (voce 139)   */
    EX_CUR_SIZE_WE,                 /* ridimensiona sinistra-destra       */
    EX_CUR_SIZE_NS,                 /* ridimensiona su-giu'               */
    EX_CUR_SIZE_NWSE,               /* ridimensiona in diagonale \        */
    EX_CUR_SIZE_NESW,               /* ridimensiona in diagonale /        */
    EX_CUR_COUNT
} ex_cursor_shape_t;

typedef struct {
    uint16_t w, h;                  /* dimensione (32x32)                 */
    int16_t  hot_x, hot_y;          /* hotspot: il pixel che "punta"      */
    uint16_t nframes;               /* 1 = statico                        */
    const uint32_t *const *frames;  /* 0xAARRGGBB non premoltiplicato     */
    const uint16_t *ms;             /* durata di ogni fotogramma in ms    */
} ex_cursor_def_t;

extern const ex_cursor_def_t ex_cursor_defs[EX_CUR_COUNT];
/* (3/12/2026, voce 139 D14) the same shapes at 48 px for large screens, and
 * the table in use: ex_cursor_size(32 or 48) switches it; everything in
 * ex_cursor.c and the server draws from ex_cursor_tab. */
extern const ex_cursor_def_t ex_cursor_defs48[EX_CUR_COUNT];
extern const ex_cursor_def_t *ex_cursor_tab;
void ex_cursor_size(unsigned int side);

/* Formato del framebuffer (ordine dei byte in memoria, little-endian) */
typedef enum {
    EX_FB_XRGB8888 = 0,             /* 32 bpp, byte B,G,R,X (VBE / GOP BGR) */
    EX_FB_XBGR8888,                 /* 32 bpp, byte R,G,B,X (GOP RGB)       */
    EX_FB_RGB888,                   /* 24 bpp, byte B,G,R                   */
    EX_FB_RGB565                    /* 16 bpp                               */
} ex_fb_format_t;

typedef struct {
    uint8_t       *base;            /* primo pixel (riga 0, colonna 0)    */
    uint32_t       pitch;           /* byte per riga                      */
    uint32_t       width, height;   /* in pixel                           */
    ex_fb_format_t fmt;
} ex_fb_t;

/* ---- Modo A: framebuffer diretto con save-under ---------------------- */

/* Prepara il modulo; il cursore parte nascosto, freccia, in (0,0). */
void ex_cursor_init(ex_fb_t *fb, uint32_t now_ms);

/* Cambia forma (riparte dal fotogramma 0 se diversa). */
void ex_cursor_set(ex_cursor_shape_t shape, uint32_t now_ms);

/* Sposta il cursore: (x, y) e' la posizione del mouse = hotspot. */
void ex_cursor_move(int x, int y);

/* Da chiamare spesso (10-20 ms) dal ciclo del WM o da un timer:
 * avanza l'animazione e ridisegna se serve. true = fotogramma cambiato. */
bool ex_cursor_tick(uint32_t now_ms);

/* Prima di disegnare nel framebuffer dove c'e' il cursore: hide(),
 * disegna, poi show(). Le chiamate si possono annidare. */
void ex_cursor_hide(void);
void ex_cursor_show(void);

/* Rettangolo occupato dal cursore (per i dirty rect). false se nascosto. */
bool ex_cursor_rect(int *x, int *y, int *w, int *h);

ex_cursor_shape_t ex_cursor_get(void);

/* ---- Modo B: compositor con back buffer -------------------------------- */

/* Disegna (fonde) il cursore nel buffer dst con hotspot in (x, y). */
void ex_cursor_compose(const ex_fb_t *dst, int x, int y,
                       ex_cursor_shape_t shape, uint16_t frame);

/* Fotogramma da mostrare dopo (now_ms - start_ms) millisecondi. */
uint16_t ex_cursor_frame_at(ex_cursor_shape_t shape,
                            uint32_t start_ms, uint32_t now_ms);

#endif /* EX_CURSOR_H */
