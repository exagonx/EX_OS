/* =============================================================================
 * lib/exwin/exwin.hpp
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * ExWin per C++ — un involucro sottile, e sottile di proposito
 *
 * ! NON C'E' UN SECONDO TOOLKIT QUI DENTRO. Questo file avvolge le stesse
 * funzioni C: nessuna gerarchia di classi, nessun conteggio dei riferimenti,
 * nessun std::. Un involucro che aggiungesse un proprio modello a oggetti
 * sarebbe una seconda cosa da tenere allineata alla prima, e le due
 * divergerebbero — mentre qui, se ex_create() cambia, questo file non compila
 * piu' e lo si scopre subito.
 *
 * ! E NON SERVONO ECCEZIONI NE' RTTI. Una finestra che non si crea rende una
 * maniglia nulla, come in C: valido() lo dice. Cosi' l'involucro si usa anche
 * dove il runtime C++ e' ridotto all'osso.
 *
 *     #include <exwin.hpp>
 *
 *     static long proc(ExWindow f, unsigned m, unsigned wp, long lp) { ... }
 *
 *     int main() {
 *         ExWin::Window f("Prova", 100, 100, 320, 200, proc);
 *         ExWin::Button ok(f, "OK", 20, 140, 80, 24, ID_OK);
 *         return ExWin::run();
 *     }
 * ============================================================================= */

#ifndef EXWIN_HPP
#define EXWIN_HPP

#include "exwin.h"

namespace ExWin {

/* The handle with a little convenience around it. It owns nothing: the C
 * library keeps the objects, exactly as in C. */
class Object {
public:
    Object() : h(0) {}
    explicit Object(ExWindow f) : h(f) {}

    bool        valid() const  { return h != 0; }
    ExWindow    handle() const { return h; }
    operator ExWindow() const  { return h; }

    void        set_text(const char *s) { ex_set_text(h, s); }
    const char *text() const            { return ex_get_text(h); }
    void        show(bool v = true)     { ex_show(h, v ? 1 : 0); }
    void        move(int x, int y)      { ex_move(h, x, y); }
    /* h_ and not h: the member is already called that, and is the handle. */
    void        resize(int w, int h_)   { ex_resize(h, w, h_); }
    void        frame(int modo)         { ex_window_frame(h, modo); }
    void        pointer(int forma)      { ex_window_pointer(h, forma); }
    void        draw_raised(int x, int y, int w, int h_) { ex_draw_raised(h, x, y, w, h_); }
    void        draw_sunken(int x, int y, int w, int h_) { ex_draw_sunken(h, x, y, w, h_); }

    /* The Italian names of before 3 October 2026, deprecated. */
    bool        valido() const           { return valid(); }
    ExWindow    maniglia() const         { return h; }
    void        testo(const char *s)     { set_text(s); }
    const char *testo() const            { return text(); }
    void        mostra(bool v = true)    { show(v); }
    void        sposta(int x, int y)     { move(x, y); }
    void        misura(int w, int h_)    { resize(w, h_); }
    void        rilievo(int x, int y, int w, int h_) { draw_raised(x, y, w, h_); }
    void        incavo(int x, int y, int w, int h_)  { draw_sunken(x, y, w, h_); }

protected:
    ExWindow h;
};

class Window : public Object {
public:
    Window(const char *title, int x, int y, int w, int h_,
           ExWindowProc proc,
           unsigned int style = EX_CAPTION | EX_BORDER | EX_CLOSEBOX)
    {
        h = ex_create("window", title, style, x, y, w, h_, 0, 0, proc);
    }

    ~Window() { if (h) ex_destroy(h); }

    void set_title(const char *s) { ex_set_title(h, s); }
    void update()                 { ex_update(h); }
    void draw_children()          { ex_draw_children(h); }
    void fill_rect(int x, int y, int w, int h_, unsigned int c)
                                  { ex_fill_rect(h, x, y, w, h_, c); }
    void draw_text(int x, int y, const char *s, unsigned int c)
                                  { ex_draw_text(h, x, y, s, c); }
    bool draw_image(const char *path, int x = 0, int y = 0)
                                  { return ex_draw_image(h, path, x, y) != 0; }

