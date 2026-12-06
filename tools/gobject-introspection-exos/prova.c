/* =============================================================================
 * tools/gobject-introspection-exos/prova.c - the typelibs used in EX-OS
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *     prova <directory of the .typelib>
 *
 * What GIMP's plug-ins (Python, Lua, JavaScript) do through GIRepository:
 * load Gio's typelib (and GLib, GObject, GModule it requires), dlopen the
 * library it names, take a GType from it, call C functions through libffi.
 * One line per check: "OK ..." or "NO ...".
 * ============================================================================= */
#include <stdio.h>
#include <string.h>
#include <girepository/girepository.h>

static int g_no;

static void esito(int ok, const char *cosa, const char *dettaglio)
{
    printf("%s %s%s%s\n", ok ? "OK" : "NO", cosa, dettaglio ? ": " : "", dettaglio ? dettaglio : "");
    if (!ok) g_no++;
}

int main(int argc, char **argv)
{
    GError *err = NULL;
    GIRepository *repo;
    GIBaseInfo *bi;

    if (argc != 2) { fprintf(stderr, "uso: prova <cartella dei .typelib>\n"); return 2; }
    repo = gi_repository_new();
    gi_repository_prepend_search_path(repo, argv[1]);

    /* 1. Gio and what it requires */
    esito(gi_repository_require(repo, "Gio", "2.0", 0, &err) != NULL, "require Gio-2.0", err ? err->message : NULL);
    if (err) return 1;
    {
        size_t n = 0;
        const char **ns = (const char **)gi_repository_get_loaded_namespaces(repo, &n);
        char b[256] = "";
        for (size_t i = 0; i < n; i++) { strncat(b, ns[i], sizeof(b) - strlen(b) - 2); strcat(b, " "); }
        esito(n >= 4, "namespace caricati", b);
    }

    /* 2. a GType through the library the typelib names (dlopen of libgio) */
    bi = gi_repository_find_by_name(repo, "Gio", "Application");
    if (bi && GI_IS_REGISTERED_TYPE_INFO(bi)) {
        GType t = gi_registered_type_info_get_g_type(GI_REGISTERED_TYPE_INFO(bi));
        esito(t != G_TYPE_INVALID && strcmp(g_type_name(t), "GApplication") == 0, "GType di Gio.Application",
              t != G_TYPE_INVALID ? g_type_name(t) : "G_TYPE_INVALID");
        esito(g_type_is_a(t, G_TYPE_OBJECT), "GApplication deriva da GObject", NULL);
        gi_base_info_unref(bi);
    } else esito(0, "Gio.Application non trovata", NULL);

    /* 3. a call through libffi: GLib.ascii_strup("ex-os 64", -1) */
    bi = gi_repository_find_by_name(repo, "GLib", "ascii_strup");
    if (bi && GI_IS_FUNCTION_INFO(bi)) {
        GIArgument in[2], ret;
        in[0].v_string = (char *)"ex-os da gi";
        in[1].v_ssize = -1;
        gboolean ok = gi_function_info_invoke(GI_FUNCTION_INFO(bi), in, 2, NULL, 0, &ret, &err);
        esito(ok && ret.v_string && strcmp(ret.v_string, "EX-OS DA GI") == 0, "GLib.ascii_strup con libffi",
              ok ? ret.v_string : err->message);
        if (ok) g_free(ret.v_string);
        gi_base_info_unref(bi);
    } else esito(0, "GLib.ascii_strup non trovata", NULL);

    /* 4. a method of an object made through the typelib's constructor:
     *    Gio.File.new_for_path("/disk/x/y.txt").get_basename() */
    bi = gi_repository_find_by_name(repo, "Gio", "File");
    if (bi && GI_IS_INTERFACE_INFO(bi)) {
        GIFunctionInfo *nuovo = gi_interface_info_find_method(GI_INTERFACE_INFO(bi), "new_for_path");
        GIFunctionInfo *base = gi_interface_info_find_method(GI_INTERFACE_INFO(bi), "get_basename");
        GIArgument in[1], ret, ret2;
        in[0].v_string = (char *)"/disk/cartella/immagine.xcf";
        if (nuovo && base && gi_function_info_invoke(nuovo, in, 1, NULL, 0, &ret, &err)) {
            in[0].v_pointer = ret.v_pointer;
            gboolean ok = gi_function_info_invoke(base, in, 1, NULL, 0, &ret2, &err);
            esito(ok && strcmp(ret2.v_string, "immagine.xcf") == 0, "Gio.File new_for_path + get_basename",
                  ok ? ret2.v_string : err->message);
            if (ok) g_free(ret2.v_string);
            g_object_unref(ret.v_pointer);
        } else esito(0, "Gio.File.new_for_path", err ? err->message : "metodi non trovati");
        if (nuovo) gi_base_info_unref((GIBaseInfo *)nuovo);
        if (base) gi_base_info_unref((GIBaseInfo *)base);
        gi_base_info_unref(bi);
    } else esito(0, "Gio.File non trovata", NULL);

    g_object_unref(repo);
    printf("FINE %d\n", g_no);
    return g_no != 0;
}
