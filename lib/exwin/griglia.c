/* =============================================================================
 * lib/exwin/griglia.c
 * EX-OS — Extensible Operating System
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * =============================================================================
 *
 * The grid, class "grid" (exwin.so 0.034, voce 141): rows and columns like a
 * spreadsheet - column headers (A, B, C... or a title), row numbers, a cell
 * cursor, a type for every column, editing inside the cell.
 *
 * Not compiled alone: exwin.c includes it at its end, because a control lives
 * on the toolkit's statics (Oggetto, the drawing, the focus, the clip).
 *
 * ! NO FIXED NUMBER OF ROWS OR COLUMNS. Both are arrays that double; a cell is
 * a malloc'd string, 0 when empty. The scroll bars show what is loaded.
 *
 * ! THE CELL EDITOR IS A REAL TEXT BOX, a child of the grid, created over the
 * cell and destroyed when the edit ends. Selection, clipboard, UTF-8 and the
 * caret come for free; writing a second editor for the grid would have meant
 * a second set of bugs in the same place.
 *
 * ! EVERY CELL IS KEPT AS TEXT, checked and normalised by the column's type
 * when it goes in: an integer column never holds "abc", a date column holds
 * YYYY-MM-DD whatever was typed. The typed getters parse it back.
 * ============================================================================= */

#define GR_RIGA_H       18      /* a row */
#define GR_INTEST_H     18      /* the row of column headers */
#define GR_NOME_H       20      /* the grid's name above it */
#define GR_COL_LARG     80      /* a new column */
#define GR_COL_MIN      16      /* a column dragged narrower stops here */
#define GR_PRESA         3      /* pixels each side of a header edge */
#define GR_INIZIO        4      /* grids: the first slots, then doubling */

typedef struct {
    char         *titolo;       /* malloc'd; 0 = the letters A, B, ... */
    int           tipo;         /* EX_GRID_* */
    int           larg;         /* pixels */
    unsigned char sola;         /* read-only for the user */
} GrCol;

typedef struct {
    unsigned int  usato;
    ExWindow      ogg;
    GrCol        *col;
    unsigned int  ncol, col_posti;
    char       ***riga;         /* riga[r][c]; every row has col_posti cells */
    unsigned int  nrig, rig_posti;
    unsigned long *tag;         /* the program's number for each row, moves with it */
    unsigned int  cr, cc;       /* the cursor */
    unsigned int  primo, sx;    /* first row and first column shown */
    unsigned char nome, intest, numeri;
    ExWindow      editor;       /* the text box while a cell is edited */
    unsigned int  er, ec;       /* the cell being edited */
    ExGridCheck   controllo;
} Griglia;

static Griglia    **g_griglia = 0;
static unsigned int g_griglia_posti = 0;
static int          g_gr_bordo = 0;     /* column + 1 whose header edge is dragged */
static int          g_gr_bordo_x = 0, g_gr_bordo_l = 0;
static int          g_gr_barra = 0;     /* 1 vertical, 2 horizontal thumb dragged */
static int          g_gr_presa = 0;

typedef struct {
    int nome_h, intest_h, num_w;
    int dx, dy, dw, dh;         /* the cells, relative to the control */
    unsigned int vis;           /* whole rows that fit */
} GrGeo;

static Griglia *griglia_di(const Oggetto *o)
{
    unsigned int i;
    ExWindow     h;

    if (!o || o->classe != CL_GRIGLIA) return 0;
    h = (ExWindow)(o->maniglia);
    for (i = 0; i < g_griglia_posti; i++)
        if (g_griglia[i]->usato && g_griglia[i]->ogg == h) return g_griglia[i];
    return 0;
}

static Griglia *griglia_da_h(ExWindow g) { return griglia_di(ogg(g)); }

/* The grid whose cell editor this text box is, or 0. */
static Griglia *griglia_dell_editore(const Oggetto *o)
{
    Griglia *G;

    if (!o || o->classe != CL_TESTO || !o->padre) return 0;
    G = griglia_da_h(o->padre);
    return (G && G->editor == (ExWindow)(o->maniglia)) ? G : 0;
}

static int griglia_nuova(Oggetto *o)
{
    Griglia     *G = 0;
    unsigned int j;

    for (j = 0; j < g_griglia_posti; j++)
        if (!g_griglia[j]->usato) { G = g_griglia[j]; break; }
    if (!G) {
        unsigned int prima = g_griglia_posti;

        if (ptab_cresci((void ***)&g_griglia, &g_griglia_posti, GR_INIZIO,
                        sizeof(Griglia)) != 0) return 0;
        G = g_griglia[prima];
    }
    memset(G, 0, sizeof(*G));
    G->ogg    = (ExWindow)(o->maniglia);
    G->intest = 1;
    G->numeri = 1;
    G->usato  = 1;
    return 1;
}

static void griglia_via(Oggetto *o)
{
    Griglia     *G = griglia_di(o);
    unsigned int r, c;

    if (!G) return;
    for (r = 0; r < G->nrig; r++) {
        for (c = 0; c < G->ncol; c++) free(G->riga[r][c]);
        free(G->riga[r]);
    }
    free(G->riga);
    free(G->tag);
    for (c = 0; c < G->ncol; c++) free(G->col[c].titolo);
    free(G->col);
    memset(G, 0, sizeof(*G));
    g_gr_bordo = g_gr_barra = 0;
}

/* -----------------------------------------------------------------------------
 * Room
 * --------------------------------------------------------------------------- */
static int griglia_col_posto(Griglia *G, unsigned int n)
{
    unsigned int posti, r;
    GrCol       *nc;

    if (n <= G->col_posti) return 1;
    posti = G->col_posti ? G->col_posti : 8;
    while (posti < n) posti *= 2u;
    nc = (GrCol *)realloc(G->col, posti * sizeof(GrCol));
    if (!nc) return 0;
    memset(nc + G->col_posti, 0, (posti - G->col_posti) * sizeof(GrCol));
    G->col = nc;
    /* a row grown before a failure keeps its room: realloc again is harmless */
    for (r = 0; r < G->nrig; r++) {
        char **v = (char **)realloc(G->riga[r], posti * sizeof(char *));

        if (!v) return 0;
        memset(v + G->col_posti, 0, (posti - G->col_posti) * sizeof(char *));
        G->riga[r] = v;
    }
    G->col_posti = posti;
    return 1;
}

static int griglia_rig_posto(Griglia *G, unsigned int n)
{
    unsigned int posti;
    char      ***nr;

    if (n <= G->rig_posti) return 1;
    posti = G->rig_posti ? G->rig_posti : 16;
    while (posti < n) posti *= 2u;
    nr = (char ***)realloc(G->riga, posti * sizeof(char **));
    if (!nr) return 0;
    G->riga = nr;
    {
        unsigned long *t = (unsigned long *)realloc(G->tag, posti * sizeof(unsigned long));

        if (!t) return 0;       /* riga grown alone is harmless: rig_posti not moved */
        G->tag = t;
    }
    G->rig_posti = posti;
    return 1;
}

