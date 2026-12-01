/* =============================================================================
 * lib/exwin/albero.c
 * EX-OS — Extensible Operating System
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 *
 * The tree, class "tree" (exwin.so 0.035, voce 140, the user's choice: in the
 * toolkit for everybody - Impostazioni, ExIDE, the file manager): items with
 * children, folders that open and close, an icon each if wanted.
 *
 * Not compiled alone: exwin.c includes it at its end, as griglia.c.
 *
 * ! NO FIXED NUMBER OF ITEMS OR LEVELS. Items live in an array that doubles;
 * an item's number (ExTreeItem) is its slot + 1, and a removed item's slot is
 * taken again by the next one added - like a file descriptor, a number is
 * good until its item is removed.
 *
 * ! THE ROWS ON SCREEN ARE A LIST REBUILT WHEN THE TREE CHANGES (opened,
 * closed, added, moved), not walked at every paint: drawing, the mouse and
 * the keys all ask "which item is row n", and with a list that is one look.
 *
 * Dragging an item onto another moves it (inside, if the target is a folder;
 * after it otherwise), only if the program asked (ex_tree_allow_drag): a tree
 * that is a view of something else - the files on a disk - must not reorder
 * itself on its own.
 * ============================================================================= */

#define AL_RIGA_H       18      /* a row */
#define AL_RIENTRO      16      /* pixels per level */
#define AL_INIZIO        4      /* trees: the first slots, then doubling */
#define AL_SOGLIA        4      /* pixels before a press becomes a drag */

typedef struct {
    unsigned char usato, aperto, cartella;
    char         *testo;
    unsigned long dato;
    ExIcon        ic;
    unsigned int  padre, primo, ultimo, prossimo, prima;   /* slot + 1, 0 = none */
} AlNodo;

typedef struct {
    unsigned int  usato;
    ExWindow      ogg;
    AlNodo       *n;
    unsigned int  nn, posti;     /* slots used (high mark) and room */
    unsigned int  primo_alto, ultimo_alto;                 /* the top level */
    unsigned int *vis;           /* the rows: slot + 1 of each visible item */
    unsigned int  nvis, vis_posti;
    unsigned char sporco;        /* vis to rebuild */
    unsigned char trascina;      /* the program allows moving by drag */
    unsigned int  sel;           /* slot + 1 */
    unsigned int  primo;         /* first row shown */
    unsigned int  evento;        /* (0.036) the branch of the last EXPAND, 0 = sel */
} Albero;

static Albero     **g_albero = 0;
static unsigned int g_albero_posti = 0;
static int          g_al_barra = 0, g_al_presa = 0;
static unsigned int g_al_preso = 0;     /* slot + 1 pressed, for a drag */
static unsigned int g_al_sopra = 0;     /* slot + 1 under a drag */
static int          g_al_px = 0, g_al_py = 0, g_al_via = 0;

static Albero *albero_di(const Oggetto *o)
{
    unsigned int i;
    ExWindow     h;

    if (!o || o->classe != CL_ALBERO) return 0;
    h = (ExWindow)(o->maniglia);
    for (i = 0; i < g_albero_posti; i++)
        if (g_albero[i]->usato && g_albero[i]->ogg == h) return g_albero[i];
    return 0;
}

static int albero_nuovo(Oggetto *o)
{
    Albero      *A = 0;
    unsigned int j;

    for (j = 0; j < g_albero_posti; j++)
        if (!g_albero[j]->usato) { A = g_albero[j]; break; }
    if (!A) {
        unsigned int prima = g_albero_posti;

        if (ptab_cresci((void ***)&g_albero, &g_albero_posti, AL_INIZIO, sizeof(Albero)) != 0)
            return 0;
        A = g_albero[prima];
    }
    memset(A, 0, sizeof(*A));
    A->ogg = (ExWindow)(o->maniglia);
    A->usato = 1;
    return 1;
}

