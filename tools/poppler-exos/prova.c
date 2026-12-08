/* =============================================================================
 * tools/poppler-exos/prova.c - poppler-glib in EX-OS, as GIMP's file-pdf-load
 * uses it
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *     prova <fonts.conf> <testo.pdf> <jpx.pdf>
 *
 * testo.pdf: 200x100 pt, "EX-OS PDF" in Helvetica (not embedded: fontconfig
 * gives a face) and a red rectangle. jpx.pdf: a 64x64 green JPEG 2000 image
 * (made in EX-OS by opj_compress) drawn at 50,0 100x100. One line per check.
 * ============================================================================= */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <poppler.h>
#include <cairo.h>

static int g_no;

static void esito(int ok, const char *cosa, const char *dettaglio)
{
    printf("%s %s%s%s\n", ok ? "OK" : "NO", cosa, dettaglio ? ": " : "", dettaglio ? dettaglio : "");
    if (!ok) g_no++;
}

static PopplerPage *apri(const char *file, PopplerDocument **doc)
{
    GError *err = NULL;
    /* a file: URI wants an absolute path */
    char *ass = g_canonicalize_filename(file, NULL);
    char *uri = g_filename_to_uri(ass, NULL, &err);
    *doc = uri ? poppler_document_new_from_file(uri, NULL, &err) : NULL;
    g_free(uri);
    g_free(ass);
    if (!*doc) { esito(0, file, err ? err->message : "?"); return NULL; }
    return poppler_document_get_page(*doc, 0);
}

/* the page drawn at 1:1 on white, like GIMP's import at 72 dpi */
static cairo_surface_t *disegna(PopplerPage *p)
{
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 200, 100);
    cairo_t *cr = cairo_create(s);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_paint(cr);
    poppler_page_render(p, cr);
    cairo_destroy(cr);
    cairo_surface_flush(s);
    return s;
}

static void pixel(cairo_surface_t *s, int x, int y, int *r, int *g, int *b)
{
    unsigned char *d = cairo_image_surface_get_data(s);
    uint32_t v = *(uint32_t *)(d + y * cairo_image_surface_get_stride(s) + x * 4);
    *r = (v >> 16) & 255; *g = (v >> 8) & 255; *b = v & 255;
}

int main(int argc, char **argv)
{
    PopplerDocument *doc;
    PopplerPage *p;
    char b[160];
    int r, g, bl;

    if (argc != 4) { fprintf(stderr, "uso: prova <fonts.conf> <testo.pdf> <jpx.pdf>\n"); return 2; }
    setenv("FONTCONFIG_FILE", argv[1], 1);
    snprintf(b, sizeof(b), "%s", poppler_get_version());
    esito(strcmp(b, "26.12.0") == 0, "versione di poppler", b);

    /* 1. text and vector page */
    if ((p = apri(argv[2], &doc))) {
        double w, h;
        poppler_page_get_size(p, &w, &h);
        snprintf(b, sizeof(b), "%.0fx%.0f, %d pagine", w, h, poppler_document_get_n_pages(doc));
        esito(w == 200 && h == 100 && poppler_document_get_n_pages(doc) == 1, "dimensioni", b);
        char *t = poppler_page_get_text(p);
        esito(t && strstr(t, "EX-OS PDF") != NULL, "testo della pagina", t);
        g_free(t);
        cairo_surface_t *s = disegna(p);
        pixel(s, 170, 75, &r, &g, &bl);
        snprintf(b, sizeof(b), "(170,75) = %d,%d,%d", r, g, bl);
        esito(r > 240 && g < 20 && bl < 20, "rettangolo rosso", b);
        int scuri = 0;
        for (int y = 25; y < 50; y++)
            for (int x = 15; x < 145; x++) { pixel(s, x, y, &r, &g, &bl); if (r + g + bl < 200) scuri++; }
        snprintf(b, sizeof(b), "%d pixel scuri", scuri);
        esito(scuri > 150, "il testo e' disegnato (fontconfig ha dato un carattere)", b);
        cairo_surface_write_to_png(s, "testo.png");
        cairo_surface_destroy(s);
        g_object_unref(p);
        g_object_unref(doc);
    }

    /* 2. a JPEG 2000 image inside the PDF (OpenJPEG) */
    if ((p = apri(argv[3], &doc))) {
        cairo_surface_t *s = disegna(p);
        pixel(s, 100, 50, &r, &g, &bl);
        snprintf(b, sizeof(b), "(100,50) = %d,%d,%d", r, g, bl);
        esito(r < 10 && g > 190 && g < 210 && bl < 10, "immagine JPX verde", b);
        pixel(s, 20, 50, &r, &g, &bl);
        snprintf(b, sizeof(b), "(20,50) = %d,%d,%d", r, g, bl);
        esito(r > 245 && g > 245 && bl > 245, "fuori dall'immagine bianco", b);
        cairo_surface_write_to_png(s, "jpx.png");
        cairo_surface_destroy(s);
        g_object_unref(p);
        g_object_unref(doc);
    }
    printf("FINE %d\n", g_no);
    return g_no != 0;
}