static void griglia_annulla_modifica(Griglia *G);

/* An empty row at `at` (0..nrig). */
static int griglia_inserisci(Griglia *G, unsigned int at)
{
    char **v;

    if (at > G->nrig || !griglia_rig_posto(G, G->nrig + 1)) return 0;
    v = (char **)calloc(G->col_posti ? G->col_posti : 1, sizeof(char *));
    if (!v) return 0;
    if (G->editor) griglia_annulla_modifica(G);
    memmove(&G->riga[at + 1], &G->riga[at], (G->nrig - at) * sizeof(char **));
    memmove(&G->tag[at + 1], &G->tag[at], (G->nrig - at) * sizeof(unsigned long));
    G->riga[at] = v;
    G->tag[at] = 0;
    G->nrig++;
    return 1;
}

static void griglia_togli(Griglia *G, unsigned int at)
{
    unsigned int c;

    if (at >= G->nrig) return;
    if (G->editor) griglia_annulla_modifica(G);
    for (c = 0; c < G->ncol; c++) free(G->riga[at][c]);
    free(G->riga[at]);
    memmove(&G->riga[at], &G->riga[at + 1], (G->nrig - at - 1) * sizeof(char **));
    memmove(&G->tag[at], &G->tag[at + 1], (G->nrig - at - 1) * sizeof(unsigned long));
    G->nrig--;
    if (G->cr >= G->nrig) G->cr = G->nrig ? G->nrig - 1 : 0;
}

static int griglia_metti(Griglia *G, unsigned int r, unsigned int c, const char *s)
{
    char *n = 0;

    if (s && *s) {
        size_t l = strlen(s);

        n = (char *)malloc(l + 1);
        if (!n) return 0;
        memcpy(n, s, l + 1);
    }
    free(G->riga[r][c]);
    G->riga[r][c] = n;
    return 1;
}

static const char *griglia_cella(const Griglia *G, unsigned int r, unsigned int c)
{
    const char *s = (r < G->nrig && c < G->ncol) ? G->riga[r][c] : 0;
    return s ? s : "";
}

/* -----------------------------------------------------------------------------
 * Types: the text a column takes, normalised. malloc'd, 0 = not for this
 * column (or no memory).
 * --------------------------------------------------------------------------- */
static char *gr_copia(const char *s, size_t l)
{
    char *n = (char *)malloc(l + 1);

    if (!n) return 0;
    memcpy(n, s, l);
    n[l] = '\0';
    return n;
}

static int gr_bisestile(int a) { return (a % 4 == 0 && a % 100 != 0) || a % 400 == 0; }

static int gr_numero(const char **p, int cifre_max, int *v)
{
    int n = 0, k = 0;

    while (**p >= '0' && **p <= '9' && k < cifre_max) { n = n * 10 + (**p - '0'); (*p)++; k++; }
    *v = n;
    return k;
}

static char *griglia_norma(int tipo, const char *in)
{
    const char *a = in ? in : "", *b;
    size_t      l;

    if (tipo == EX_GRID_TEXT) return gr_copia(a, strlen(a));

    while (*a == ' ' || *a == '\t') a++;
    b = a + strlen(a);
    while (b > a && (b[-1] == ' ' || b[-1] == '\t')) b--;
    l = (size_t)(b - a);
    if (l == 0) return gr_copia("", 0);         /* empty: a NULL in a database */

    if (tipo == EX_GRID_INT) {
        char *t = gr_copia(a, l), *fine, out[32];
        long  v;

        if (!t) return 0;
        v = strtol(t, &fine, 10);
        if (*fine || fine == t) { free(t); return 0; }
        free(t);
        snprintf(out, sizeof(out), "%ld", v);
        return gr_copia(out, strlen(out));
    }
    if (tipo == EX_GRID_DOUBLE) {
        char  *t = gr_copia(a, l), *fine;
        size_t i;

        if (!t) return 0;
        for (i = 0; i < l; i++) if (t[i] == ',') t[i] = '.';  /* 3,5 is 3.5 here */
        (void)strtod(t, &fine);
        if (*fine || fine == t) { free(t); return 0; }
        return t;
    }
    if (tipo == EX_GRID_DATE) {
        /* YYYY-MM-DD, or D/M/YYYY and D.M.YYYY as typed in Italy */
        const char *p = a;
        int  x, y, z, g, m, an;
        char out[16];

        if (gr_numero(&p, 4, &x) == 4 && *p == '-') {
            p++;
            if (!gr_numero(&p, 2, &y) || *p != '-') return 0;
            p++;
            if (!gr_numero(&p, 2, &z)) return 0;
            an = x; m = y; g = z;
        } else {
            char sep;

            p = a;
            if (!gr_numero(&p, 2, &x)) return 0;
            sep = *p;
            if (sep != '/' && sep != '.' && sep != '-') return 0;
            p++;
            if (!gr_numero(&p, 2, &y) || *p != sep) return 0;
            p++;
            if (gr_numero(&p, 4, &z) != 4) return 0;
            g = x; m = y; an = z;
        }
        if (p != b) return 0;
        {
            static const int giorni[12] = { 31,28,31,30,31,30,31,31,30,31,30,31 };
            int max;

            if (m < 1 || m > 12 || an < 1) return 0;
            max = giorni[m - 1] + (m == 2 && gr_bisestile(an));
            if (g < 1 || g > max) return 0;
        }
        snprintf(out, sizeof(out), "%04d-%02d-%02d", an, m, g);
        return gr_copia(out, strlen(out));
    }
    if (tipo == EX_GRID_BOOL) {
        static const char *si[] = { "1", "si", "s", "yes", "y", "true", "vero", "x", 0 };
        static const char *no[] = { "0", "no", "n", "false", "falso", 0 };
        char t[8];
        int  i;

        if (l >= sizeof(t)) return 0;
        for (i = 0; i < (int)l; i++) t[i] = (char)((a[i] >= 'A' && a[i] <= 'Z') ? a[i] + 32 : a[i]);
        t[l] = '\0';
        for (i = 0; si[i]; i++) if (!strcmp(t, si[i])) return gr_copia("1", 1);
        for (i = 0; no[i]; i++) if (!strcmp(t, no[i])) return gr_copia("0", 1);
        return 0;
    }
    return 0;
}

static void griglia_lettere(unsigned int c, char *out)  /* out: 16 bytes */
{
    char t[16];
    int  n = 0, i;

    c++;
    while (c && n < 15) { c--; t[n++] = (char)('A' + c % 26u); c /= 26u; }
    for (i = 0; i < n; i++) out[i] = t[n - 1 - i];
    out[n] = '\0';
}

/* -----------------------------------------------------------------------------
 * Geometry
 * --------------------------------------------------------------------------- */