static void albero_svuota(Albero *A)
{
    unsigned int i;

    for (i = 0; i < A->nn; i++) if (A->n[i].usato) free(A->n[i].testo);
    A->nn = 0;
    A->primo_alto = A->ultimo_alto = 0;
    A->nvis = 0;
    A->sel = 0;
    A->primo = 0;
    A->sporco = 1;
}

static void albero_via(Oggetto *o)
{
    Albero *A = albero_di(o);

    if (!A) return;
    albero_svuota(A);
    free(A->n);
    free(A->vis);
    memset(A, 0, sizeof(*A));
    g_al_barra = 0; g_al_preso = g_al_sopra = 0;
}

/* -----------------------------------------------------------------------------
 * The structure
 * --------------------------------------------------------------------------- */
static AlNodo *al_n(Albero *A, unsigned int s) { return (s && s <= A->nn && A->n[s - 1].usato) ? &A->n[s - 1] : 0; }

static unsigned int al_slot(Albero *A, unsigned long id)
{
    return (id && id <= A->nn && A->n[id - 1].usato) ? (unsigned int)id : 0;
}

/* first child slot of p (0 = the top level) */
static unsigned int al_primo(Albero *A, unsigned int p) { return p ? A->n[p - 1].primo : A->primo_alto; }

/* take s out of its parent's list */
static void al_stacca(Albero *A, unsigned int s)
{
    AlNodo *x = &A->n[s - 1];

    if (x->prima) A->n[x->prima - 1].prossimo = x->prossimo;
    else if (x->padre) A->n[x->padre - 1].primo = x->prossimo;
    else A->primo_alto = x->prossimo;
    if (x->prossimo) A->n[x->prossimo - 1].prima = x->prima;
    else if (x->padre) A->n[x->padre - 1].ultimo = x->prima;
    else A->ultimo_alto = x->prima;
    x->prima = x->prossimo = 0;
}

/* put s under p after `dopo` (0 = first; ~0u = last) */
static void al_attacca(Albero *A, unsigned int s, unsigned int p, unsigned int dopo)
{
    AlNodo       *x = &A->n[s - 1];
    unsigned int *primo = p ? &A->n[p - 1].primo : &A->primo_alto;
    unsigned int *ultimo = p ? &A->n[p - 1].ultimo : &A->ultimo_alto;

    x->padre = p;
    if (dopo == ~0u) dopo = *ultimo;
    x->prima = dopo;
    x->prossimo = dopo ? A->n[dopo - 1].prossimo : *primo;
    if (dopo) A->n[dopo - 1].prossimo = s; else *primo = s;
    if (x->prossimo) A->n[x->prossimo - 1].prima = s; else *ultimo = s;
}

static unsigned int al_nuovo_slot(Albero *A)
{
    unsigned int i;

    for (i = 0; i < A->nn; i++) if (!A->n[i].usato) return i + 1;
    if (A->nn == A->posti) {
        unsigned int posti = A->posti ? A->posti * 2 : 32;
        AlNodo *n = (AlNodo *)realloc(A->n, posti * sizeof(AlNodo));

        if (!n) return 0;
        A->n = n;
        A->posti = posti;
    }
    return ++A->nn;
}

static int al_discende(Albero *A, unsigned int s, unsigned int da)   /* s under da? */
{
    while (s) { if (s == da) return 1; s = A->n[s - 1].padre; }
    return 0;
}

static void al_togli(Albero *A, unsigned int s)
{
    while (A->n[s - 1].primo) al_togli(A, A->n[s - 1].primo);
    al_stacca(A, s);
    if (A->sel == s) A->sel = 0;
    if (g_al_preso == s) g_al_preso = 0;
    free(A->n[s - 1].testo);
    memset(&A->n[s - 1], 0, sizeof(AlNodo));
    A->sporco = 1;
}

static int al_livello(Albero *A, unsigned int s)
{
    int l = 0;

    while (A->n[s - 1].padre) { s = A->n[s - 1].padre; l++; }
    return l;
}

