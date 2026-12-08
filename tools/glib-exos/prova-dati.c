/* tools/glib-exos/prova-dati.c - where GLib looks for its data (D34)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Prints g_get_system_data_dirs(): /exos/share/ when XDG_DATA_DIRS is
 * missing (tools/glib-exos/exos-2.90.2.patch), the variable when set; then
 * the type GIO guesses for a PNG's first bytes. ! THE SECOND LIST: xdgmime
 * has its own default (/usr/share), and g_content_type_guess() reads that
 * one - the first test checked gutils.c only, and Glade from the menu got
 * application/octet-stream for every PNG (7 December 2026). */
#include <stdio.h>
#include <glib.h>
#include <gio/gio.h>

int main(void)
{
    const gchar * const *d = g_get_system_data_dirs();
    const char *v = g_getenv("XDG_DATA_DIRS");

    printf("DATI-XDG %s\n", v ? v : "(nessuna)");
    for (; *d; d++) printf("DATI-DIR %s\n", *d);
    {
        static const guchar png[] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n',
                                      0, 0, 0, 13, 'I', 'H', 'D', 'R' };
        gboolean incerto = FALSE;
        gchar   *tipo = g_content_type_guess(NULL, png, sizeof(png), &incerto);
        gchar   *mime = g_content_type_get_mime_type(tipo);

        printf("DATI-TIPO %s\n", mime ? mime : "(niente)");
        g_free(mime); g_free(tipo);
    }
    printf("DATI-FINE\n");
    return 0;
}