static void griglia_geo(const Oggetto *o, const Griglia *G, GrGeo *g)
{
    unsigned int n = G->nrig, cifre = 1;

    while (n >= 10) { n /= 10; cifre++; }
    if (cifre < 2) cifre = 2;
    g->nome_h   = G->nome ? GR_NOME_H : 0;
    g->intest_h = G->intest ? GR_INTEST_H : 0;
    g->num_w    = G->numeri ? (int)cifre * 8 + 10 : 0;
    g->dx = 1 + g->num_w;
    g->dy = g->nome_h + 1 + g->intest_h;
    g->dw = o->w - g->dx - 1 - AREA_BARRA;
    g->dh = o->h - g->dy - 1 - AREA_BARRA;
    if (g->dw < 0) g->dw = 0;
    if (g->dh < 0) g->dh = 0;
    g->vis = (unsigned int)(g->dh / GR_RIGA_H);
    if (g->vis == 0) g->vis = 1;
}

/* How far the view can go (vertical, horizontal) and how many columns show. */
static void griglia_massimi(const Griglia *G, const GrGeo *g, unsigned int *mv,
                            unsigned int *mh, unsigned int *ph)
{
    unsigned int k;
    int          acc = 0;

    *mv = G->nrig > g->vis ? G->nrig - g->vis : 0;
    k = G->ncol;
    while (k > 0 && acc + G->col[k - 1].larg <= g->dw) { acc += G->col[k - 1].larg; k--; }
    *mh = (k == G->ncol && G->ncol) ? G->ncol - 1 : k;
    acc = 0;
    *ph = 0;
    for (k = G->sx; k < G->ncol && acc + G->col[k].larg <= g->dw; k++) {
        acc += G->col[k].larg;
        (*ph)++;
    }
    if (*ph == 0) *ph = 1;
}

static void griglia_limiti(const Oggetto *o, Griglia *G)
{
    GrGeo        g;
    unsigned int mv, mh, ph;

    griglia_geo(o, G, &g);
    griglia_massimi(G, &g, &mv, &mh, &ph);
    if (G->primo > mv) G->primo = mv;
    if (G->sx > mh) G->sx = mh;
    if (G->nrig && G->cr >= G->nrig) G->cr = G->nrig - 1;
    if (G->ncol && G->cc >= G->ncol) G->cc = G->ncol - 1;
}

/* The view follows the cursor. */
static void griglia_segui(const Oggetto *o, Griglia *G)
{
    GrGeo g;

    griglia_limiti(o, G);
    griglia_geo(o, G, &g);
    if (G->cr < G->primo) G->primo = G->cr;
    if (G->cr >= G->primo + g.vis) G->primo = G->cr - g.vis + 1;
    if (G->cc < G->sx) G->sx = G->cc;
    for (;;) {
        unsigned int k;
        int          acc = 0;

        for (k = G->sx; k <= G->cc && k < G->ncol; k++) acc += G->col[k].larg;
        if (acc <= g.dw || G->sx >= G->cc) break;
        G->sx++;
    }
}

/* -----------------------------------------------------------------------------
 * Drawing
 * --------------------------------------------------------------------------- */
typedef struct { int on, x1, y1, x2, y2; } GrClip;

static void gr_clip_salva(GrClip *c)
{
    c->on = g_clip; c->x1 = g_clip_x1; c->y1 = g_clip_y1; c->x2 = g_clip_x2; c->y2 = g_clip_y2;
}

static void gr_clip_rimetti(const GrClip *c)
{
    g_clip = c->on; g_clip_x1 = c->x1; g_clip_y1 = c->y1; g_clip_x2 = c->x2; g_clip_y2 = c->y2;
}

/* A text in a box: 0 left, 1 centre, 2 right; cut at the box. */
static void gr_testo(ExWindow f, int x, int y, int w, int h, const char *s,
                     unsigned int col, int dove)
{
    GrClip prima;
    int    tx = x + 3, l;

    if (!s || !*s || w <= 0) return;
    gr_clip_salva(&prima);
    clip_stringi(x, y, w, h);
    l = larg(s);
    if (dove == 1 && l < w)      tx = x + (w - l) / 2;
    else if (dove == 2 && l < w - 6) tx = x + w - 3 - l;
    ex_draw_text(f, tx, y + (h - 16) / 2, s, col);
    gr_clip_rimetti(&prima);
}

static void gr_spunta(ExWindow f, int x, int y, int on)
{
    int i;

    ex_fill_rect(f, x, y, 12, 12, TC.campo);
    ex_draw_rect(f, x, y, 12, 12, TC.bordo);
    if (!on) return;
    for (i = 0; i < 3; i++) ex_fill_rect(f, x + 2 + i, y + 5 + i, 2, 2, TC.accento);
    for (i = 0; i < 5; i++) ex_fill_rect(f, x + 5 + i, y + 6 - i, 2, 2, TC.accento);
}