static int al_ha_figli(Albero *A, unsigned int s) { return A->n[s - 1].primo != 0 || A->n[s - 1].cartella; }

/* the visible rows, in order */
static void al_vis_aggiungi(Albero *A, unsigned int s)
{
    for (; s; s = A->n[s - 1].prossimo) {
        if (A->nvis == A->vis_posti) {
            unsigned int posti = A->vis_posti ? A->vis_posti * 2 : 64;
            unsigned int *v = (unsigned int *)realloc(A->vis, posti * sizeof(unsigned int));

            if (!v) return;
            A->vis = v;
            A->vis_posti = posti;
        }
        A->vis[A->nvis++] = s;
        if (A->n[s - 1].aperto) al_vis_aggiungi(A, A->n[s - 1].primo);
    }
}

static void al_vis(Albero *A)
{
    if (!A->sporco) return;
    A->nvis = 0;
    al_vis_aggiungi(A, A->primo_alto);
    A->sporco = 0;
}

static int al_riga_di(Albero *A, unsigned int s)
{
    unsigned int i;

    al_vis(A);
    for (i = 0; i < A->nvis; i++) if (A->vis[i] == s) return (int)i;
    return -1;
}

static unsigned int al_righe(const Oggetto *o)
{
    int r = (o->h - 2) / AL_RIGA_H;
    return r > 0 ? (unsigned int)r : 1;
}

static void al_limiti(const Oggetto *o, Albero *A)
{
    unsigned int pag = al_righe(o), mv;

    al_vis(A);
    mv = A->nvis > pag ? A->nvis - pag : 0;
    if (A->primo > mv) A->primo = mv;
}

static void al_segui(const Oggetto *o, Albero *A)
{
    int r = al_riga_di(A, A->sel);
    unsigned int pag = al_righe(o);

    if (r >= 0) {
        if ((unsigned int)r < A->primo) A->primo = (unsigned int)r;
        if ((unsigned int)r >= A->primo + pag) A->primo = (unsigned int)r - pag + 1;
    }
    al_limiti(o, A);
}

/* -----------------------------------------------------------------------------
 * Drawing
 * --------------------------------------------------------------------------- */
static void al_cartella(ExWindow f, int x, int y, int aperta)
{
    unsigned int giallo = 0x00E8C060, scuro = 0x00A07820;

    ex_fill_rect(f, x + 1, y + 3, 6, 2, giallo);
    ex_fill_rect(f, x + 1, y + 4, 14, 10, giallo);
    ex_draw_rect(f, x + 1, y + 4, 14, 10, scuro);
    if (aperta) ex_fill_rect(f, x + 3, y + 7, 12, 1, scuro);
}

