/*
 * tools/librerie-exos/prova-gimp.c - the libraries under GIMP, used for real
 * inside EX-OS (voce 160): built and run by tools/librerie-exos/prova-gimp.sh
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *     prova-gimp FOTO.jpg CARTELLA
 *
 * One line per check, "OK name ..." or "NO name ...", then "FINE ok N no M":
 *   json-c      parse an object, read an array of three back
 *   libarchive  a tar compressed with zstd written in memory, read back
 *   gexiv2      Exif.Image.Artist written into a copy of FOTO, read again
 *   libmypaint  a stroke with the default brush paints pixels
 *   babl        sRGB u8 to linear float: 128 gives about 0.2158
 *   gegl        gegl:color then gegl:invert-linear, through the modules
 *   gio-tls     the default TLS backend is glib-networking's OpenSSL one
 */
#define _GNU_SOURCE
#include <stdarg.h>
#include <signal.h>
#include <ucontext.h>
#include <dlfcn.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include <json-c/json.h>
#include <archive.h>
#include <archive_entry.h>
#include <gexiv2/gexiv2.h>
#include <libmypaint/mypaint-brush.h>
#include <libmypaint/mypaint-fixed-tiled-surface.h>
#include <babl/babl.h>
#include <gegl.h>
#include <gio/gio.h>

static int ok, no;

/* a fault says where: library, symbol, offset (32 bit: GEGL fell at an
 * address of no program, 6 December 2026) */
static void caduta(int sig, siginfo_t *si, void *c)
{
    ucontext_t *uc = c;
#ifdef __x86_64__
    void *ip = (void *)uc->uc_mcontext.gregs[REG_RIP];
#else
    void *ip = (void *)uc->uc_mcontext.gregs[REG_EIP];
#endif
    Dl_info d = { 0 };
    char r[512];
    int n;
    dladdr(ip, &d);
    n = snprintf(r, sizeof r, "CADUTA segnale %d ip=%p indirizzo=%p in %s+0x%lx (%s+0x%lx)\n", sig, ip, si->si_addr,
                 d.dli_fname ? d.dli_fname : "?", (unsigned long)((char *)ip - (char *)d.dli_fbase),
                 d.dli_sname ? d.dli_sname : "?", (unsigned long)((char *)ip - (char *)d.dli_saddr));
    write(1, r, n); write(2, r, n);
    _exit(3);
}

static void esito(int buono, const char *nome, const char *fmt, ...)
{
    va_list ap;
    printf("%s %s ", buono ? "OK" : "NO", nome);
    va_start(ap, fmt); vprintf(fmt, ap); va_end(ap);
    printf("\n"); fflush(stdout);
    if (buono) ok++; else no++;
}

static void prova_json(void)
{
    json_object *o = json_tokener_parse("{\"nome\":\"EX-OS\",\"a\":[1,2,3]}"), *a = NULL, *n = NULL;
    int buono = o && json_object_object_get_ex(o, "a", &a) && json_object_array_length(a) == 3 &&
                json_object_object_get_ex(o, "nome", &n) && !strcmp(json_object_get_string(n), "EX-OS");
    esito(buono, "json-c", "%s", o ? json_object_to_json_string(o) : "(niente)");
    if (o) json_object_put(o);
}

static void prova_archivio(void)
{
    static char buf[65536];
    const char *testo = "ciao da EX-OS, compresso con zstd\n";
    size_t usati = 0;
    struct archive *w = archive_write_new();
    struct archive_entry *e = archive_entry_new();
    archive_write_set_format_pax_restricted(w);
    int r = archive_write_add_filter_zstd(w);
    archive_write_open_memory(w, buf, sizeof buf, &usati);
    archive_entry_set_pathname(e, "ciao.txt");
    archive_entry_set_size(e, (la_int64_t)strlen(testo));
    archive_entry_set_filetype(e, AE_IFREG);
    archive_entry_set_perm(e, 0644);
    archive_write_header(w, e);
    archive_write_data(w, testo, strlen(testo));
    archive_entry_free(e);
    archive_write_close(w); archive_write_free(w);
    if (r != ARCHIVE_OK) { esito(0, "libarchive", "zstd: filtro mancante"); return; }

    char letto[128] = "";
    const char *nome = "";
    struct archive *rd = archive_read_new();
    archive_read_support_filter_all(rd);
    archive_read_support_format_all(rd);
    if (archive_read_open_memory(rd, buf, usati) == ARCHIVE_OK && archive_read_next_header(rd, &e) == ARCHIVE_OK) {
        nome = archive_entry_pathname(e);
        archive_read_data(rd, letto, sizeof letto - 1);
    }
    int buono = !strcmp(nome, "ciao.txt") && !strcmp(letto, testo) &&
                archive_filter_code(rd, 0) == ARCHIVE_FILTER_ZSTD;
    esito(buono, "libarchive", "%zu byte, filtro %s, %s", usati, archive_filter_name(rd, 0), archive_version_details());
    archive_read_free(rd);
}