static void griglia_disegna(Oggetto *o, int x, int y)
{
    Griglia     *G = griglia_di(o);
    Oggetto     *r = radice(o->padre);
    GrGeo        g;
    GrClip       prima;
    unsigned int k, c, mv, mh, ph;
    unsigned int linea;
    int          fuoco, ty, th, cx, fine;

    if (!G) { ex_fill_rect(o->padre, x, y, o->w, o->h, TC.campo); return; }
    griglia_limiti(o, G);
    griglia_geo(o, G, &g);
    fuoco = r && (r->fuoco == (ExWindow)(o->maniglia) || (G->editor && r->fuoco == G->editor));
    linea = ext_mescola(TC.campo, TC.bordo, 110);
    gr_clip_salva(&prima);

    /* the name, above the table */
    if (g.nome_h) {
        ex_fill_rect(o->padre, x, y, o->w, g.nome_h, TC.fondo);
        gr_testo(o->padre, x - 3, y, o->w, g.nome_h - 2, o->titolo, TC.testo, 0);
    }
    ty = y + g.nome_h;
    th = o->h - g.nome_h;
    ex_fill_rect(o->padre, x, ty, o->w, th, TC.campo);
    ex_draw_sunken(o->padre, x, ty, o->w, th);
    fine = x + g.dx + g.dw;

    /* the corner and the column headers */
    if (g.num_w && g.intest_h) tasto_tema(o->padre, x + 1, ty + 1, g.num_w, g.intest_h, 0);
    if (g.intest_h) {
        clip_stringi(x + g.dx, ty + 1, g.dw, g.intest_h);
        cx = x + g.dx;
        for (c = G->sx; c < G->ncol && cx < fine; c++) {
            char        let[16];
            const char *t = G->col[c].titolo;
            int         lw = G->col[c].larg;

            if (!t) { griglia_lettere(c, let); t = let; }
            tasto_tema(o->padre, cx, ty + 1, lw, g.intest_h, 0);
            if (c == G->cc && G->nrig)
                ex_fill_rect(o->padre, cx + 1, ty + g.intest_h - 2, lw - 2, 2, TC.accento);
            gr_testo(o->padre, cx, ty + 1, lw, g.intest_h, t, TC.testo, 1);
            cx += lw;
        }
        gr_clip_rimetti(&prima);
    }

    /* the row numbers */
    if (g.num_w) {
        clip_stringi(x + 1, y + g.dy, g.num_w, g.dh);
        for (k = 0; k <= g.vis && G->primo + k < G->nrig; k++) {
            char num[16];
            int  ry = y + g.dy + (int)k * GR_RIGA_H;

            tasto_tema(o->padre, x + 1, ry, g.num_w, GR_RIGA_H, 0);
            if (G->primo + k == G->cr && G->ncol)
                ex_fill_rect(o->padre, x + g.num_w - 1, ry + 1, 2, GR_RIGA_H - 2, TC.accento);
            snprintf(num, sizeof(num), "%u", G->primo + k + 1);
            gr_testo(o->padre, x + 1, ry, g.num_w - 2, GR_RIGA_H, num, TC.testo, 2);
        }
        gr_clip_rimetti(&prima);
    }

    /* the cells */
    clip_stringi(x + g.dx, y + g.dy, g.dw, g.dh);
    for (k = 0; k <= g.vis && G->primo + k < G->nrig; k++) {
        unsigned int rr = G->primo + k;
        int          ry = y + g.dy + (int)k * GR_RIGA_H;

        cx = x + g.dx;
        for (c = G->sx; c < G->ncol && cx < fine; c++) {
            int         lw = G->col[c].larg;
            int         tipo = G->col[c].tipo;
            const char *s = G->riga[rr][c];

            if (G->col[c].sola)
                ex_fill_rect(o->padre, cx, ry, lw, GR_RIGA_H, ext_mescola(TC.campo, TC.fondo, 128));
            ex_fill_rect(o->padre, cx + lw - 1, ry, 1, GR_RIGA_H, linea);
            ex_fill_rect(o->padre, cx, ry + GR_RIGA_H - 1, lw, 1, linea);
            if (tipo == EX_GRID_BOOL)
                gr_spunta(o->padre, cx + (lw - 12) / 2, ry + 3, s && s[0] == '1');
            else if (s)
                gr_testo(o->padre, cx, ry, lw - 1, GR_RIGA_H - 1, s, TC.campo_testo,
                         (tipo == EX_GRID_INT || tipo == EX_GRID_DOUBLE) ? 2 : 0);
            cx += lw;
        }
    }

    /* the cursor: a thick frame around its cell */
    if (G->nrig && G->ncol && G->cc >= G->sx && G->cr >= G->primo && G->cr <= G->primo + g.vis) {
        unsigned int col = fuoco ? TC.accento : ext_mescola(TC.campo, TC.accento, 150);
        int          ry = y + g.dy + (int)(G->cr - G->primo) * GR_RIGA_H;

        cx = x + g.dx;
        for (c = G->sx; c < G->cc; c++) cx += G->col[c].larg;
        ex_draw_rect(o->padre, cx - 1, ry - 1, G->col[G->cc].larg + 1, GR_RIGA_H + 1, col);
        ex_draw_rect(o->padre, cx, ry, G->col[G->cc].larg - 1, GR_RIGA_H - 1, col);
    }
    gr_clip_rimetti(&prima);

    if (fuoco) ex_draw_rect(o->padre, x + 1, ty + 1, o->w - 2, th - 2, TC.accento);

    griglia_massimi(G, &g, &mv, &mh, &ph);
    barra_disegna(o->padre, x + o->w - AREA_BARRA - 1, ty + 1, th - AREA_BARRA - 2,
                  AREA_BARRA, 0, mv, g.vis, G->primo);
    barra_disegna(o->padre, x + 1, y + o->h - AREA_BARRA - 1, o->w - AREA_BARRA - 2,
                  AREA_BARRA, 1, mh, ph, G->sx);
    ex_fill_rect(o->padre, x + o->w - AREA_BARRA - 1, y + o->h - AREA_BARRA - 1,
                 AREA_BARRA, AREA_BARRA, TC.fondo);
}

/* -----------------------------------------------------------------------------
 * Changes made by the user, and the editor
 * --------------------------------------------------------------------------- */

/* 1 changed (or the same), 0 refused by the program's check, -1 not for the
 * column's type. The program hears EX_GRID_CHANGED. */
static int griglia_cambia(Oggetto *o, Griglia *G, unsigned int r, unsigned int c,
                          const char *testo)
{
    char *n;
    int   ok;

    if (r >= G->nrig || c >= G->ncol) return 0;
    n = griglia_norma(G->col[c].tipo, testo);
    if (!n) return -1;
    if (!strcmp(n, griglia_cella(G, r, c))) { free(n); return 1; }
    if (G->controllo && G->controllo((ExWindow)(o->maniglia), r, c, n) != 0) {
        free(n);
        return 0;
    }
    /* the check may have changed the grid */
    G = griglia_di(o);
    if (!G || r >= G->nrig || c >= G->ncol) { free(n); return 0; }
    ok = griglia_metti(G, r, c, n);
    free(n);
    if (ok) manda_comando((ExWindow)(o->maniglia), o->id, EX_GRID_CHANGED);
    return 1;
}

static void griglia_annulla_modifica(Griglia *G)
{
    ExWindow e = G->editor;

    G->editor = 0;
    if (e) ex_destroy(e);
}

/* The editor goes away; the text goes into the cell unless `annulla`.
 * 0 = the text is not for this column: the editor stays, its text chosen. */
static int griglia_conferma(Oggetto *o, Griglia *G, int annulla)
{
    Oggetto *eo = ogg(G->editor);

    if (!G->editor) return 1;
    if (!annulla && eo) {
        char *t = gr_copia(eo->titolo, strlen(eo->titolo));
        int   esito;

        if (!t) return 0;
        esito = griglia_cambia(o, G, G->er, G->ec, t);
        free(t);
        G = griglia_di(o);
        if (!G) return 1;
        eo = ogg(G->editor);
        if (esito < 0 && eo) {
            eo->ancora = 0;
            eo->cursore = (unsigned int)strlen(eo->titolo);
            eo->c_sel = eo->cursore > 0;
            return 0;
        }
    }
    griglia_annulla_modifica(G);
    {
        Oggetto *rr = radice((ExWindow)(o->maniglia));

        if (rr) rr->fuoco = (ExWindow)(o->maniglia);
    }
    return 1;
}

/* A cell's box, relative to the control. */
static void griglia_rett(const Oggetto *o, const Griglia *G, unsigned int r, unsigned int c,
                         int *cx, int *cy, int *cw)
{
    GrGeo        g;
    unsigned int k;

    griglia_geo(o, G, &g);
    *cx = g.dx;
    for (k = G->sx; k < c && k < G->ncol; k++) *cx += G->col[k].larg;
    *cy = g.dy + (int)(r - G->primo) * GR_RIGA_H;
    *cw = G->col[c].larg;
    if (*cx + *cw > g.dx + g.dw) *cw = g.dx + g.dw - *cx;
}

