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
 *   GTK-MASSIMA 1/0 wxh  F9 maximizes or restores (gtk_window_maximize:
 *                      through wserver's WIN_MSG_MASSIMIZZA, voce 168): the
 *                      state and the size whenever either changes
 *   GTK-ICONA name file nodo/NO   the icon theme (voce 171): a -symbolic SVG
 *                      (GTK 4 draws SVG itself) and a PNG of Adwaita, at 16
 *                      px - the file the theme gave and whether it draws
 *   GTK-SCHERMO wxh    the screen changed mode (voce 184, WIN_EV_SCHERMO):
 *                      the monitor's geometry
 * ============================================================================= */
#include <gtk/gtk.h>
#include <stdio.h>

static gboolean finito = FALSE;
static gboolean pronto = FALSE;
static void misura (GdkSurface *sf, int lw, int lh, gpointer data);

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
/* (voce 182) CIAOGTK_FRAME=1: the frames GTK paints, every 5 s
 * (GTK-FRAME n) - a window that does nothing should paint none */
static guint frame_n, fase_n[3];

static void
frame_dipinto (GdkFrameClock *clock, gpointer data)
{
  frame_n++;
}

static guint timeout_n;

static gboolean
timeout_visto (gpointer data)
{
  timeout_n++;
  return G_SOURCE_CONTINUE;
}

static gint64 ora_prima, tempo_prima;
static guint ore_diverse, tempi_diversi;

static void
fase_vista (GdkFrameClock *clock, gpointer data)
{
  fase_n[GPOINTER_TO_UINT (data)]++;
  if (GPOINTER_TO_UINT (data) == 0)
    {
      gint64 o = g_get_monotonic_time (), t = gdk_frame_clock_get_frame_time (clock);

      if (o != ora_prima) ore_diverse++;
      if (t != tempo_prima) tempi_diversi++;
      ora_prima = o;
      tempo_prima = t;
    }
}

static gboolean
frame_conta (gpointer data)
{
  char riga[64];

  char altra[96];

  g_snprintf (riga, sizeof (riga), "GTK-FRAME %u update %u layout %u paint %u",
              frame_n, fase_n[0], fase_n[1], fase_n[2]);
  di (riga);
  g_snprintf (altra, sizeof (altra), "GTK-OROLOGIO ore-diverse %u tempi-diversi %u ora %" G_GINT64_FORMAT " tempo %" G_GINT64_FORMAT,
              ore_diverse, tempi_diversi, ora_prima, tempo_prima);
  di (altra);
  g_snprintf (altra, sizeof (altra), "GTK-TIMEOUT5MS %u in 5 s", timeout_n);
  di (altra);
  timeout_n = 0;
  frame_n = fase_n[0] = fase_n[1] = fase_n[2] = 0;
  ore_diverse = tempi_diversi = 0;
  return G_SOURCE_CONTINUE;
}

static gboolean
dopo_il_primo (GtkWidget *w, GdkFrameClock *clock, gpointer data)
{
  char riga[64];

  /* the first tick can come before the first allocation: 0x0 */
  if (pronto || !gtk_widget_get_mapped (w) || gtk_widget_get_width (w) <= 0)
    return G_SOURCE_CONTINUE;
  pronto = TRUE;
  g_signal_connect (gtk_native_get_surface (GTK_NATIVE (w)), "layout", G_CALLBACK (misura), w);
  g_snprintf (riga, sizeof (riga), "GTK-PRONTO %dx%d",
              gtk_widget_get_width (w), gtk_widget_get_height (w));
  di (riga);
  icona (w, "edit-find-symbolic");
  icona (w, "folder");
  if (g_getenv ("CIAOGTK_FRAME"))
    {
      g_signal_connect (clock, "after-paint", G_CALLBACK (frame_dipinto), NULL);
      g_signal_connect (clock, "update", G_CALLBACK (fase_vista), GUINT_TO_POINTER (0));
      g_signal_connect (clock, "layout", G_CALLBACK (fase_vista), GUINT_TO_POINTER (1));
      g_signal_connect (clock, "paint", G_CALLBACK (fase_vista), GUINT_TO_POINTER (2));
      g_timeout_add_seconds (5, frame_conta, NULL);
      g_timeout_add (5, timeout_visto, NULL);
    }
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

/* (voce 168) F9: maximize or restore, as the headerbar's double click */
static gboolean
tasto (GtkEventControllerKey *c, guint keyval, guint keycode, GdkModifierType st, gpointer data)
{
  GtkWindow *w = GTK_WINDOW (data);

  if (keyval != GDK_KEY_F9)
    return FALSE;
  if (gtk_window_is_maximized (w))
    gtk_window_unmaximize (w);
  else
    gtk_window_maximize (w);
  return TRUE;
}

/* the state and the size, said when one of them changes: the surface's
 * layout comes at every configure */
static void
misura (GdkSurface *sf, int lw, int lh, gpointer data)
{
  static int pw, ph, pm = -1;
  int m = gtk_window_is_maximized (GTK_WINDOW (data));
  char riga[64];

  if (lw > 0 && (lw != pw || lh != ph || m != pm))
    {
      pw = lw; ph = lh; pm = m;
      g_snprintf (riga, sizeof (riga), "GTK-MASSIMA %d %dx%d", m, lw, lh);
      di (riga);
    }
}

/* (voce 184) the screen's new size, as GDK's monitor says it */
static void
schermo (GdkMonitor *mo, GParamSpec *ps, gpointer data)
{
  GdkRectangle g;
  char riga[64];

  gdk_monitor_get_geometry (mo, &g);
  g_snprintf (riga, sizeof (riga), "GTK-SCHERMO %dx%d", g.width, g.height);
  di (riga);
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
  g_signal_connect (g_list_model_get_item (gdk_display_get_monitors (gdk_display_get_default ()), 0),
                    "notify::geometry", G_CALLBACK (schermo), NULL);
  gtk_widget_add_tick_callback (win, dopo_il_primo, NULL, NULL);
  {
    GtkEventController *k = gtk_event_controller_key_new ();

    gtk_event_controller_set_propagation_phase (k, GTK_PHASE_CAPTURE);
    g_signal_connect (k, "key-pressed", G_CALLBACK (tasto), win);
    gtk_widget_add_controller (win, k);
  }
  gtk_window_present (GTK_WINDOW (win));
  /* the menu bar makes its popovers when it gets its model */
  cerca_popover (barra);

  while (!finito)
    g_main_context_iteration (NULL, TRUE);
  return 0;
}