static void albero_disegna(Oggetto *o, int x, int y)
{
    Albero      *A = albero_di(o);
    Oggetto     *r = radice(o->padre);
    GrClip       prima;
    unsigned int k, pag, mv;
    int          fuoco, barra, largo;

    ex_fill_rect(o->padre, x, y, o->w, o->h, TC.campo);
    ex_draw_sunken(o->padre, x, y, o->w, o->h);
    if (!A) return;
    al_limiti(o, A);
    pag = al_righe(o);
    barra = A->nvis > pag;
    largo = o->w - 4 - (barra ? AREA_BARRA : 0);
    fuoco = r && r->fuoco == (ExWindow)(o->maniglia);
    gr_clip_salva(&prima);
    clip_stringi(x + 2, y + 2, largo, o->h - 4);
    for (k = 0; k < pag && A->primo + k < A->nvis; k++) {
        unsigned int s = A->vis[A->primo + k];
        AlNodo      *n = &A->n[s - 1];
        int          ry = y + 2 + (int)k * AL_RIGA_H;
        int          lx = x + 4 + al_livello(A, s) * AL_RIENTRO;
        unsigned int fondo = TC.campo, testo = TC.campo_testo;

        if (s == A->sel) {
            fondo = fuoco ? TC.accento : TC.accento_chiaro;
            testo = fuoco ? TC.accento_testo : TC.campo_testo;
            ex_fill_rect(o->padre, x + 2, ry, largo, AL_RIGA_H, fondo);
        }
        if (g_al_via && s == g_al_sopra && s != g_al_preso)
            ex_draw_rect(o->padre, x + 2, ry, largo, AL_RIGA_H, TC.accento);
        if (al_ha_figli(A, s))      /* the triangle: right closed, down open */
            triangolino(o->padre, lx, ry + 5, 8, n->aperto ? 1 : 3, TC.campo_testo);
        lx += 12;
        if (n->ic) { ex_icon_draw(o->padre, n->ic, lx, ry + 1, 16, fondo); lx += 20; }
        else if (al_ha_figli(A, s)) { al_cartella(o->padre, lx, ry, n->aperto); lx += 20; }
        if (n->testo) ex_draw_text(o->padre, lx, ry + 1, n->testo, testo);
    }
    gr_clip_rimetti(&prima);
    if (fuoco) ex_draw_rect(o->padre, x + 1, y + 1, o->w - 2, o->h - 2, TC.accento);
    if (barra) {
        mv = A->nvis - pag;
        barra_disegna(o->padre, x + o->w - AREA_BARRA - 1, y + 1, o->h - 2, AREA_BARRA, 0, mv, pag, A->primo);
    }
}

/* -----------------------------------------------------------------------------
 * Keys and mouse
 * --------------------------------------------------------------------------- */
static void al_apri(Oggetto *o, Albero *A, unsigned int s, int on)
{
    if (!al_ha_figli(A, s) || A->n[s - 1].aperto == (on != 0)) return;
    A->n[s - 1].aperto = (unsigned char)(on != 0);
    A->evento = s;
    /* the selection inside a closed branch goes to the branch */
    if (!on && A->sel && A->sel != s && al_discende(A, A->sel, s)) A->sel = s;
    A->sporco = 1;
    al_segui(o, A);
    manda_comando((ExWindow)(o->maniglia), o->id, EX_TREE_EXPAND);
}

static int albero_tasto(Oggetto *o, unsigned int k)
{
    Albero      *A = albero_di(o);
    unsigned int c = k & KBD_KEY_MASK, prima;
    int          r;

    if (!A) return 0;
    A->evento = 0;
    al_vis(A);
    if (!A->nvis) return 0;
    prima = A->sel;
    r = al_riga_di(A, A->sel);
    switch (c) {
    case KBD_K_UP:    r = r > 0 ? r - 1 : 0; break;
    case KBD_K_DOWN:  r = r < 0 ? 0 : (r + 1 < (int)A->nvis ? r + 1 : r); break;
    case KBD_K_HOME:  r = 0; break;
    case KBD_K_END:   r = (int)A->nvis - 1; break;
    case KBD_K_PGUP:  r = r - (int)al_righe(o) > 0 ? r - (int)al_righe(o) : 0; break;
    case KBD_K_PGDN:  r = r + (int)al_righe(o) < (int)A->nvis ? r + (int)al_righe(o) : (int)A->nvis - 1; break;
    case KBD_K_RIGHT:
        if (A->sel && al_ha_figli(A, A->sel)) {
            if (!A->n[A->sel - 1].aperto) { al_apri(o, A, A->sel, 1); return 1; }
            if (A->n[A->sel - 1].primo) r++;
        }
        break;
    case KBD_K_LEFT:
        if (A->sel && A->n[A->sel - 1].aperto) { al_apri(o, A, A->sel, 0); return 1; }
        if (A->sel && A->n[A->sel - 1].padre) r = al_riga_di(A, A->n[A->sel - 1].padre);
        break;
    case '\n': case '\r':
        if (A->sel) manda_comando((ExWindow)(o->maniglia), o->id, EX_TREE_ACTIVATE);
        return 1;
    default: {
        /* a letter: the next visible item starting with it */
        unsigned int i;

        if (c < 0x21 || c > 0x7E) return 0;
        for (i = 1; i <= A->nvis; i++) {
            unsigned int v = A->vis[((unsigned int)(r < 0 ? 0 : r) + i) % A->nvis];
            const char  *t = A->n[v - 1].testo;

            if (t && (t[0] | 0x20) == (char)(c | 0x20)) { r = al_riga_di(A, v); break; }
        }
        break;
    }
    }
    if (r < 0) r = 0;
    A->sel = A->vis[r];
    al_segui(o, A);
    if (A->sel != prima) manda_comando((ExWindow)(o->maniglia), o->id, EX_TREE_SELECT);
    return 1;
}

