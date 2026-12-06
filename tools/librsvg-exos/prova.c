/* tools/librsvg-exos/prova.c - librsvg's C library inside EX-OS (prova.sh)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *     prova-rsvg <file.svg> <out.png>
 *
 * The public API GIMP and gdk-pixbuf use: a handle from a file, the size,
 * render_document on a cairo surface, a GdkPixbuf. rsvg-convert carries the
 * Rust crate inside, so it never touches librsvg-2.so.2: this does. */
#include <stdio.h>
#include <librsvg/rsvg.h>
#include <cairo.h>

int main(int argc, char **argv)
{
    GError *e = NULL;
    RsvgHandle *h;
    gdouble w = 0, a = 0;
    cairo_surface_t *s;
    cairo_t *cr;
    RsvgRectangle vp;
    GdkPixbuf *pb;

    if (argc != 3) { printf("uso: prova-rsvg file.svg uscita.png\n"); return 2; }
    printf("RSVG-VERSIONE %s %u.%u.%u\n", LIBRSVG_VERSION,
           rsvg_major_version, rsvg_minor_version, rsvg_micro_version);
    h = rsvg_handle_new_from_file(argv[1], &e);
    if (!h) { printf("RSVG-NO apertura: %s\n", e ? e->message : "?"); return 1; }
    if (!rsvg_handle_get_intrinsic_size_in_pixels(h, &w, &a)) { printf("RSVG-NO misura\n"); return 1; }
    printf("RSVG-MISURA %.0fx%.0f\n", w, a);
    s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, (int)w, (int)a);
    cr = cairo_create(s);
    vp.x = 0; vp.y = 0; vp.width = w; vp.height = a;
    if (!rsvg_handle_render_document(h, cr, &vp, &e)) {
        printf("RSVG-NO disegno: %s\n", e ? e->message : "?"); return 1;
    }
    cairo_destroy(cr);
    if (cairo_surface_write_to_png(s, argv[2]) != CAIRO_STATUS_SUCCESS) { printf("RSVG-NO png\n"); return 1; }
    cairo_surface_destroy(s);
    pb = rsvg_handle_get_pixbuf(h);
    if (!pb) { printf("RSVG-NO pixbuf\n"); return 1; }
    printf("RSVG-PIXBUF %dx%d\n", gdk_pixbuf_get_width(pb), gdk_pixbuf_get_height(pb));
    g_object_unref(pb);
    g_object_unref(h);
    printf("RSVG-OK\n");
    return 0;
}