    /* The Italian names, deprecated. */
    void titolo(const char *s)    { set_title(s); }
    void aggiorna()               { update(); }
    void riempi(int x, int y, int w, int h_, unsigned int c) { fill_rect(x, y, w, h_, c); }
    void scrivi(int x, int y, const char *s, unsigned int c) { draw_text(x, y, s, c); }
    bool immagine(const char *p, int x = 0, int y = 0)       { return draw_image(p, x, y); }

private:
    /* ! NOT COPYABLE. Two Window objects with the same handle would mean two
     * destructors on the same window: the second ex_destroy() would work on
     * a handle already freed. */
    Window(const Window &);
    Window &operator=(const Window &);
};

/* The controls. They are all the same call with a different class, which is
 * why adding one does not touch this file by more than a line. */
#define EXWIN_CONTROL(Name, cls)                                              \
    class Name : public Object {                                              \
    public:                                                                   \
        Name(ExWindow parent, const char *title, int x, int y,                \
             int w, int h_, unsigned int id = 0)                              \
        { h = ex_create(cls, title, EX_CHILD, x, y, w, h_, parent, id, 0); } \
    }

EXWIN_CONTROL(Button,    "button");
EXWIN_CONTROL(Label,     "label");
EXWIN_CONTROL(TextBox,   "textbox");
EXWIN_CONTROL(Frame,     "frame");
EXWIN_CONTROL(Separator, "separator");
EXWIN_CONTROL(Header,    "header");
EXWIN_CONTROL(MenuItem,  "menuitem");

#undef EXWIN_CONTROL

/* A terminal: a program in a text grid. With argv (exwin.so 0.037) the
 * program gets its arguments, argv ending with 0. */
class Terminal : public Object {
public:
    Terminal(ExWindow parent, const char *program, int x, int y, int w, int h_, unsigned int id = 0)
    { h = ex_create("terminal", program, EX_CHILD, x, y, w, h_, parent, id, 0); }
    Terminal(ExWindow parent, char *const argv[], int x, int y, int w, int h_, unsigned int id = 0)
    { h = ex_terminal_create(argv, EX_CHILD, x, y, w, h_, parent, id); }
};

/* The grid (exwin.so 0.034): the C functions, with the handle inside. */
class Grid : public Object {
public:
    Grid(ExWindow parent, const char *title, int x, int y, int w, int h_, unsigned int id = 0)
    { h = ex_create("grid", title, EX_CHILD, x, y, w, h_, parent, id, 0); }