/* the row under a point: slot + 1, 0 = none; *tri = 1 on the triangle */
static unsigned int al_sotto(Oggetto *o, Albero *A, int px, int py, int *tri)
{
    int ox, oy, lx, ly, k, lv;
    unsigned int s;

    origine(o, &ox, &oy);
    lx = px - (ox + o->x);
    ly = py - (oy + o->y) - 2;
    *tri = 0;
    if (ly < 0) return 0;
    k = ly / AL_RIGA_H;
    al_vis(A);
    if (A->primo + (unsigned int)k >= A->nvis) return 0;
    s = A->vis[A->primo + (unsigned int)k];
    lv = 4 + al_livello(A, s) * AL_RIENTRO;
    if (al_ha_figli(A, s) && lx >= lv - 2 && lx < lv + 12) *tri = 1;
    return s;
}

static int al_su_barra(Oggetto *o, Albero *A, int px)
{
    int ox, oy;

    origine(o, &ox, &oy);
    return A->nvis > al_righe(o) && px - (ox + o->x) >= o->w - AREA_BARRA - 1;
}

static void al_barra_clic(Oggetto *o, Albero *A, int py)
{
    int ox, oy, pos, lun = o->h - 2, gola, cp, cl;
    unsigned int pag = al_righe(o), mv = A->nvis - pag;

    origine(o, &ox, &oy);
    pos = py - (oy + o->y) - 1;
    barra_geo(lun, AREA_BARRA, mv, pag, A->primo, &gola, &cp, &cl);
    if (pos < AREA_BARRA)                 A->primo = A->primo ? A->primo - 1 : 0;
    else if (pos >= lun - AREA_BARRA)     A->primo++;
    else if (pos < AREA_BARRA + cp)       A->primo = A->primo > pag ? A->primo - pag : 0;
    else if (pos >= AREA_BARRA + cp + cl) A->primo += pag;
    else { g_al_barra = 1; g_al_presa = pos - AREA_BARRA - cp; }
    al_limiti(o, A);
}

/* A press: the event for EXM_COMMAND, 0 = none. */
static long albero_giu(Oggetto *o, int px, int py, int doppio)
{
    Albero      *A = albero_di(o);
    unsigned int s, prima;
    int          tri;

    if (!A) return 0;
    A->evento = 0;
    if (al_su_barra(o, A, px)) { al_barra_clic(o, A, py); return 0; }
    s = al_sotto(o, A, px, py, &tri);
    if (!s) return 0;
    if (tri) { al_apri(o, A, s, !A->n[s - 1].aperto); return 0; }
    prima = A->sel;
    A->sel = s;
    al_segui(o, A);
    g_al_preso = A->trascina ? s : 0;
    g_al_px = px; g_al_py = py; g_al_via = 0; g_al_sopra = 0;
    if (doppio) {
        if (al_ha_figli(A, s)) al_apri(o, A, s, !A->n[s - 1].aperto);
        return EX_TREE_ACTIVATE;
    }
    return s != prima ? EX_TREE_SELECT : 0;
}

