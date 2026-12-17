/* =============================================================================
 * tools/gtk3-exos/ciaogtk.c - a GTK 3 program for tools/gtk3-exos/prova.sh
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * A window at 100,100 (client area) with everything at fixed places, so that
 * the test clicks where things are: the menu bar (File > Esci) at the top,
 * a line edit at 10,40 (200x30), a button at 10,100 (150x40). Each step
 * says itself on stdout, which the test sends to the serial line:
 *   GTK-PRONTO wxh     the window is mapped and painted once
 *   GTK-TESTO text     Enter in the line edit
 *   GTK-CLIC           the button
 *   GTK-MENU           the File menu opened
 *   GTK-ESCI           its item, then the program ends
 *   GTK-FUOCO 1/0      the window got / lost the keys
 *   GTK-MASSIMA 1/0 wxh  F9 maximizes or restores (gtk_window_maximize:
 *                      through wserver's WIN_MSG_MASSIMIZZA, voce 168): the
 *                      state and the size at every configure that changes it
 *   GTK-ICONA name wxh / NO why   the icon theme (voce 171): a -symbolic SVG
 *                      (librsvg's loader) and a PNG of Adwaita, at 16 px
 *   GTK-SCHERMO wxh    the screen changed mode (voce 184, WIN_EV_SCHERMO):
 *                      GdkScreen's size-changed, with the monitor's size
 * ============================================================================= */
#include <gtk/gtk.h>
#include <stdio.h>

static gboolean pronto = FALSE;

/* (voce 171) an icon through the theme, as GTK's own buttons ask for one */
static void
icona (const char *nome)
{
  GError *err = NULL;
  GdkPixbuf *pb = gtk_icon_theme_load_icon (gtk_icon_theme_get_default (), nome, 16, 0, &err);
  char riga[300];

  if (pb)
    {
      g_snprintf (riga, sizeof (riga), "GTK-ICONA %s %dx%d", nome,
                  gdk_pixbuf_get_width (pb), gdk_pixbuf_get_height (pb));
      g_object_unref (pb);
    }
  else
    {
      g_snprintf (riga, sizeof (riga), "GTK-ICONA %s NO %s", nome, err ? err->message : "?");
      g_clear_error (&err);
    }
  printf ("%s\n", riga);
  fflush (stdout);
}

static void
di (const char *s)
{
  printf ("%s\n", s);
  fflush (stdout);
}

static gboolean
disegnata (GtkWidget *w, cairo_t *cr, gpointer data)
{
  if (!pronto)
    {
      char riga[64];

      pronto = TRUE;
      g_snprintf (riga, sizeof (riga), "GTK-PRONTO %dx%d",
                  gtk_widget_get_allocated_width (w), gtk_widget_get_allocated_height (w));
      di (riga);
      icona ("edit-find-symbolic");
      icona ("folder");
    }
  return FALSE;
}

static void
invio (GtkEntry *e, gpointer data)
{
  char riga[300];

  g_snprintf (riga, sizeof (riga), "GTK-TESTO %s", gtk_entry_get_text (e));
  di (riga);
}

static void
clic (GtkButton *b, gpointer data)
{
  di ("GTK-CLIC");
}

static void
menu_aperto (GtkMenuItem *m, gpointer data)
{
  di ("GTK-MENU");
}

static void
esci (GtkMenuItem *m, gpointer data)
{
  di ("GTK-ESCI");
  gtk_main_quit ();
}

static gboolean
fuoco (GtkWidget *w, GdkEventFocus *e, gpointer data)
{
  di (e->in ? "GTK-FUOCO 1" : "GTK-FUOCO 0");
  return FALSE;
}

/* (voce 168) F9: maximize or restore, as the headerbar's double click */
static gboolean
tasto (GtkWidget *w, GdkEventKey *e, gpointer data)
{
  if (e->keyval != GDK_KEY_F9)
    return FALSE;
  if (gdk_window_get_state (gtk_widget_get_window (w)) & GDK_WINDOW_STATE_MAXIMIZED)
    gtk_window_unmaximize (GTK_WINDOW (w));
  else
    gtk_window_maximize (GTK_WINDOW (w));
  return TRUE;
}