static void griglia_edita(Oggetto *o, Griglia *G, const char *inizio)
{
    int      cx, cy, cw;
    ExWindow e;
    Oggetto *eo;
    char    *testo;

    if (!G->nrig || !G->ncol || G->col[G->cc].sola || G->col[G->cc].tipo == EX_GRID_BOOL) return;
    if (G->editor) griglia_annulla_modifica(G);
    griglia_segui(o, G);
    griglia_rett(o, G, G->cr, G->cc, &cx, &cy, &cw);
    if (cw < 8) return;
    /* the cell's text is copied first: ex_create may move nothing, but the
     * row array is the program's to change from here on */
    testo = gr_copia(inizio ? inizio : griglia_cella(G, G->cr, G->cc),
                     strlen(inizio ? inizio : griglia_cella(G, G->cr, G->cc)));
    if (!testo) return;
    e = ex_create("textbox", testo, 0, cx - 1, cy - 1, cw + 1, GR_RIGA_H + 1,
                  (ExWindow)(o->maniglia), 0, 0);
    free(testo);
    if (!e) return;
    G = griglia_di(o);
    if (!G) { ex_destroy(e); return; }
    G->editor = e;
    G->er = G->cr;
    G->ec = G->cc;
    fuoco_metti((ExWindow)(o->maniglia), e);
    eo = ogg(e);
    if (eo) { eo->c_sel = 0; eo->cursore = (unsigned int)strlen(eo->titolo); }
}

static void griglia_scatta(Oggetto *o, Griglia *G)   /* a check box cell */
{
    const char *s = griglia_cella(G, G->cr, G->cc);

    if (G->col[G->cc].sola) return;
    (void)griglia_cambia(o, G, G->cr, G->cc, s[0] == '1' ? "0" : "1");
}

/* Ctrl+V: rows by line, cells by tab, from the cursor - what a spreadsheet
 * copies. Rows are added when the text is longer than the grid; a value that
 * is not for its column is skipped. */
static void griglia_incolla(Oggetto *o, Griglia *G)
{
    unsigned int n = 0, r0 = G->cr, c0 = G->cc, r, c;
    char        *t = ex_clipboard_take(&n), *p, *riga;

    if (!t) return;
    p = t;
    r = r0;
    while (*p) {
        char *fine = p;

        while (*fine && *fine != '\n') fine++;
        if (*fine) *fine++ = '\0';
        if (fine > p && fine[-1] == '\r') fine[-1] = '\0';
        riga = p;
        if (!*fine && !*riga) break;            /* the last newline */
        G = griglia_di(o);
        if (!G) break;
        if (r >= G->nrig && !griglia_inserisci(G, G->nrig)) break;
        c = c0;
        for (;;) {
            char *tab = riga;
            int   ultimo;

            while (*tab && *tab != '\t') tab++;
            ultimo = (*tab == '\0');
            *tab = '\0';
            if (r == r0 && c == c0) {
                size_t l = strlen(riga);
                if (l && riga[l - 1] == '\r') riga[l - 1] = '\0';
            }
            G = griglia_di(o);
            if (!G) break;
            if (c < G->ncol && !G->col[c].sola) (void)griglia_cambia(o, G, r, c, riga);
            c++;
            if (ultimo) break;
            riga = tab + 1;
        }
        r++;
        p = fine;
    }
    free(t);
}

/* -----------------------------------------------------------------------------
 * Keys
 * --------------------------------------------------------------------------- */
static int griglia_tasto(Oggetto *o, unsigned int k)
{
    Griglia     *G = griglia_di(o);
    unsigned int c = k & KBD_KEY_MASK, pr, pc;
    GrGeo        g;

    if (!G || (k & KBD_MOD_ALT)) return 0;
    if (!G->nrig || !G->ncol) return 0;
    griglia_geo(o, G, &g);
    pr = G->cr;
    pc = G->cc;

    if (k & KBD_MOD_CTRL) {
        unsigned int l = c < 128 ? (c | 0x20) : c;

        if (c == KBD_K_HOME)     { G->cr = 0; G->cc = 0; }
        else if (c == KBD_K_END) { G->cr = G->nrig - 1; G->cc = G->ncol - 1; }
        else if (l == 'c' || l == 'x') {
            const char *s = griglia_cella(G, G->cr, G->cc);

            (void)ex_clipboard_set(s, (unsigned int)strlen(s));
            if (l == 'x' && !G->col[G->cc].sola) (void)griglia_cambia(o, G, G->cr, G->cc, "");
            return 1;
        } else if (l == 'v') {
            griglia_incolla(o, G);
            return 1;
        } else return 0;
    } else switch (c) {
    case KBD_K_UP:    if (G->cr > 0) G->cr--;                break;
    case KBD_K_DOWN:  if (G->cr + 1 < G->nrig) G->cr++;      break;
    case KBD_K_LEFT:  if (G->cc > 0) G->cc--;                break;
    case KBD_K_RIGHT: if (G->cc + 1 < G->ncol) G->cc++;      break;
    case KBD_K_HOME:  G->cc = 0;                             break;
    case KBD_K_END:   G->cc = G->ncol - 1;                   break;
    case KBD_K_PGUP:  G->cr = G->cr > g.vis ? G->cr - g.vis : 0; break;
    case KBD_K_PGDN:
        G->cr += g.vis;
        if (G->cr >= G->nrig) G->cr = G->nrig - 1;
        break;
    case '\t':
        if (k & KBD_MOD_SHIFT) {
            if (G->cc > 0) G->cc--;
            else if (G->cr > 0) { G->cr--; G->cc = G->ncol - 1; }
        } else {
            if (G->cc + 1 < G->ncol) G->cc++;
            else if (G->cr + 1 < G->nrig) { G->cr++; G->cc = 0; }
        }
        break;
    case '\n': case '\r': case KBD_K_F(2):
        if (G->col[G->cc].tipo == EX_GRID_BOOL) griglia_scatta(o, G);
        else griglia_edita(o, G, 0);
        return 1;
    case KBD_K_DEL:
        if (!G->col[G->cc].sola) (void)griglia_cambia(o, G, G->cr, G->cc, "");
        return 1;
    case 27:
        return 0;
    default: {
        char         u[5];
        unsigned int n = tasto_utf8(c, u);

        if (n == 0) return 0;
        u[n] = '\0';
        if (G->col[G->cc].tipo == EX_GRID_BOOL) {
            if (c == ' ') griglia_scatta(o, G);
            return 1;
        }
        if (!G->col[G->cc].sola) griglia_edita(o, G, u);  /* typing replaces */
        return 1;
    }
    }
    G = griglia_di(o);
    if (G && (G->cr != pr || G->cc != pc)) {
        griglia_segui(o, G);
        manda_comando((ExWindow)(o->maniglia), o->id, EX_GRID_SELECT);
    }
    return 1;
}

/* A key for the cell editor: Enter, Tab, the vertical arrows end the edit and
 * move, Esc throws it away; the rest is the text box's. */
