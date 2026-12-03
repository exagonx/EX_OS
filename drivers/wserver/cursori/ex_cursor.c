/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * ex_cursor.c - cursore software con alfa per ExWin (EX-OS)
 * Nessuna dipendenza dalla libc.
 */
#include "ex_cursor.h"

/* (3/12/2026, D14) the table in use, 32 px unless the server says 48 */
const ex_cursor_def_t *ex_cursor_tab = ex_cursor_defs;

void ex_cursor_size(unsigned int side)
{
    ex_cursor_tab = side >= 48 ? ex_cursor_defs48 : ex_cursor_defs;
}

/* ------------------------------------------------------------------ */
/* Accesso ai pixel del framebuffer (valore "nativo" in un uint32_t)   */
/* ------------------------------------------------------------------ */

static inline uint32_t fb_get(const ex_fb_t *fb, int x, int y)
{
    const uint8_t *p = fb->base + (size_t)y * fb->pitch;
    switch (fb->fmt) {
    case EX_FB_RGB888:
        p += (size_t)x * 3;
        return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
    case EX_FB_RGB565:
        return ((const uint16_t *)p)[x];
    default:
        return ((const uint32_t *)p)[x];
    }
}

static inline void fb_put(const ex_fb_t *fb, int x, int y, uint32_t v)
{
    uint8_t *p = fb->base + (size_t)y * fb->pitch;
    switch (fb->fmt) {
    case EX_FB_RGB888:
        p += (size_t)x * 3;
        p[0] = (uint8_t)v;
        p[1] = (uint8_t)(v >> 8);
        p[2] = (uint8_t)(v >> 16);
        break;
    case EX_FB_RGB565:
        ((uint16_t *)p)[x] = (uint16_t)v;
        break;
    default:
        ((uint32_t *)p)[x] = v;
        break;
    }
}

/* ------------------------------------------------------------------ */
/* Fusione alfa: dst = src*a + dst*(255-a), con /255 esatto arrotondato */
/* ------------------------------------------------------------------ */

/* src e dst in 0x??RRGGBB; i byte alti di dst restano invariati */
static inline uint32_t blend_888(uint32_t dst, uint32_t src, uint32_t a)
{
    uint32_t ia = 255u - a;
    uint32_t rb = (src & 0xFF00FFu) * a + (dst & 0xFF00FFu) * ia + 0x800080u;
    uint32_t g  = (src & 0x00FF00u) * a + (dst & 0x00FF00u) * ia + 0x008000u;
    rb = ((rb + ((rb >> 8) & 0xFF00FFu)) >> 8) & 0xFF00FFu;
    g  = ((g  + ((g  >> 8) & 0x00FF00u)) >> 8) & 0x00FF00u;
    return (dst & 0xFF000000u) | rb | g;
}

static inline uint32_t swap_rb(uint32_t c)
{
    return (c & 0xFF00FF00u) | ((c >> 16) & 0xFFu) | ((c & 0xFFu) << 16);
}

static inline uint32_t blend_native(ex_fb_format_t fmt, uint32_t dst, uint32_t argb)
{
    uint32_t a = argb >> 24;
    switch (fmt) {
    case EX_FB_XBGR8888:
        return blend_888(dst, swap_rb(argb), a);
    case EX_FB_RGB565: {
        uint32_t r = (dst >> 11) & 0x1F, g = (dst >> 5) & 0x3F, b = dst & 0x1F;
        uint32_t d888 = ((r << 3 | r >> 2) << 16) | ((g << 2 | g >> 4) << 8) | (b << 3 | b >> 2);
        uint32_t o = blend_888(d888, argb, a);
        return ((o >> 8) & 0xF800u) | ((o >> 5) & 0x07E0u) | ((o >> 3) & 0x001Fu);
    }
    default:                         /* XRGB8888 e RGB888 */
        return blend_888(dst, argb, a);
    }
}

/* Disegna un fotogramma con l'hotspot in (x, y), ritagliato allo schermo */
static void draw_frame(const ex_fb_t *fb, int x, int y,
                       const ex_cursor_def_t *d, uint16_t frame)
{
    const uint32_t *src = d->frames[frame];
    int ox = x - d->hot_x, oy = y - d->hot_y;
    int x0 = ox < 0 ? -ox : 0, y0 = oy < 0 ? -oy : 0;
    int x1 = d->w, y1 = d->h;
    if (ox + x1 > (int)fb->width)  x1 = (int)fb->width - ox;
    if (oy + y1 > (int)fb->height) y1 = (int)fb->height - oy;
    for (int cy = y0; cy < y1; cy++) {
        const uint32_t *row = src + (size_t)cy * d->w;
        for (int cx = x0; cx < x1; cx++) {
            uint32_t argb = row[cx];
            uint32_t a = argb >> 24;
            if (a == 0)
                continue;
            int px = ox + cx, py = oy + cy;
            uint32_t v;
            if (a == 255 && fb->fmt != EX_FB_RGB565)
                v = fb->fmt == EX_FB_XBGR8888 ? swap_rb(argb) : argb;
            else
                v = blend_native(fb->fmt, fb_get(fb, px, py), argb);
            fb_put(fb, px, py, v);
        }
    }
}

/* ------------------------------------------------------------------ */
/* Modo A: framebuffer diretto con save-under                          */
/* ------------------------------------------------------------------ */

