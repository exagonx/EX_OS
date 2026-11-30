/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Test su Linux (host) del modulo cursore.
 *   gcc -std=c99 -O2 -Wall -Wextra -Iinclude test/anteprima_host.c src/ex_cursor_data.c -o anteprima
 *   ./anteprima      -> anteprima_xrgb.ppm, anteprima_565.ppm, anteprima_888.ppm
 * Include ex_cursor.c per poter verificare anche la funzione di fusione.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/ex_cursor.c"

#define W 360
#define H 120

static const uint32_t bands[3] = { 0xFFFFFF, 0x3A6EA5, 0x111418 };

static void fill(ex_fb_t *fb)
{
    for (uint32_t y = 0; y < fb->height; y++)
        for (uint32_t x = 0; x < fb->width; x++) {
            uint32_t c = bands[y * 3 / fb->height];
            uint32_t v;
            if (fb->fmt == EX_FB_RGB565)
                v = ((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x1F);
            else
                v = c;
            fb_put(fb, (int)x, (int)y, v);
        }
}

static void to_rgb(const ex_fb_t *fb, int x, int y, uint8_t out[3])
{
    uint32_t v = fb_get(fb, x, y);
    if (fb->fmt == EX_FB_RGB565) {
        uint32_t r = (v >> 11) & 0x1F, g = (v >> 5) & 0x3F, b = v & 0x1F;
        out[0] = (uint8_t)(r << 3 | r >> 2);
        out[1] = (uint8_t)(g << 2 | g >> 4);
        out[2] = (uint8_t)(b << 3 | b >> 2);
    } else {
        out[0] = (uint8_t)(v >> 16);
        out[1] = (uint8_t)(v >> 8);
        out[2] = (uint8_t)v;
    }
}

static void write_ppm(const ex_fb_t *fb, const char *name)
{
    FILE *f = fopen(name, "wb");
    if (!f) { perror(name); exit(1); }
    fprintf(f, "P6\n%u %u\n255\n", fb->width, fb->height);
    for (uint32_t y = 0; y < fb->height; y++)
        for (uint32_t x = 0; x < fb->width; x++) {
            uint8_t rgb[3];
            to_rgb(fb, (int)x, (int)y, rgb);
            fwrite(rgb, 1, 3, f);
        }
    fclose(f);
}

static int test_format(ex_fb_format_t fmt, int bpp, const char *ppm)
{
    ex_fb_t fb = { 0 };
    fb.width = W;
    fb.height = H;
    fb.fmt = fmt;
    fb.pitch = W * (uint32_t)bpp + 8;            /* pitch volutamente > larghezza */
    fb.base = calloc(fb.pitch, H);
    uint8_t *orig = malloc((size_t)fb.pitch * H);
    fill(&fb);
    memcpy(orig, fb.base, (size_t)fb.pitch * H);

    /* 1) save-under: mostra, sposta, ritaglia ai bordi, anima, nascondi */
    ex_cursor_init(&fb, 0);
    ex_cursor_move(50, 30);
    ex_cursor_show();
    ex_cursor_move(-12, -7);
    ex_cursor_move(W - 3, H - 2);
    ex_cursor_set(EX_CUR_WAIT, 1000);
    ex_cursor_move(200, 60);
    int changes = 0;
    for (uint32_t t = 1000; t < 1000 + 5000; t += 10)
        changes += ex_cursor_tick(t);
    ex_cursor_hide();
    ex_cursor_hide();                              /* annidato */
    ex_cursor_show();
    ex_cursor_hide();
    ex_cursor_show();
    ex_cursor_show();                              /* visibile di nuovo */
    ex_cursor_hide();
    int restored = memcmp(orig, fb.base, (size_t)fb.pitch * H) == 0;
    printf("%-10s save-under ripristina lo sfondo: %s, cambi fotogramma in 5 s: %d\n",
           ppm, restored ? "OK" : "ERRORE", changes);

    /* 2) anteprima: i 4 cursori (WAIT in tutti i fotogrammi) sulle 3 fasce */
    for (int band = 0; band < 3; band++) {
        int y = band * (H / 3) + 4;
        ex_cursor_compose(&fb, 6, y, EX_CUR_ARROW, 0);
        ex_cursor_compose(&fb, 56, y + 15, EX_CUR_TEXT, 0);
        ex_cursor_compose(&fb, 76, y, EX_CUR_BUSY, 0);
        for (uint16_t k = 0; k < ex_cursor_defs[EX_CUR_WAIT].nframes; k++)
            ex_cursor_compose(&fb, 132 + k * 32, y + 12, EX_CUR_WAIT, k);
    }
    write_ppm(&fb, ppm);
    free(fb.base);
    free(orig);
    return restored;
}

int main(void)
{
    /* verifica esaustiva della fusione su un canale: errore massimo */
    int maxerr = 0;
    for (uint32_t a = 0; a < 256; a++)
        for (uint32_t s = 0; s < 256; s++)
            for (uint32_t d = 0; d < 256; d++) {
                uint32_t got = blend_888(d, s, a) & 0xFF;
                uint32_t want = (s * a + d * (255 - a) + 127) / 255;
                int e = (int)got - (int)want;
                if (e < 0) e = -e;
                if (e > maxerr) maxerr = e;
            }
    printf("fusione alfa: errore massimo %d su 16,7 milioni di casi\n", maxerr);

    /* frame_at: ciclo 1870 ms */
    printf("frame_at: t=0 ->%u, 399 ->%u, 400 ->%u, 1600 ->%u, 1780 ->%u, 1870 ->%u\n",
           ex_cursor_frame_at(EX_CUR_WAIT, 0, 0), ex_cursor_frame_at(EX_CUR_WAIT, 0, 399),
           ex_cursor_frame_at(EX_CUR_WAIT, 0, 400), ex_cursor_frame_at(EX_CUR_WAIT, 0, 1600),
           ex_cursor_frame_at(EX_CUR_WAIT, 0, 1780), ex_cursor_frame_at(EX_CUR_WAIT, 0, 1870));

    int ok = 1;
    ok &= test_format(EX_FB_XRGB8888, 4, "anteprima_xrgb.ppm");
    ok &= test_format(EX_FB_RGB565, 2, "anteprima_565.ppm");
    ok &= test_format(EX_FB_RGB888, 3, "anteprima_888.ppm");
    return ok && maxerr <= 1 ? 0 : 1;
}