static int griglia_tasto_editore(Oggetto *eo, Griglia *G, unsigned int k)
{
    Oggetto     *o = ogg(G->ogg);
    unsigned int c = k & KBD_KEY_MASK;

    if (!o) return 0;
    if (c == 27) { (void)griglia_conferma(o, G, 1); return 1; }
    if (c == '\n' || c == '\r' || c == '\t' || c == KBD_K_UP || c == KBD_K_DOWN) {
        if (!griglia_conferma(o, G, 0)) return 1;
        if (c == '\n' || c == '\r') c = KBD_K_DOWN;
        return griglia_tasto(o, (k & ~KBD_KEY_MASK & ~KBD_MOD_CTRL) | c) || 1;
    }
    return casella_tasto(eo, k);
}

/* For tasto_al_fuoco: is this text box a grid's cell editor, and its keys. */
static int griglia_e_editore(const Oggetto *o) { return griglia_dell_editore(o) != 0; }

static int griglia_tasto_ed(Oggetto *eo, unsigned int k)
{
    Griglia *G = griglia_dell_editore(eo);
    return G ? griglia_tasto_editore(eo, G, k) : 0;
}

/* -----------------------------------------------------------------------------
 * The mouse
 * --------------------------------------------------------------------------- */

/* Where a point falls: 0 nothing, 1 a cell, 2 a column header, 3 a row
 * number, 4 a header edge (resize), 5 a scroll bar. */
static int griglia_dove(Oggetto *o, const Griglia *G, int px, int py,
                        unsigned int *rr, unsigned int *cc)
{
    int          ox, oy, lx, ly, cx;
    unsigned int c;
    int          col = -1;
    GrGeo        g;

    origine(o, &ox, &oy);
    lx = px - (ox + o->x);
    ly = py - (oy + o->y);
    griglia_geo(o, G, &g);
    if (ly < g.nome_h) return 0;
    if (lx >= o->w - AREA_BARRA - 1 || ly >= o->h - AREA_BARRA - 1) return 5;
    if (lx >= g.dx) {
        cx = g.dx;
        for (c = G->sx; c < G->ncol && cx <= g.dx + g.dw; c++) {
            int lw = G->col[c].larg;

            if (ly < g.dy && lx >= cx + lw - GR_PRESA && lx < cx + lw + GR_PRESA) {
                *cc = c;
                return 4;
            }
            if (lx < cx + lw) { col = (int)c; break; }
            cx += lw;
        }
    }
    if (ly < g.dy) {
        if (col < 0) return 0;
        *cc = (unsigned int)col;
        return 2;
    }
    *rr = G->primo + (unsigned int)((ly - g.dy) / GR_RIGA_H);
    if (*rr >= G->nrig) return 0;
    if (lx < g.dx) return 3;
    if (col < 0) return 0;
    *cc = (unsigned int)col;
    return 1;
}

/* (exwin.so 0.036, voce 142) The left-right arrow on each header edge that
 * griglia_dove takes for a width drag, told to the server as zones. */
static void griglia_zone(Oggetto *o, WinPuntZona *z, unsigned int *n)
{
    Griglia     *G = griglia_di(o);
    GrGeo        g;
    int          ox, oy, x0, y0, cx;
    unsigned int c;

    if (!G || !G->intest) return;
    griglia_geo(o, G, &g);
    origine(o, &ox, &oy);
    x0 = ox + o->x;
    y0 = oy + o->y;
    cx = g.dx;
    for (c = G->sx; c < G->ncol && cx <= g.dx + g.dw; c++) {
        cx += G->col[c].larg;
        zona_metti(z, n, x0 + cx - GR_PRESA, y0 + g.nome_h, 2 * GR_PRESA, g.dy - g.nome_h,
                   WIN_PUNT_OE, x0, y0, o->w - AREA_BARRA - 1, o->h);
    }
}

static void griglia_barra_clic(Oggetto *o, Griglia *G, int px, int py)
{
    int           ox, oy, lx, ly, pos, lun, gola, cp, cl, vert;
    unsigned int  mv, mh, ph, massimo, pagina, *val;
    GrGeo         g;

    origine(o, &ox, &oy);
    lx = px - (ox + o->x);
    ly = py - (oy + o->y);
    griglia_geo(o, G, &g);
    griglia_massimi(G, &g, &mv, &mh, &ph);
    vert = (lx >= o->w - AREA_BARRA - 1 && ly < o->h - AREA_BARRA - 1);
    if (!vert && !(ly >= o->h - AREA_BARRA - 1 && lx < o->w - AREA_BARRA - 1)) return;
    if (vert) { pos = ly - g.nome_h - 1; lun = o->h - g.nome_h - AREA_BARRA - 2; massimo = mv; pagina = g.vis; val = &G->primo; }
    else      { pos = lx - 1; lun = o->w - AREA_BARRA - 2; massimo = mh; pagina = ph; val = &G->sx; }
    barra_geo(lun, AREA_BARRA, massimo, pagina, *val, &gola, &cp, &cl);
    if (pos < AREA_BARRA)                  *val = *val > 0 ? *val - 1 : 0;
    else if (pos >= lun - AREA_BARRA)      *val += 1;
    else if (pos < AREA_BARRA + cp)        *val = *val > pagina ? *val - pagina : 0;
    else if (pos >= AREA_BARRA + cp + cl)  *val += pagina;
    else { g_gr_barra = vert ? 1 : 2; g_gr_presa = pos - AREA_BARRA - cp; }
    if (*val > massimo) *val = massimo;
}

static int griglia_barra_trascina(Oggetto *o, Griglia *G, int px, int py)
{
    int          ox, oy, pos, lun, gola, cp, cl, libero, nuovo;
    unsigned int mv, mh, ph, massimo, pagina, *val, prima;
    GrGeo        g;

    origine(o, &ox, &oy);
    griglia_geo(o, G, &g);
    griglia_massimi(G, &g, &mv, &mh, &ph);
    if (g_gr_barra == 1) { pos = py - (oy + o->y) - g.nome_h - 1; lun = o->h - g.nome_h - AREA_BARRA - 2; massimo = mv; pagina = g.vis; val = &G->primo; }
    else                 { pos = px - (ox + o->x) - 1; lun = o->w - AREA_BARRA - 2; massimo = mh; pagina = ph; val = &G->sx; }
    prima = *val;
    barra_geo(lun, AREA_BARRA, massimo, pagina, *val, &gola, &cp, &cl);
    libero = gola - cl;
    if (libero <= 0 || massimo == 0) { *val = 0; return prima != 0; }
    nuovo = pos - AREA_BARRA - g_gr_presa;
    if (nuovo < 0) nuovo = 0;
    if (nuovo > libero) nuovo = libero;
    *val = (unsigned int)((long)nuovo * (long)massimo / libero);
    return *val != prima;
}