    int  set_col(unsigned int c, const char *title, int type, int width = 0)
                                                { return ex_grid_set_col(h, c, title, type, width); }
    int  set_rows(unsigned int n)               { return ex_grid_set_rows(h, n); }
    unsigned int rows() const                   { return ex_grid_rows(h); }
    unsigned int cols() const                   { return ex_grid_cols(h); }
    int  add_row()                              { return ex_grid_add_row(h); }
    int  set_text(unsigned int r, unsigned int c, const char *t) { return ex_grid_set_text(h, r, c, t); }
    int  get_text(unsigned int r, unsigned int c, char *buf, unsigned int n) const
                                                { return ex_grid_get_text(h, r, c, buf, n); }
    int  set_int(unsigned int r, unsigned int c, long v)        { return ex_grid_set_int(h, r, c, v); }
    int  get_int(unsigned int r, unsigned int c, long *v) const { return ex_grid_get_int(h, r, c, v); }
    int  set_double(unsigned int r, unsigned int c, double v)   { return ex_grid_set_double(h, r, c, v); }
    int  get_double(unsigned int r, unsigned int c, double *v) const { return ex_grid_get_double(h, r, c, v); }
    void show_name(bool v = true)               { ex_grid_show_name(h, v ? 1 : 0); }
    void on_change(ExGridCheck fn)              { ex_grid_on_change(h, fn); }
    int  set_row_tag(unsigned int r, unsigned long t) { return ex_grid_set_row_tag(h, r, t); }
    unsigned long row_tag(unsigned int r) const { return ex_grid_get_row_tag(h, r); }
};

/* The tree (exwin.so 0.035). */
class Tree {
public:
    ExWindow h;
    Tree(ExWindow w = 0) : h(w) {}
    ExTreeItem add(ExTreeItem parent, const char *t)          { return ex_tree_add(h, parent, t); }
    ExTreeItem insert(ExTreeItem p, ExTreeItem after, const char *t) { return ex_tree_insert(h, p, after, t); }
    int  remove(ExTreeItem i)                                 { return ex_tree_remove(h, i); }
    void clear()                                              { ex_tree_clear(h); }
    unsigned int count() const                                { return ex_tree_count(h); }
    int  set_text(ExTreeItem i, const char *t)                { return ex_tree_set_text(h, i, t); }
    int  get_text(ExTreeItem i, char *b, unsigned int n) const { return ex_tree_get_text(h, i, b, n); }
    int  set_data(ExTreeItem i, unsigned long d)              { return ex_tree_set_data(h, i, d); }
    unsigned long data(ExTreeItem i) const                    { return ex_tree_get_data(h, i); }
    int  set_icon(ExTreeItem i, ExIcon ic)                    { return ex_tree_set_icon(h, i, ic); }
    int  set_folder(ExTreeItem i, bool on = true)             { return ex_tree_set_folder(h, i, on ? 1 : 0); }
    int  expand(ExTreeItem i, bool on = true)                 { return ex_tree_expand(h, i, on ? 1 : 0); }
    ExTreeItem selected() const                               { return ex_tree_get_selected(h); }
    ExTreeItem event_item() const                             { return ex_tree_event_item(h); }
    int  select(ExTreeItem i)                                 { return ex_tree_select(h, i); }
    ExTreeItem parent(ExTreeItem i) const                     { return ex_tree_parent(h, i); }
    ExTreeItem first_child(ExTreeItem i) const                { return ex_tree_first_child(h, i); }
    ExTreeItem next(ExTreeItem i) const                       { return ex_tree_next(h, i); }
    int  move(ExTreeItem i, ExTreeItem p, ExTreeItem after)   { return ex_tree_move(h, i, p, after); }
    void allow_drag(bool on = true)                           { ex_tree_allow_drag(h, on ? 1 : 0); }
};

/* The message loop, as in C but in one line. */
inline int run()
{
    ExMsg m;
    while (ex_get_message(&m)) ex_dispatch(&m);
    return 0;
}

inline void quit(int code = 0) { ex_quit(code); }

/* The Start menu file (voce 140, ex_appmenu_* in appmenu.h): owns the tree,
 * frees it when it goes. Not copied; moved with release(). */
class AppMenu {
public:
    ExAppMenu *m;
    AppMenu() : m(ex_appmenu_new()) {}
    explicit AppMenu(ExAppMenu *p) : m(p) {}
    ~AppMenu()                                     { ex_appmenu_free(m); }
    bool ok() const                                { return m != 0; }
    ExAppMenu *release()                           { ExAppMenu *p = m; m = 0; return p; }
    bool load(const char *path, char *err = 0, unsigned int n = 0)
        { ex_appmenu_free(m); m = ex_appmenu_load(path, err, n); return m != 0; }
    bool load_system(int *from_txt = 0, char *err = 0, unsigned int n = 0)
        { ex_appmenu_free(m); m = ex_appmenu_load_system(from_txt, err, n); return m != 0; }
    bool save(const char *path, char *err = 0, unsigned int n = 0) const
        { return ex_appmenu_save(m, path, err, n) == 0; }
    ExAppNode *menu()                              { return m ? &m->menu : 0; }
    ExAppNode *hidden()                            { return m ? &m->hidden : 0; }
    ExAppNode *find(const char *path)              { return ex_appmenu_find(m, path); }
    ExAppNode *add_line(const char *line)          { return ex_appmenu_add_line(m, line); }
    int  merge(const AppMenu &src, int (*keep)(const char *) = 0, int how = 0)
        { return ex_appmenu_merge(m, src.m, keep, how); }
private:
    AppMenu(const AppMenu &);
    AppMenu &operator=(const AppMenu &);
};

/* The Italian names of before 3 October 2026, deprecated. */
typedef Object    Oggetto;
typedef Window    Finestra;
typedef Button    Pulsante;
typedef Label     Etichetta;
typedef TextBox   Testo;
typedef Frame     Riquadro;
typedef Separator Separatore;
typedef Header    Intestazione;
inline int  gira()               { return run(); }
inline void esci(int codice = 0) { quit(codice); }

} /* namespace ExWin */

#endif /* EXWIN_HPP */
