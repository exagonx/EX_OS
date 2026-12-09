/* =============================================================================
 * tools/gtk4-exos/ciaogtk4.c - a GTK 4 program for tools/gtk4-exos/prova.sh
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * GTK 4 cannot place its own windows: the server puts this one where its
 * cascade says (the first window of a session: client area at 2,22, see
 * WIN_XY_AUTO in drivers/wserver/win_proto.h), and the window prints where
 * its widgets are, relative to it. Everything sits at fixed places in a
 * GtkFixed: the menu bar (File > Esci) at the top, a line edit at 10,40
 * (200x30), a button at 10,100 (150x40). Each step says itself on stdout,
 * which the test sends to the serial line:
 *   GTK-PRONTO wxh     the window is mapped and has its size
 *   GTK-TESTO text     Enter in the line edit
 *   GTK-CLIC           the button
 *   GTK-MENU           the File menu opened
 *   GTK-ESCI           its item, then the program ends
 *   GTK-FUOCO 1/0      the window got / lost the keys
 *   GTK-ICONA name file nodo/NO   the icon theme (voce 171): a -symbolic SVG
 *                      (GTK 4 draws SVG itself) and a PNG of Adwaita, at 16
 *                      px - the file the theme gave and whether it draws
 * ============================================================================= */
#include <gtk/gtk.h>
#include <stdio.h>

static gboolean finito = FALSE;
static gboolean pronto = FALSE;

static void
di (const char *s)
{
  printf ("%s\n", s);
  fflush (stdout);
}

/* (voce 171) an icon through the theme, drawn once into a snapshot */
static void
icona (GtkWidget *w, const char *nome)
{
  GtkIconPaintable *ip = gtk_icon_theme_lookup_icon (gtk_icon_theme_get_for_display (gtk_widget_get_display (w)),
                                                     nome, NULL, 16, 1, GTK_TEXT_DIR_LTR, 0);
  GFile *f = ip ? gtk_icon_paintable_get_file (ip) : NULL;
  char *percorso = f ? g_file_get_path (f) : NULL;
  GtkSnapshot *sn = gtk_snapshot_new ();
  GskRenderNode *nodo;
  char riga[400];

  if (ip)
    gdk_paintable_snapshot (GDK_PAINTABLE (ip), sn, 16, 16);
  nodo = gtk_snapshot_free_to_node (sn);
  g_snprintf (riga, sizeof (riga), "GTK-ICONA %s %s %s", nome,
              percorso ? percorso : "(nessun file)", nodo ? "nodo" : "NO");
  di (riga);
  g_free (percorso);
  if (f) g_object_unref (f);
  if (nodo) gsk_render_node_unref (nodo);
  if (ip) g_object_unref (ip);
}

/* the first frame after the window is mapped */
static gboolean
dopo_il_primo (GtkWidget *w, GdkFrameClock *clock, gpointer data)
{
  char riga[64];

  /* the first tick can come before the first allocation: 0x0 */
  if (pronto || !gtk_widget_get_mapped (w) || gtk_widget_get_width (w) <= 0)
    return G_SOURCE_CONTINUE;
  pronto = TRUE;
  g_snprintf (riga, sizeof (riga), "GTK-PRONTO %dx%d",
              gtk_widget_get_width (w), gtk_widget_get_height (w));
  di (riga);
  icona (w, "edit-find-symbolic");
  icona (w, "folder");
  return G_SOURCE_REMOVE;
}

static void
invio (GtkEntry *e, gpointer data)
{
  char riga[300];

  g_snprintf (riga, sizeof (riga), "GTK-TESTO %s",
              gtk_editable_get_text (GTK_EDITABLE (e)));
  di (riga);
}

static void
clic (GtkButton *b, gpointer data)
{
  di ("GTK-CLIC");
}

static void
esci (GSimpleAction *a, GVariant *p, gpointer data)
{
  di ("GTK-ESCI");
  finito = TRUE;
}

static void
fuoco (GObject *w, GParamSpec *ps, gpointer data)
{
  di (gtk_window_is_active (GTK_WINDOW (w)) ? "GTK-FUOCO 1" : "GTK-FUOCO 0");
}

/* the File popover shown: the menu opened */
static void
menu_visto (GtkWidget *w, gpointer data)
{
  di ("GTK-MENU");
}

static void
cerca_popover (GtkWidget *w)
{
  GtkWidget *c;

  if (GTK_IS_POPOVER (w))
    g_signal_connect (w, "show", G_CALLBACK (menu_visto), NULL);
  for (c = gtk_widget_get_first_child (w); c; c = gtk_widget_get_next_sibling (c))
    cerca_popover (c);
}

static gboolean
chiusa (GtkWindow *w, gpointer data)
{
  finito = TRUE;
  return FALSE;
}

int
main (void)
{
  static const GActionEntry azioni[] = { { "esci", esci, NULL, NULL, NULL } };
  GtkWidget *win, *fisso, *barra, *riga, *bottone;
  GSimpleActionGroup *gruppo;
  GMenu *menu, *file;

  gtk_init ();

  win = gtk_window_new ();
  gtk_window_set_title (GTK_WINDOW (win), "Ciao GTK 4");
  gtk_window_set_default_size (GTK_WINDOW (win), 320, 200);

  gruppo = g_simple_action_group_new ();
  g_action_map_add_action_entries (G_ACTION_MAP (gruppo), azioni, G_N_ELEMENTS (azioni), NULL);
  gtk_widget_insert_action_group (win, "win", G_ACTION_GROUP (gruppo));

  menu = g_menu_new ();
  file = g_menu_new ();
  g_menu_append (file, "Esci", "win.esci");
  g_menu_append_submenu (menu, "File", G_MENU_MODEL (file));

  fisso = gtk_fixed_new ();
  barra = gtk_popover_menu_bar_new_from_model (G_MENU_MODEL (menu));
  gtk_widget_set_size_request (barra, 320, 28);
  gtk_fixed_put (GTK_FIXED (fisso), barra, 0, 0);

  riga = gtk_entry_new ();
  gtk_widget_set_size_request (riga, 200, 30);
  gtk_fixed_put (GTK_FIXED (fisso), riga, 10, 40);
  g_signal_connect (riga, "activate", G_CALLBACK (invio), NULL);

  bottone = gtk_button_new_with_label ("Premi");
  gtk_widget_set_size_request (bottone, 150, 40);
  gtk_fixed_put (GTK_FIXED (fisso), bottone, 10, 100);
  g_signal_connect (bottone, "clicked", G_CALLBACK (clic), NULL);

  gtk_window_set_child (GTK_WINDOW (win), fisso);
  g_signal_connect (win, "notify::is-active", G_CALLBACK (fuoco), NULL);
  g_signal_connect (win, "close-request", G_CALLBACK (chiusa), NULL);
  gtk_widget_add_tick_callback (win, dopo_il_primo, NULL, NULL);
  gtk_window_present (GTK_WINDOW (win));
  /* the menu bar makes its popovers when it gets its model */
  cerca_popover (barra);

  while (!finito)
    g_main_context_iteration (NULL, TRUE);
  return 0;
}
