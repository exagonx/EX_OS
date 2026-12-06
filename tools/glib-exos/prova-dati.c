/* tools/glib-exos/prova-dati.c - where GLib looks for its data (D34)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Prints g_get_system_data_dirs(): /exos/share/ when XDG_DATA_DIRS is
 * missing (tools/glib-exos/exos-2.90.2.patch), the variable when set. */
#include <stdio.h>
#include <glib.h>

int main(void)
{
    const gchar * const *d = g_get_system_data_dirs();
    const char *v = g_getenv("XDG_DATA_DIRS");

    printf("DATI-XDG %s\n", v ? v : "(nessuna)");
    for (; *d; d++) printf("DATI-DIR %s\n", *d);
    printf("DATI-FINE\n");
    return 0;
}