static gboolean
misurata (GtkWidget *w, GdkEventConfigure *e, gpointer data)
{
  static int pw, ph, pm = -1;
  int m = (gdk_window_get_state (gtk_widget_get_window (w)) & GDK_WINDOW_STATE_MAXIMIZED) != 0;
  char riga[64];

  if (e->width != pw || e->height != ph || m != pm)
    {
      pw = e->width; ph = e->height; pm = m;
      g_snprintf (riga, sizeof (riga), "GTK-MASSIMA %d %dx%d", m, e->width, e->height);
      di (riga);
    }
  return FALSE;
}

/* (voce 184) the screen's new size, as GDK's monitor says it */
static void
schermo (GdkScreen *sc, gpointer data)
{
  GdkRectangle g;
  char riga[64];

  gdk_monitor_get_geometry (gdk_display_get_monitor (gdk_screen_get_display (sc), 0), &g);
  g_snprintf (riga, sizeof (riga), "GTK-SCHERMO %dx%d", g.width, g.height);
  di (riga);
}

int
main (int argc, char **argv)
{
  GtkWidget *win, *fisso, *barra, *file, *menu, *voce, *riga, *bottone;

  gtk_init (&argc, &argv);

  win = gtk_window_new (GTK_WINDOW_TOPLEVEL);
  gtk_window_set_title (GTK_WINDOW (win), "Ciao GTK");
  gtk_window_set_default_size (GTK_WINDOW (win), 320, 200);
  gtk_window_move (GTK_WINDOW (win), 100, 100);
  g_signal_connect (win, "destroy", G_CALLBACK (gtk_main_quit), NULL);
  g_signal_connect (win, "focus-in-event", G_CALLBACK (fuoco), NULL);
  g_signal_connect (win, "focus-out-event", G_CALLBACK (fuoco), NULL);
  g_signal_connect (win, "key-press-event", G_CALLBACK (tasto), NULL);
  g_signal_connect (win, "configure-event", G_CALLBACK (misurata), NULL);
  g_signal_connect (gtk_widget_get_screen (win), "size-changed", G_CALLBACK (schermo), NULL);

  fisso = gtk_fixed_new ();
  gtk_container_add (GTK_CONTAINER (win), fisso);

  barra = gtk_menu_bar_new ();
  file = gtk_menu_item_new_with_label ("File");
  menu = gtk_menu_new ();
  voce = gtk_menu_item_new_with_label ("Esci");
  gtk_menu_shell_append (GTK_MENU_SHELL (menu), voce);
  gtk_menu_item_set_submenu (GTK_MENU_ITEM (file), menu);
  gtk_menu_shell_append (GTK_MENU_SHELL (barra), file);
  gtk_widget_set_size_request (barra, 320, 28);
  gtk_fixed_put (GTK_FIXED (fisso), barra, 0, 0);
  g_signal_connect (file, "activate", G_CALLBACK (menu_aperto), NULL);
  g_signal_connect (voce, "activate", G_CALLBACK (esci), NULL);

  riga = gtk_entry_new ();
  gtk_widget_set_size_request (riga, 200, 30);
  gtk_fixed_put (GTK_FIXED (fisso), riga, 10, 40);
  g_signal_connect (riga, "activate", G_CALLBACK (invio), NULL);

  bottone = gtk_button_new_with_label ("Premi");
  gtk_widget_set_size_request (bottone, 150, 40);
  gtk_fixed_put (GTK_FIXED (fisso), bottone, 10, 100);
  g_signal_connect (bottone, "clicked", G_CALLBACK (clic), NULL);

  g_signal_connect_after (win, "draw", G_CALLBACK (disegnata), NULL);
  gtk_widget_show_all (win);
  gtk_main ();
  return 0;
}