/* The pointer moves with the button down. 1 = something to redraw. */
static int albero_trascina(Oggetto *o, int px, int py)
{
    Albero *A = albero_di(o);

    if (!A) return 0;
    if (g_al_barra) {
        int ox, oy, pos, lun = o->h - 2, gola, cp, cl, libero, nuovo;
        unsigned int pag = al_righe(o), mv = A->nvis > pag ? A->nvis - pag : 0, prima = A->primo;

        origine(o, &ox, &oy);
        pos = py - (oy + o->y) - 1;
        barra_geo(lun, AREA_BARRA, mv, pag, A->primo, &gola, &cp, &cl);
        libero = gola - cl;
        if (libero <= 0 || !mv) return 0;
        nuovo = pos - AREA_BARRA - g_al_presa;
        if (nuovo < 0) nuovo = 0;
        if (nuovo > libero) nuovo = libero;
        A->primo = (unsigned int)((long)nuovo * (long)mv / libero);
        return A->primo != prima;
    }
    if (g_al_preso) {
        int tri;
        unsigned int s;

        if (!g_al_via && (px - g_al_px) * (px - g_al_px) + (py - g_al_py) * (py - g_al_py) < AL_SOGLIA * AL_SOGLIA)
            return 0;
        g_al_via = 1;
        s = al_sotto(o, A, px, py, &tri);
        if (s && al_discende(A, s, g_al_preso)) s = 0;      /* not into itself */
        if (s == g_al_sopra) return 0;
        g_al_sopra = s;
        return 1;
    }
    return 0;
}

/* The button goes up: a drag ends with a move. The event, 0 = none. */
static long albero_su(Oggetto *o)
{
    Albero      *A = albero_di(o);
    unsigned int s = g_al_preso, t = g_al_sopra;
    int          via = g_al_via;

    g_al_barra = 0; g_al_preso = 0; g_al_sopra = 0; g_al_via = 0;
    if (!A || !via || !s || !t || s == t || !al_n(A, s) || !al_n(A, t)) return 0;
    al_stacca(A, s);
    if (al_ha_figli(A, t)) { al_attacca(A, s, t, ~0u); A->n[t - 1].aperto = 1; }
    else al_attacca(A, s, A->n[t - 1].padre, t);
    A->sporco = 1;
    A->sel = s;
    al_segui(o, A);
    return EX_TREE_MOVED;
}

static int albero_rotella(Oggetto *o, int passo)
{
    Albero *A = albero_di(o);

    if (!A) return 0;
    al_vis(A);
    return rotella_sposta(&A->primo, passo, A->nvis, al_righe(o));
}

static void albero_destro(Oggetto *o, int px, int py)
{
    Albero      *A = albero_di(o);
    unsigned int s;
    int          tri;

    if (!A) return;
    s = al_sotto(o, A, px, py, &tri);
    if (s) A->sel = s;
}

/* =============================================================================
 * The API (exwin.h)
 * ============================================================================= */
static Albero *al_api(ExWindow t, Oggetto **o)
{
    *o = ogg(t);
    return albero_di(*o);
}

ExTreeItem ex_tree_insert(ExWindow t, ExTreeItem parent, ExTreeItem after, const char *text)
{
    Oggetto     *o;
    Albero      *A = al_api(t, &o);
    unsigned int p, d = 0, s;

    if (!A) return 0;
    p = al_slot(A, parent);
    if (parent && !p) return 0;
    if (after == EX_TREE_LAST) d = ~0u;
    else if (after) {
        d = al_slot(A, after);
        if (!d || A->n[d - 1].padre != p) return 0;
    }
    s = al_nuovo_slot(A);
    if (!s) return 0;
    memset(&A->n[s - 1], 0, sizeof(AlNodo));
    A->n[s - 1].usato = 1;
    A->n[s - 1].testo = text ? (char *)malloc(strlen(text) + 1) : 0;
    if (text && !A->n[s - 1].testo) { A->n[s - 1].usato = 0; return 0; }
    if (text) strcpy(A->n[s - 1].testo, text);
    al_attacca(A, s, p, d);
    A->sporco = 1;
    return s;
}