/* A press on the grid: the event for EXM_COMMAND, 0 = none. */
static long griglia_giu(Oggetto *o, int px, int py, int doppio)
{
    Griglia     *G = griglia_di(o);
    unsigned int r = 0, c = 0, pr, pc;
    int          dove;

    if (!G) return 0;
    if (G->editor) {
        Oggetto *eo = ogg(G->editor);
        int      ox, oy;

        if (eo) {
            origine(eo, &ox, &oy);
            if (px >= ox + eo->x && px < ox + eo->x + eo->w &&
                py >= oy + eo->y && py < oy + eo->y + eo->h) {
                fuoco_metti((ExWindow)(o->maniglia), G->editor);
                casella_clic(eo, px, ox + eo->x + 3);
                return 0;
            }
        }
        if (!griglia_conferma(o, G, 0)) (void)griglia_conferma(o, G, 1);
        G = griglia_di(o);
        if (!G) return 0;
    }
    pr = G->cr;
    pc = G->cc;
    dove = griglia_dove(o, G, px, py, &r, &c);
    switch (dove) {
    case 5:
        griglia_barra_clic(o, G, px, py);
        return 0;
    case 4:
        g_gr_bordo = (int)c + 1;
        g_gr_bordo_x = px;
        g_gr_bordo_l = G->col[c].larg;
        return 0;
    case 2:
        G->cc = c;
        griglia_segui(o, G);
        return EX_GRID_HEADER;
    case 3:
        G->cr = r;
        griglia_segui(o, G);
        return G->cr != pr ? EX_GRID_SELECT : 0;
    case 1: {
        int cx, cy, cw, ox, oy;

        G->cr = r;
        G->cc = c;
        griglia_segui(o, G);
        if (G->col[c].tipo == EX_GRID_BOOL && !G->col[c].sola) {
            /* a click on the box itself flips it */
            griglia_rett(o, G, r, c, &cx, &cy, &cw);
            origine(o, &ox, &oy);
            cx += ox + o->x + (G->col[c].larg - 12) / 2;
            cy += oy + o->y + 3;
            if (px >= cx - 2 && px < cx + 14 && py >= cy - 2 && py < cy + 14) {
                griglia_scatta(o, G);
                G = griglia_di(o);
                if (!G) return 0;
            }
        } else if (doppio) {
            griglia_edita(o, G, 0);
        }
        return (G->cr != pr || G->cc != pc) ? EX_GRID_SELECT : 0;
    }
    }
    return 0;
}

/* The pointer moves with the button down. 1 = something to redraw. */
static int griglia_trascina(Oggetto *o, int px, int py)
{
    Griglia *G = griglia_di(o);

    if (!G) return 0;
    if (g_gr_bordo > 0 && (unsigned int)g_gr_bordo <= G->ncol) {
        int l = g_gr_bordo_l + (px - g_gr_bordo_x);

        if (l < GR_COL_MIN) l = GR_COL_MIN;
        if (l == G->col[g_gr_bordo - 1].larg) return 0;
        G->col[g_gr_bordo - 1].larg = l;
        if (G->editor) griglia_annulla_modifica(G);
        return 1;
    }
    if (g_gr_barra) return griglia_barra_trascina(o, G, px, py);
    return 0;
}

static void griglia_su(void) { g_gr_bordo = 0; g_gr_barra = 0; }

/* A press somewhere else in window `f`: an open editor ends there. A value
 * wrong for its column is thrown away rather than holding the user. */
static void griglia_altrove(ExWindow f, ExWindow c)
{
    unsigned int i;
    Oggetto     *r = radice(f);

    for (i = 0; i < g_griglia_posti; i++) {
        Griglia *G = g_griglia[i];
        Oggetto *o;

        if (!G->usato || !G->editor || c == G->ogg || c == G->editor) continue;
        o = ogg(G->ogg);
        if (!o || radice(G->ogg) != r) continue;
        if (!griglia_conferma(o, G, 0)) (void)griglia_conferma(o, G, 1);
    }
}

/* The wheel over the grid: rows. */
static int griglia_rotella(Oggetto *o, int passo)
{
    Griglia *G = griglia_di(o);
    GrGeo    g;

    if (!G) return 0;
    griglia_geo(o, G, &g);
    if (G->editor) griglia_annulla_modifica(G);
    return rotella_sposta(&G->primo, passo, G->nrig, g.vis);
}

/* A right click chooses the cell under the pointer first, like a list. */
static void griglia_destro(Oggetto *o, int px, int py)
{
    Griglia     *G = griglia_di(o);
    unsigned int r = 0, c = 0;

    if (!G) return;
    if (G->editor && !griglia_conferma(o, G, 0)) (void)griglia_conferma(o, G, 1);
    G = griglia_di(o);
    if (G && griglia_dove(o, G, px, py, &r, &c) == 1) { G->cr = r; G->cc = c; }
}

/* =============================================================================
 * The API (exwin.h)
 * ============================================================================= */
static Griglia *gr_api(ExWindow g, Oggetto **o)
{
    *o = ogg(g);
    return griglia_di(*o);
}

int ex_grid_set_cols(ExWindow g, unsigned int n)
{
    Oggetto     *o;
    Griglia     *G = gr_api(g, &o);
    unsigned int r, c;

    if (!G) return -1;
    if (!griglia_col_posto(G, n)) return -1;
    if (G->editor && G->ec >= n) griglia_annulla_modifica(G);
    for (c = n; c < G->ncol; c++) {             /* fewer: what goes is freed */
        for (r = 0; r < G->nrig; r++) { free(G->riga[r][c]); G->riga[r][c] = 0; }
        free(G->col[c].titolo);
        memset(&G->col[c], 0, sizeof(GrCol));
    }
    for (c = G->ncol; c < n; c++) {
        memset(&G->col[c], 0, sizeof(GrCol));
        G->col[c].tipo = EX_GRID_TEXT;
        G->col[c].larg = GR_COL_LARG;
    }
    G->ncol = n;
    griglia_limiti(o, G);
    return 0;
}

unsigned int ex_grid_cols(ExWindow g)
{
    Oggetto *o;
    Griglia *G = gr_api(g, &o);
    return G ? G->ncol : 0;
}

int ex_grid_set_col(ExWindow g, unsigned int col, const char *title, int type, int width)
{
    Oggetto *o;
    Griglia *G = gr_api(g, &o);
    char    *t = 0;

    if (!G || type < EX_GRID_TEXT || type > EX_GRID_BOOL) return -1;
    if (col >= G->ncol && ex_grid_set_cols(g, col + 1) != 0) return -1;
    if (title && !(t = gr_copia(title, strlen(title)))) return -1;
    free(G->col[col].titolo);
    G->col[col].titolo = t;
    G->col[col].tipo = type;
    G->col[col].larg = width > 0 ? (width < GR_COL_MIN ? GR_COL_MIN : width) : GR_COL_LARG;
    return 0;
}

int ex_grid_get_col_width(ExWindow g, unsigned int col)
{
    Oggetto *o;
    Griglia *G = gr_api(g, &o);
    return (G && col < G->ncol) ? G->col[col].larg : -1;
}