static void prova_exif(const char *foto, const char *cartella)
{
    GError *err = NULL;
    gchar *copia = g_build_filename(cartella, "exif.jpg", NULL), *dati = NULL;
    gsize n = 0;
    if (!g_file_get_contents(foto, &dati, &n, &err) || !g_file_set_contents(copia, dati, n, &err)) {
        esito(0, "gexiv2", "copia: %s", err->message); return;
    }
    g_free(dati);
    GExiv2Metadata *m = gexiv2_metadata_new();
    if (!gexiv2_metadata_open_path(m, copia, &err) ||
        !gexiv2_metadata_try_set_tag_string(m, "Exif.Image.Artist", "Prova EX-OS", &err) ||
        !gexiv2_metadata_save_file(m, copia, &err)) {
        esito(0, "gexiv2", "%s", err ? err->message : "?"); return;
    }
    g_object_unref(m);
    m = gexiv2_metadata_new();
    gchar *v = gexiv2_metadata_open_path(m, copia, &err) ?
               gexiv2_metadata_try_get_tag_string(m, "Exif.Image.Artist", &err) : NULL;
    esito(v && !strcmp(v, "Prova EX-OS"), "gexiv2", "Artist = %s (exiv2 %s)", v ? v : "(niente)",
          gexiv2_get_version() ? "0.14" : "?");
    g_free(v); g_object_unref(m); g_free(copia);
}

static void prova_mypaint(void)
{
    MyPaintBrush *b = mypaint_brush_new();
    MyPaintFixedTiledSurface *s = mypaint_fixed_tiled_surface_new(128, 128);
    MyPaintSurface *sup = (MyPaintSurface *)s;
    mypaint_brush_from_defaults(b);
    mypaint_brush_set_base_value(b, MYPAINT_BRUSH_SETTING_RADIUS_LOGARITHMIC, 2.0f);
    mypaint_brush_set_base_value(b, MYPAINT_BRUSH_SETTING_OPAQUE, 1.0f);
    mypaint_brush_new_stroke(b);
    mypaint_surface_begin_atomic(sup);
    for (int i = 0; i <= 50; i++)
        mypaint_brush_stroke_to(b, sup, 20.0f + i * 1.6f, 64.0f, 1.0f, 0.0f, 0.0f, 0.02);
    MyPaintRectangle roi;
    mypaint_surface_end_atomic(sup, &roi);
    /* tiles of 64x64 RGBA uint16, all 0xffff at the start (memset 255 in
     * mypaint-fixed-tiled-surface.c): count the pixels the stroke changed */
    long dipinti = 0;
    for (int ty = 0; ty < 2; ty++)
        for (int tx = 0; tx < 2; tx++) {
            MyPaintTileRequest req;
            mypaint_tile_request_init(&req, 0, tx, ty, TRUE);
            mypaint_tiled_surface_tile_request_start((MyPaintTiledSurface *)s, &req);
            for (int p = 0; req.buffer && p < 64 * 64; p++)
                if (req.buffer[p * 4] != 0xffff || req.buffer[p * 4 + 1] != 0xffff ||
                    req.buffer[p * 4 + 2] != 0xffff || req.buffer[p * 4 + 3] != 0xffff) dipinti++;
            mypaint_tiled_surface_tile_request_end((MyPaintTiledSurface *)s, &req);
        }
    /* a line 80 long, a few pixels wide: well inside 91x18, never all */
    esito(dipinti > 100 && dipinti <= (long)roi.width * roi.height, "libmypaint", "%ld pixel dipinti, zona %dx%d", dipinti, roi.width, roi.height);
    mypaint_brush_unref(b);
    mypaint_surface_unref(sup);
}

static void prova_babl(void)
{
    unsigned char in[3] = { 128, 0, 255 };
    float out[3] = { 0 };
    babl_init();
    babl_process(babl_fish(babl_format("R'G'B' u8"), babl_format("RGB float")), in, out, 1);
    /* at 32 bit 0 comes out as a tiny negative */
    esito(fabsf(out[0] - 0.2158f) < 0.002f && fabsf(out[1]) < 0.0001f && fabsf(out[2] - 1.0f) < 0.001f,
          "babl", "128,0,255 -> %.4f %.4f %.4f", out[0], out[1], out[2]);
}

static void prova_gegl(void)
{
    gegl_init(NULL, NULL);
    GeglNode *g = gegl_node_new();
    GeglNode *col = gegl_node_new_child(g, "operation", "gegl:color", "value", gegl_color_new("rgb(0.25,0.5,0.75)"), NULL);
    GeglNode *inv = gegl_node_new_child(g, "operation", "gegl:invert-linear", NULL);
    gegl_node_link(col, inv);
    float px[4] = { -1, -1, -1, -1 };
    GeglRectangle r = { 0, 0, 1, 1 };
    const char *op = gegl_node_get_operation(inv);
    gegl_node_blit(inv, 1.0, &r, babl_format("RGBA float"), px, GEGL_AUTO_ROWSTRIDE, GEGL_BLIT_DEFAULT);
    esito(op && !strcmp(op, "gegl:invert-linear") && fabsf(px[0] - 0.75f) < 0.01f && fabsf(px[1] - 0.5f) < 0.01f &&
          fabsf(px[2] - 0.25f) < 0.01f, "gegl", "operazioni: %u, invert-linear di 0.25,0.5,0.75 = %.3f %.3f %.3f",
          g_strv_length(gegl_list_operations(NULL)), px[0], px[1], px[2]);
    g_object_unref(g);
    gegl_exit();
}

static void prova_tls(void)
{
    GTlsBackend *b = g_tls_backend_get_default();
    const char *tipo = b ? G_OBJECT_TYPE_NAME(b) : "(nessuno)";
    esito(b && g_tls_backend_supports_tls(b) && strstr(tipo, "Openssl"), "gio-tls", "%s", tipo);
}

int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "uso: %s FOTO.jpg CARTELLA\n", argv[0]); return 2; }
    struct sigaction sa = { 0 };
    sa.sa_sigaction = caduta;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    prova_json();
    prova_archivio();
    prova_exif(argv[1], argv[2]);
    prova_mypaint();
    prova_babl();
    prova_gegl();
    prova_tls();
    printf("FINE ok %d no %d\n", ok, no);
    return no ? 1 : 0;
}