static struct {
    ex_fb_t          *fb;
    ex_cursor_shape_t shape;
    uint16_t          frame;
    uint32_t          frame_start;
    int               x, y;                 /* posizione del mouse      */
    int               sx, sy, sw, sh;       /* rettangolo salvato       */
    int               hidden;               /* contatore hide/show      */
    uint32_t          save[EX_CURSOR_MAX * EX_CURSOR_MAX];
} cur;

static void save_under(void)
{
    const ex_cursor_def_t *d = &ex_cursor_tab[cur.shape];
    int ox = cur.x - d->hot_x, oy = cur.y - d->hot_y;
    int x0 = ox < 0 ? 0 : ox, y0 = oy < 0 ? 0 : oy;
    int x1 = ox + d->w, y1 = oy + d->h;
    if (x1 > (int)cur.fb->width)  x1 = (int)cur.fb->width;
    if (y1 > (int)cur.fb->height) y1 = (int)cur.fb->height;
    cur.sx = x0;
    cur.sy = y0;
    cur.sw = x1 > x0 ? x1 - x0 : 0;
    cur.sh = y1 > y0 ? y1 - y0 : 0;
    for (int y = 0; y < cur.sh; y++)
        for (int x = 0; x < cur.sw; x++)
            cur.save[y * EX_CURSOR_MAX + x] = fb_get(cur.fb, cur.sx + x, cur.sy + y);
}

static void restore_under(void)
{
    for (int y = 0; y < cur.sh; y++)
        for (int x = 0; x < cur.sw; x++)
            fb_put(cur.fb, cur.sx + x, cur.sy + y, cur.save[y * EX_CURSOR_MAX + x]);
    cur.sw = cur.sh = 0;
}

static void paint(void)
{
    save_under();
    draw_frame(cur.fb, cur.x, cur.y, &ex_cursor_tab[cur.shape], cur.frame);
}

void ex_cursor_init(ex_fb_t *fb, uint32_t now_ms)
{
    cur.fb = fb;
    cur.shape = EX_CUR_ARROW;
    cur.frame = 0;
    cur.frame_start = now_ms;
    cur.x = cur.y = 0;
    cur.sw = cur.sh = 0;
    cur.hidden = 1;                  /* il primo ex_cursor_show() lo mostra */
}

void ex_cursor_hide(void)
{
    if (cur.hidden++ == 0)
        restore_under();
}

void ex_cursor_show(void)
{
    if (cur.hidden > 0 && --cur.hidden == 0)
        paint();
}

void ex_cursor_set(ex_cursor_shape_t shape, uint32_t now_ms)
{
    if (shape >= EX_CUR_COUNT || shape == cur.shape)
        return;
    ex_cursor_hide();
    cur.shape = shape;
    cur.frame = 0;
    cur.frame_start = now_ms;
    ex_cursor_show();
}

void ex_cursor_move(int x, int y)
{
    if (x == cur.x && y == cur.y)
        return;
    ex_cursor_hide();
    cur.x = x;
    cur.y = y;
    ex_cursor_show();
}

bool ex_cursor_tick(uint32_t now_ms)
{
    const ex_cursor_def_t *d = &ex_cursor_tab[cur.shape];
    if (d->nframes <= 1)
        return false;
    uint16_t old = cur.frame;
    /* sottrazione senza segno: regge il giro del contatore a 32 bit */
    while ((uint32_t)(now_ms - cur.frame_start) >= d->ms[cur.frame]) {
        cur.frame_start += d->ms[cur.frame];
        cur.frame = (uint16_t)((cur.frame + 1) % d->nframes);
    }
    if (cur.frame == old)
        return false;
    if (cur.hidden == 0) {
        restore_under();
        paint();
    }
    return true;
}

bool ex_cursor_rect(int *x, int *y, int *w, int *h)
{
    if (cur.hidden)
        return false;
    *x = cur.sx;
    *y = cur.sy;
    *w = cur.sw;
    *h = cur.sh;
    return true;
}

ex_cursor_shape_t ex_cursor_get(void)
{
    return cur.shape;
}

/* ------------------------------------------------------------------ */
/* Modo B: compositor                                                  */
/* ------------------------------------------------------------------ */

void ex_cursor_compose(const ex_fb_t *dst, int x, int y,
                       ex_cursor_shape_t shape, uint16_t frame)
{
    if (shape >= EX_CUR_COUNT)
        return;
    const ex_cursor_def_t *d = &ex_cursor_tab[shape];
    draw_frame(dst, x, y, d, (uint16_t)(frame % d->nframes));
}

uint16_t ex_cursor_frame_at(ex_cursor_shape_t shape, uint32_t start_ms, uint32_t now_ms)
{
    if (shape >= EX_CUR_COUNT)
        return 0;
    const ex_cursor_def_t *d = &ex_cursor_tab[shape];
    if (d->nframes <= 1)
        return 0;
    uint32_t cycle = 0;
    for (uint16_t i = 0; i < d->nframes; i++)
        cycle += d->ms[i];
    uint32_t t = (uint32_t)(now_ms - start_ms) % cycle;
    for (uint16_t i = 0; i < d->nframes; i++) {
        if (t < d->ms[i])
            return i;
        t -= d->ms[i];
    }
    return 0;
}