int ex_grid_set_col_readonly(ExWindow g, unsigned int col, int on)
{
    Oggetto *o;
    Griglia *G = gr_api(g, &o);

    if (!G || col >= G->ncol) return -1;
    G->col[col].sola = on ? 1 : 0;
    if (on && G->editor && G->ec == col) griglia_annulla_modifica(G);
    return 0;
}

int ex_grid_set_rows(ExWindow g, unsigned int n)
{
    Oggetto *o;
    Griglia *G = gr_api(g, &o);

    if (!G) return -1;
    while (G->nrig > n) griglia_togli(G, G->nrig - 1);
    while (G->nrig < n) if (!griglia_inserisci(G, G->nrig)) return -1;
    griglia_limiti(o, G);
    return 0;
}

unsigned int ex_grid_rows(ExWindow g)
{
    Oggetto *o;
    Griglia *G = gr_api(g, &o);
    return G ? G->nrig : 0;
}

int ex_grid_add_row(ExWindow g)
{
    Oggetto *o;
    Griglia *G = gr_api(g, &o);

    if (!G || !griglia_inserisci(G, G->nrig)) return -1;
    return (int)(G->nrig - 1);
}

int ex_grid_insert_row(ExWindow g, unsigned int row)
{
    Oggetto *o;
    Griglia *G = gr_api(g, &o);

    if (!G || !griglia_inserisci(G, row)) return -1;
    if (G->cr >= row && G->cr + 1 < G->nrig && G->nrig > 1) G->cr++;
    griglia_limiti(o, G);
    return 0;
}

int ex_grid_delete_row(ExWindow g, unsigned int row)
{
    Oggetto *o;
    Griglia *G = gr_api(g, &o);

    if (!G || row >= G->nrig) return -1;
    griglia_togli(G, row);
    griglia_limiti(o, G);
    return 0;
}

void ex_grid_clear(ExWindow g)
{
    (void)ex_grid_set_rows(g, 0);
    {
        Oggetto *o;
        Griglia *G = gr_api(g, &o);

        if (G) { G->cr = G->cc = G->primo = G->sx = 0; }
    }
}

int ex_grid_set_text(ExWindow g, unsigned int row, unsigned int col, const char *text)
{
    Oggetto *o;
    Griglia *G = gr_api(g, &o);
    char    *n;
    int      ok;

    if (!G || row >= G->nrig || col >= G->ncol) return -1;
    n = griglia_norma(G->col[col].tipo, text);
    if (!n) return -1;
    if (G->editor && G->er == row && G->ec == col) griglia_annulla_modifica(G);
    ok = griglia_metti(G, row, col, n);
    free(n);
    return ok ? 0 : -1;
}

int ex_grid_get_text(ExWindow g, unsigned int row, unsigned int col, char *buf, unsigned int size)
{
    Oggetto     *o;
    Griglia     *G = gr_api(g, &o);
    const char  *s;
    unsigned int l;

    if (!G || row >= G->nrig || col >= G->ncol) return -1;
    s = griglia_cella(G, row, col);
    l = (unsigned int)strlen(s);
    if (buf && size) {
        unsigned int k = l < size - 1 ? l : size - 1;

        memcpy(buf, s, k);
        buf[k] = '\0';
    }
    return (int)l;
}

int ex_grid_set_int(ExWindow g, unsigned int row, unsigned int col, long v)
{
    char t[32];

    snprintf(t, sizeof(t), "%ld", v);
    return ex_grid_set_text(g, row, col, t);
}

int ex_grid_get_int(ExWindow g, unsigned int row, unsigned int col, long *v)
{
    Oggetto    *o;
    Griglia    *G = gr_api(g, &o);
    const char *s;
    char       *fine;
    long        n;

    if (!G || row >= G->nrig || col >= G->ncol) return -1;
    s = griglia_cella(G, row, col);
    if (!*s) return -1;
    n = strtol(s, &fine, 10);
    if (*fine) return -1;
    if (v) *v = n;
    return 0;
}

int ex_grid_set_double(ExWindow g, unsigned int row, unsigned int col, double v)
{
    char t[48];

    snprintf(t, sizeof(t), "%.15g", v);
    return ex_grid_set_text(g, row, col, t);
}

int ex_grid_get_double(ExWindow g, unsigned int row, unsigned int col, double *v)
{
    Oggetto    *o;
    Griglia    *G = gr_api(g, &o);
    const char *s;
    char       *fine;
    double      n;

    if (!G || row >= G->nrig || col >= G->ncol) return -1;
    s = griglia_cella(G, row, col);
    if (!*s) return -1;
    n = strtod(s, &fine);
    if (*fine) return -1;
    if (v) *v = n;
    return 0;
}

int ex_grid_get_cursor(ExWindow g, unsigned int *row, unsigned int *col)
{
    Oggetto *o;
    Griglia *G = gr_api(g, &o);

    if (!G) return -1;
    if (row) *row = G->cr;
    if (col) *col = G->cc;
    return (G->nrig && G->ncol) ? 0 : -1;
}

int ex_grid_set_cursor(ExWindow g, unsigned int row, unsigned int col)
{
    Oggetto *o;
    Griglia *G = gr_api(g, &o);

    if (!G || row >= G->nrig || col >= G->ncol) return -1;
    if (G->editor) griglia_annulla_modifica(G);
    G->cr = row;
    G->cc = col;
    griglia_segui(o, G);
    return 0;
}

void ex_grid_show_name(ExWindow g, int on)
{
    Oggetto *o;
    Griglia *G = gr_api(g, &o);

    if (!G) return;
    if (G->editor) griglia_annulla_modifica(G);
    G->nome = on ? 1 : 0;
}

void ex_grid_show_headers(ExWindow g, int col_headers, int row_numbers)
{
    Oggetto *o;
    Griglia *G = gr_api(g, &o);

    if (!G) return;
    if (G->editor) griglia_annulla_modifica(G);
    G->intest = col_headers ? 1 : 0;
    G->numeri = row_numbers ? 1 : 0;
}

void ex_grid_on_change(ExWindow g, ExGridCheck fn)
{
    Oggetto *o;
    Griglia *G = gr_api(g, &o);

    if (G) G->controllo = fn;
}

/* A number of the program's own for a row (exdb.so: which record it is).
 * New rows have 0; the number moves with its row when rows are inserted or
 * deleted above it. */
int ex_grid_set_row_tag(ExWindow g, unsigned int r, unsigned long tag)
{
    Oggetto *o;
    Griglia *G = gr_api(g, &o);

    if (!G || r >= G->nrig) return -1;
    G->tag[r] = tag;
    return 0;
}

unsigned long ex_grid_get_row_tag(ExWindow g, unsigned int r)
{
    Oggetto *o;
    Griglia *G = gr_api(g, &o);

    return (G && r < G->nrig) ? G->tag[r] : 0;
}

int ex_grid_is_editing(ExWindow g)
{
    Oggetto *o;
    Griglia *G = gr_api(g, &o);
    return (G && G->editor) ? 1 : 0;
}