ExTreeItem ex_tree_add(ExWindow t, ExTreeItem parent, const char *text)
{
    return ex_tree_insert(t, parent, EX_TREE_LAST, text);
}

int ex_tree_remove(ExWindow t, ExTreeItem item)
{
    Oggetto     *o;
    Albero      *A = al_api(t, &o);
    unsigned int s;

    if (!A || !(s = al_slot(A, item))) return -1;
    al_togli(A, s);
    al_limiti(o, A);
    return 0;
}

void ex_tree_clear(ExWindow t)
{
    Oggetto *o;
    Albero  *A = al_api(t, &o);

    if (A) albero_svuota(A);
}

int ex_tree_set_text(ExWindow t, ExTreeItem item, const char *text)
{
    Oggetto     *o;
    Albero      *A = al_api(t, &o);
    unsigned int s;
    char        *n;

    if (!A || !(s = al_slot(A, item))) return -1;
    n = (char *)malloc(strlen(text ? text : "") + 1);
    if (!n) return -1;
    strcpy(n, text ? text : "");
    free(A->n[s - 1].testo);
    A->n[s - 1].testo = n;
    return 0;
}

int ex_tree_get_text(ExWindow t, ExTreeItem item, char *buf, unsigned int size)
{
    Oggetto     *o;
    Albero      *A = al_api(t, &o);
    unsigned int s;
    const char  *x;
    size_t       l;

    if (buf && size) buf[0] = '\0';
    if (!A || !(s = al_slot(A, item))) return -1;
    x = A->n[s - 1].testo ? A->n[s - 1].testo : "";
    l = strlen(x);
    if (buf && size) {
        size_t c = l < size - 1 ? l : size - 1;
        memcpy(buf, x, c);
        buf[c] = '\0';
    }
    return (int)l;
}

int ex_tree_set_data(ExWindow t, ExTreeItem item, unsigned long data)
{
    Oggetto     *o;
    Albero      *A = al_api(t, &o);
    unsigned int s;

    if (!A || !(s = al_slot(A, item))) return -1;
    A->n[s - 1].dato = data;
    return 0;
}

unsigned long ex_tree_get_data(ExWindow t, ExTreeItem item)
{
    Oggetto     *o;
    Albero      *A = al_api(t, &o);
    unsigned int s;

    return (A && (s = al_slot(A, item))) ? A->n[s - 1].dato : 0;
}

int ex_tree_set_icon(ExWindow t, ExTreeItem item, ExIcon ic)
{
    Oggetto     *o;
    Albero      *A = al_api(t, &o);
    unsigned int s;

    if (!A || !(s = al_slot(A, item))) return -1;
    A->n[s - 1].ic = ic;
    return 0;
}

int ex_tree_set_folder(ExWindow t, ExTreeItem item, int on)
{
    Oggetto     *o;
    Albero      *A = al_api(t, &o);
    unsigned int s;

    if (!A || !(s = al_slot(A, item))) return -1;
    A->n[s - 1].cartella = (unsigned char)(on != 0);
    A->sporco = 1;
    return 0;
}

int ex_tree_is_folder(ExWindow t, ExTreeItem item)
{
    Oggetto     *o;
    Albero      *A = al_api(t, &o);
    unsigned int s;

    return (A && (s = al_slot(A, item))) ? al_ha_figli(A, s) : 0;
}

int ex_tree_expand(ExWindow t, ExTreeItem item, int on)
{
    Oggetto     *o;
    Albero      *A = al_api(t, &o);
    unsigned int s;

    if (!A || !(s = al_slot(A, item))) return -1;
    A->n[s - 1].aperto = (unsigned char)(on != 0);
    if (!on && A->sel && A->sel != s && al_discende(A, A->sel, s)) A->sel = s;
    A->sporco = 1;
    al_limiti(o, A);
    return 0;
}

int ex_tree_is_expanded(ExWindow t, ExTreeItem item)
{
    Oggetto     *o;
    Albero      *A = al_api(t, &o);
    unsigned int s;

    return (A && (s = al_slot(A, item))) ? A->n[s - 1].aperto : 0;
}

ExTreeItem ex_tree_get_selected(ExWindow t)
{
    Oggetto *o;
    Albero  *A = al_api(t, &o);

    return A ? A->sel : 0;
}

/* (0.036) the item of the event being handled: the branch for EX_TREE_EXPAND
 * (a click on a triangle does not change the chosen item), else the chosen */
ExTreeItem ex_tree_event_item(ExWindow t)
{
    Oggetto *o;
    Albero  *A = al_api(t, &o);

    if (!A) return 0;
    return A->evento && al_n(A, A->evento) ? A->evento : A->sel;
}

/* chooses an item, opening the branches above it and scrolling to it */
int ex_tree_select(ExWindow t, ExTreeItem item)
{
    Oggetto     *o;
    Albero      *A = al_api(t, &o);
    unsigned int s, p;

    if (!A) return -1;
    if (!item) { A->sel = 0; return 0; }
    if (!(s = al_slot(A, item))) return -1;
    for (p = A->n[s - 1].padre; p; p = A->n[p - 1].padre)
        if (!A->n[p - 1].aperto) { A->n[p - 1].aperto = 1; A->sporco = 1; }
    A->sel = s;
    al_segui(o, A);
    return 0;
}

ExTreeItem ex_tree_parent(ExWindow t, ExTreeItem item)
{
    Oggetto     *o;
    Albero      *A = al_api(t, &o);
    unsigned int s;

    return (A && (s = al_slot(A, item))) ? A->n[s - 1].padre : 0;
}

ExTreeItem ex_tree_first_child(ExWindow t, ExTreeItem item)
{
    Oggetto     *o;
    Albero      *A = al_api(t, &o);
    unsigned int s;

    if (!A) return 0;
    if (!item) return A->primo_alto;
    return (s = al_slot(A, item)) ? al_primo(A, s) : 0;
}

ExTreeItem ex_tree_next(ExWindow t, ExTreeItem item)
{
    Oggetto     *o;
    Albero      *A = al_api(t, &o);
    unsigned int s;

    return (A && (s = al_slot(A, item))) ? A->n[s - 1].prossimo : 0;
}

ExTreeItem ex_tree_prev(ExWindow t, ExTreeItem item)
{
    Oggetto     *o;
    Albero      *A = al_api(t, &o);
    unsigned int s;

    return (A && (s = al_slot(A, item))) ? A->n[s - 1].prima : 0;
}

/* moves item (with its children) under parent, after `after` (0 = first,
 * EX_TREE_LAST = last); not into itself */
int ex_tree_move(ExWindow t, ExTreeItem item, ExTreeItem parent, ExTreeItem after)
{
    Oggetto     *o;
    Albero      *A = al_api(t, &o);
    unsigned int s, p, d = 0;

    if (!A || !(s = al_slot(A, item))) return -1;
    p = al_slot(A, parent);
    if ((parent && !p) || (p && al_discende(A, p, s))) return -1;
    if (after == EX_TREE_LAST) d = ~0u;
    else if (after) {
        d = al_slot(A, after);
        if (!d || d == s || A->n[d - 1].padre != p) return -1;
    }
    al_stacca(A, s);
    al_attacca(A, s, p, d);
    A->sporco = 1;
    al_limiti(o, A);
    return 0;
}

void ex_tree_allow_drag(ExWindow t, int on)
{
    Oggetto *o;
    Albero  *A = al_api(t, &o);

    if (A) A->trascina = (unsigned char)(on != 0);
}

unsigned int ex_tree_count(ExWindow t)
{
    Oggetto     *o;
    Albero      *A = al_api(t, &o);
    unsigned int i, n = 0;

    if (A) for (i = 0; i < A->nn; i++) n += A->n[i].usato;
    return n;
}
