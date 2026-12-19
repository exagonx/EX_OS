/* =============================================================================
 * lib/excodice/aiuto.c - the suggestion box, the parameter tip, the outline
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ! THE AREA DRAWS, THIS DECIDES. exwin.so 0.048 gives a text area a box of
 * rows under the caret (ex_textarea_set_popup), a one-line tip
 * (ex_textarea_set_tip) and a hook that sees every key before and after the
 * area (ex_textarea_set_key_hook). What goes in them - which names, which
 * parameter is the current one - is decided here, from the index. The box
 * is not a window: a window would take the keyboard from the text, and the
 * user is typing.
 *
 * ! WHAT VISUAL BASIC DOES, AND NO MORE: the box opens by itself after two
 * letters of a name (at once after "." "->" "::" and "<" in HTML), shows
 * what starts with them, and goes away when nothing does; Enter or Tab
 * writes the chosen one, Esc closes, Ctrl+Space opens it on demand. A "("
 * after a known function shows its parameters with the current one marked,
 * until the parenthesis closes.
 * ============================================================================= */
#include "interno.h"
#include "kbd_proto.h"

struct ExcAiuto {
    ExWindow      area;
    int           lingua;
    ExcIndice    *ix;
    /* the box */
    int           aperto;
    unsigned int  riga, col;            /* the word being completed starts here (bytes) */
    const char  **voci;                 /* what is shown */
    unsigned char *ruoli;
    const ExcSimbolo **sim;             /* the name behind each row, or 0 */
    unsigned int  n, posti, scelta;
    /* the tip */
    int           tip;                  /* 1: a function's parameters */
    unsigned int  tip_riga, tip_col;    /* where its '(' is */
    char          tip_firma[1024];      /* a copy: the index is made again under it */
    char          tip_testo[1024];
    /* ! THE INDEX IS MADE AGAIN WHILE THE BOX IS OPEN (the editor does it a
     * second after the last key): the box's names point into the old one.
     * `giro` says which index they belong to; a different one, and the box is
     * filled again, the chosen row found again by its name */
    unsigned int  giro;
    char          scelto[128];
    /* HTML and CSS (0.002): where the word is, the property whose values
     * the box shows, and those values cut into words */
    int           dove;
    char          css_prop[64];
    char         *valori;
};

/* where an HTML word is (ExcAiuto.dove) */
#define D_CODICE      0     /* not HTML, or nothing special */
#define D_TESTO       1     /* the page's text: a tag can start here */
#define D_TAG         2     /* the tag's name, after '<' */
#define D_ATTRIBUTO   3     /* inside a tag, an attribute's name */
#define D_VALORE      4     /* inside an attribute's value (not style) */
#define D_CSS_SEL     5     /* <style>: a selector */
#define D_CSS_PROP    6     /* <style> { here } or style="here" */
#define D_CSS_VALORE  7     /* after "property:" */

static int e_nome_c(const ExcAiuto *a, unsigned char c)
{
    if (lettera(c) || cifra(c)) return 1;
    if (a->lingua == EXC_PHP && c == '$') return 1;
    if (a->lingua == EXC_HTML && c == '-') return 1;
    if (a->lingua == EXC_FREEBASIC && c == '$') return 1;
    return 0;
}

static void chiudi_box(ExcAiuto *a)
{
    if (!a->aperto) return;
    a->aperto = 0;
    a->n = 0;
    ex_textarea_set_popup(a->area, 0, 0, 0, 0, 0);
    if (!a->tip) ex_textarea_set_tip(a->area, 0, 0, 0, 0);
}

static void chiudi_tip(ExcAiuto *a)
{
    a->tip = 0;
    ex_textarea_set_tip(a->area, 0, 0, 0, 0);
}

void excodice_aiuto_chiudi(ExcAiuto *a)
{
    if (!a) return;
    chiudi_box(a);
    chiudi_tip(a);
}

/* The caret: line and byte, from 0. */
static void cursore(ExcAiuto *a, unsigned int *r, unsigned int *c, const char **riga)
{
    unsigned int rr = 0, cc = 0;

    ex_textarea_get_cursor(a->area, &rr, &cc);
    *r = rr ? rr - 1 : 0;
    *c = cc ? cc - 1 : 0;
    *riga = ex_textarea_line(a->area, *r);
    if (!*riga) *riga = "";
    if (*c > strlen(*riga)) *c = (unsigned int)strlen(*riga);
}

/* The function whose body holds line r, or 0. */
static const ExcSimbolo *funzione_a(const ExcIndice *ix, unsigned int r, unsigned int *quale)
{
    unsigned int i;

    for (i = 0; i < excodice_indice_n(ix); i++) {
        const ExcSimbolo *s = excodice_indice_voce(ix, i);

        if (s->esterno) break;
        if (s->specie == EXC_FUNZIONE && s->riga <= r && r <= s->riga_fine) {
            if (quale) *quale = i + 1;
            return s;
        }
    }
    if (quale) *quale = 0;
    return 0;
}

/* The class whose body holds line r ("this"). */
static const char *classe_a(const ExcIndice *ix, unsigned int r)
{
    const ExcSimbolo *f = funzione_a(ix, r, 0);
    unsigned int i;

    if (f && f->padre[0]) return f->padre;
    for (i = 0; i < excodice_indice_n(ix); i++) {
        const ExcSimbolo *s = excodice_indice_voce(ix, i);

        if (s->esterno) break;
        if (s->specie == EXC_CLASSE && s->riga <= r && r <= s->riga_fine) return s->nome;
    }
    return 0;
}

/* A name as seen from line r: the function's locals first. */
static const ExcSimbolo *cerca_da(const ExcAiuto *a, const char *nome, unsigned int lung, unsigned int r)
{
    unsigned int quale, i;
    const Lingua *L = lingua_di(a->lingua);

    funzione_a(a->ix, r, &quale);
    if (quale)
        for (i = 0; i < excodice_indice_n(a->ix); i++) {
            const ExcSimbolo *s = excodice_indice_voce(a->ix, i);

            if (s->ambito == quale && strlen(s->nome) == lung && stesso_nome(L, s->nome, nome, lung))
                return s;
        }
    return excodice_indice_trova(a->ix, nome, lung);
}

/* The bare type name in "const struct punto *", "Punto Ptr", "&mut Vec<u8>",
 * "std::vector<int>", "?Conto". */
static void tipo_nudo(const char *t, char *out, unsigned int max)
{
    static const char *const via[] = {
        "const", "struct", "union", "enum", "class", "volatile", "mut", "dyn",
        "ptr", "pointer", "unsigned", "signed", "static", "Ptr", "Pointer", "As", 0
    };
    unsigned int o = 0;

    out[0] = '\0';
    while (*t) {
        unsigned int l = 0;

        if (*t == '<' || *t == '[') {           /* template arguments are not the type */
            int prof = 0;

            while (*t) { if (*t == '<' || *t == '[') prof++; if ((*t == '>' || *t == ']') && --prof == 0) { t++; break; } t++; }
            continue;
        }
        while (t[l] && (lettera((unsigned char)t[l]) || cifra((unsigned char)t[l]))) l++;
        if (!l) {
            if (t[0] == ':' && t[1] == ':') o = 0;      /* std::vector: the last part */
            t++;
            continue;
        }
        if (!nella(via, t, l, 1) && l < max) {
            memcpy(out, t, l);
            out[l] = '\0';
            o = l;
        }
        t += l;
    }
    (void)o;
}

/* The members of a type, through typedefs. */
static int membri(ExcAiuto *a, const char *tipo, const char *prefisso, unsigned int lp, int maiuscole,
                  int statico);

static int aggiungi_voce(ExcAiuto *a, const char *testo, unsigned char ruolo, const ExcSimbolo *s)
{
    unsigned int i;
    const Lingua *L = lingua_di(a->lingua);
    unsigned int l = (unsigned int)strlen(testo);

    for (i = 0; i < a->n; i++)
        if (strlen(a->voci[i]) == l && stesso_nome(L, a->voci[i], testo, l)) return 1;
    if (a->n == a->posti) {
        unsigned int np = a->posti ? a->posti * 2 : 64;
        const char **v = (const char **)realloc(a->voci, np * sizeof(char *));
        unsigned char *r;
        const ExcSimbolo **ss;

        if (!v) return 0;
        a->voci = v;
        r = (unsigned char *)realloc(a->ruoli, np);
        if (!r) return 0;
        a->ruoli = r;
        ss = (const ExcSimbolo **)realloc(a->sim, np * sizeof(ExcSimbolo *));
        if (!ss) return 0;
        a->sim = ss;
        a->posti = np;
    }
    a->voci[a->n] = testo;
    a->ruoli[a->n] = ruolo;
    a->sim[a->n] = s;
    a->n++;
    return 1;
}

static int comincia_con(const char *s, const char *p, unsigned int lp, int maiuscole)
{
    unsigned int k;

    for (k = 0; k < lp; k++) {
        unsigned char x = (unsigned char)s[k], y = (unsigned char)p[k];

        if (!x) return 0;
        if (x == y) continue;
        if (!maiuscole) return 0;
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return 0;
    }
    return 1;
}

static unsigned char ruolo_di(int specie)
{
    switch (specie) {
    case EXC_FUNZIONE: case EXC_PROTOTIPO: case EXC_MACRO: return EX_CODE_FUNCTION;
    case EXC_VARIABILE: case EXC_PUNTATORE: case EXC_CAMPO: return EX_CODE_VARIABLE;
    case EXC_CLASSE: case EXC_TIPO:                         return EX_CODE_TYPE;
    case EXC_COSTANTE:                                      return EX_CODE_CONSTANT;
    default:                                                return EX_CODE_NORMAL;
    }
}

/* `statico`: after "::" (Rust, C++) or "Tipo." on a class name - what
 * belongs to the type, not to an object: no fields, no constructor */
static int membri(ExcAiuto *a, const char *tipo, const char *prefisso, unsigned int lp, int maiuscole,
                  int statico)
{
    char base[128];
    unsigned int giri, i, prima = a->n;

    strncpy(base, tipo, sizeof(base) - 1);
    base[sizeof(base) - 1] = '\0';
    for (giri = 0; giri < 6 && base[0]; giri++) {
        const ExcSimbolo *t;

        for (i = 0; i < excodice_indice_n(a->ix); i++) {
            const ExcSimbolo *s = excodice_indice_voce(a->ix, i);

            const char *nome = s->nome;

            if (!s->padre[0] || strcmp(s->padre, base) != 0 || s->locale) continue;
            if (statico && s->specie == EXC_CAMPO) continue;
            if (strcmp(s->nome, s->padre) == 0 || strcmp(s->nome, "__construct") == 0 ||
                strcmp(s->nome, "constructor") == 0) continue;          /* constructors */
            /* PHP: $obj->nome, the property without its $ */
            if (a->lingua == EXC_PHP && !statico && nome[0] == '$') nome++;
            if (comincia_con(nome, prefisso, lp, maiuscole))
                aggiungi_voce(a, nome, ruolo_di(s->specie), s);
        }
        if (a->n > prima) return 1;
        /* typedef struct punto_s Punto: Punto's members are punto_s's */
        t = excodice_indice_trova(a->ix, base, (unsigned int)strlen(base));
        if (!t || (t->specie != EXC_TIPO && t->specie != EXC_VARIABILE && t->specie != EXC_PUNTATORE)) break;
        tipo_nudo(t->tipo, base, sizeof(base));
    }
    return a->n > prima;
}

static int confronta_voci(const char *x, const char *y)
{
    for (;; x++, y++) {
        unsigned char p = (unsigned char)*x, q = (unsigned char)*y;

        if (p >= 'A' && p <= 'Z') p += 32;
        if (q >= 'A' && q <= 'Z') q += 32;
        if (p != q || !p) return (int)p - (int)q;
    }
}

static void ordina(ExcAiuto *a)
{
    unsigned int i, j;

    /* insertion sort, stable: a few hundred names at most once filtered */
    for (i = 1; i < a->n; i++) {
        const char *v = a->voci[i];
        unsigned char r = a->ruoli[i];
        const ExcSimbolo *s = a->sim[i];

        for (j = i; j > 0 && confronta_voci(a->voci[j - 1], v) > 0; j--) {
            a->voci[j] = a->voci[j - 1];
            a->ruoli[j] = a->ruoli[j - 1];
            a->sim[j] = a->sim[j - 1];
        }
        a->voci[j] = v;
        a->ruoli[j] = r;
        a->sim[j] = s;
    }
}

/* The guide of an HTML or CSS row, by where the word is; *vuoto: a tag
 * with no end tag, an attribute with no value. */
static const char *guida_html(const ExcAiuto *a, const char *voce, unsigned char ruolo, int *vuoto)
{
    if (vuoto) *vuoto = 0;
    if (a->lingua != EXC_HTML) return 0;
    switch (a->dove) {
    case D_TESTO: case D_TAG:
        return ruolo == EX_CODE_TAG ? guida_tag(voce, vuoto) : 0;
    case D_CSS_SEL:
        if (ruolo == EX_CODE_KEYWORD)
            return "selettore:stato { ... }   selettore::parte { ... }\n"
                   "es. a:hover { color: red; }   li:nth-child(2) { font-weight: bold; }   p::before { content: \"> \"; }";
        if (ruolo != EX_CODE_TAG) return 0;
        return "selettore { proprieta: valore; ... }   (p, .classe, #id, a:hover)\n"
               "es. p.nota { color: #336699; font-weight: bold; }";
    case D_ATTRIBUTO:
        return guida_attributo(voce, vuoto);
    case D_CSS_PROP:
        return guida_css(voce);
    case D_CSS_VALORE:
        return guida_css(a->css_prop);
    default:
        return 0;
    }
}

/* What the chosen row is, in the tip: its signature or its type. */
static void descrivi_scelta(ExcAiuto *a)
{
    const ExcSimbolo *s;

    if (a->tip || !a->aperto || a->scelta >= a->n) return;
    s = a->sim[a->scelta];
    if (!s) {
        /* HTML and CSS: the guide's syntax and example */
        const char *g = guida_html(a, a->voci[a->scelta], a->ruoli[a->scelta], 0);

        if (g) {
            snprintf(a->tip_testo, sizeof(a->tip_testo), "%s", g);
            ex_textarea_set_tip(a->area, a->tip_testo, 0, 0, a->col);
        } else {
            ex_textarea_set_tip(a->area, 0, 0, 0, 0);
        }
        return;
    }
    if (s->firma[0])
        snprintf(a->tip_testo, sizeof(a->tip_testo), "%s", s->firma);
    else if (s->tipo[0] && s->padre[0])
        snprintf(a->tip_testo, sizeof(a->tip_testo), "%s %s  (%s)", s->tipo, s->nome, s->padre);
    else if (s->tipo[0])
        snprintf(a->tip_testo, sizeof(a->tip_testo), "%s %s", s->tipo, s->nome);
    else
        snprintf(a->tip_testo, sizeof(a->tip_testo), "%s", s->nome);
    if (s->esterno && s->file[0] && s->file[0] != '(') {
        unsigned int l = (unsigned int)strlen(a->tip_testo);

        snprintf(a->tip_testo + l, sizeof(a->tip_testo) - l, "    - %s", s->file);
    }
    ex_textarea_set_tip(a->area, a->tip_testo, 0, 0, a->col);
}

static void mostra_box(ExcAiuto *a)
{
    if (!a->n) { chiudi_box(a); return; }
    if (a->scelta >= a->n) a->scelta = 0;
    a->aperto = 1;
    a->giro = excodice_indice_giro(a->ix);
    snprintf(a->scelto, sizeof(a->scelto), "%s", a->voci[a->scelta]);
    ex_textarea_set_popup(a->area, (const char *const *)a->voci, a->ruoli, a->n, a->scelta, a->col);
    descrivi_scelta(a);
}

/* ------------------------------------------------------------------------- */
/* Where the caret is in an HTML page                                         */
/* ------------------------------------------------------------------------- */

/* The text from (r0, c0) to (r, c), lines joined by '\n'; malloc'd. */
static char *testo_fra(ExcAiuto *a, unsigned int r0, unsigned int c0, unsigned int r, unsigned int c,
                       unsigned int *n)
{
    unsigned int k, tot = 0;
    char *b;

    for (k = r0; k <= r; k++) {
        const char *l = ex_textarea_line(a->area, k);
        unsigned int ll = l ? (unsigned int)strlen(l) : 0;

        tot += ll + 1;
    }
    b = (char *)malloc(tot + 1);
    if (!b) return 0;
    *n = 0;
    for (k = r0; k <= r; k++) {
        const char *l = ex_textarea_line(a->area, k);
        unsigned int ll = l ? (unsigned int)strlen(l) : 0, da = k == r0 ? c0 : 0, fino = k == r ? c : ll;

        if (fino > ll) fino = ll;
        if (da > fino) da = fino;
        memcpy(b + *n, l + da, fino - da);
        *n += fino - da;
        if (k < r) b[(*n)++] = '\n';
    }
    b[*n] = '\0';
    return b;
}

static int nome_css(unsigned char c) { return lettera(c) || cifra(c) || c == '-'; }

/* Inside CSS text (from the start of the block or of style="" to the caret):
 * a selector, a property, or the value of `prop`. */
static int css_dove(const char *b, unsigned int n, int blocco, char *prop, unsigned int np)
{
    unsigned int i = n;

    while (i > 0) {
        char ch = b[i - 1];

        if (ch == ';' || ch == '{') return D_CSS_PROP;
        if (ch == '}') return blocco ? D_CSS_SEL : D_CSS_PROP;
        if (ch == ':') {
            unsigned int f = i - 1, d;

            if (blocco) {               /* a:hover is a selector, outside the braces */
                unsigned int k = i - 1;
                int dentro = 0;

                while (k > 0) {
                    if (b[k - 1] == '{') { dentro = 1; break; }
                    if (b[k - 1] == '}') break;
                    k--;
                }
                if (!dentro) return D_CSS_SEL;
            }
            while (f > 0 && (b[f - 1] == ' ' || b[f - 1] == '\t' || b[f - 1] == '\n')) f--;
            d = f;
            while (d > 0 && nome_css((unsigned char)b[d - 1])) d--;
            if (f - d >= np) f = d + np - 1;
            memcpy(prop, b + d, f - d);
            prop[f - d] = '\0';
            return D_CSS_VALORE;
        }
        i--;
    }
    return blocco ? D_CSS_SEL : D_CSS_PROP;
}

/* Inside a tag: from just after '<' to the caret. */
static int tag_dove(const char *b, unsigned int n, char *prop, unsigned int np)
{
    unsigned int i = 0, nome_da, nome_a = 0;

    if (i < n && b[i] == '/') i++;
    while (i < n && (nome_css((unsigned char)b[i]) || b[i] == ':')) i++;
    if (i == n) return D_TAG;
    for (;;) {
        while (i < n && (b[i] == ' ' || b[i] == '\t' || b[i] == '\n' || b[i] == '/')) i++;
        if (i == n) return D_ATTRIBUTO;
        nome_da = i;
        while (i < n && b[i] != '=' && b[i] != ' ' && b[i] != '\t' && b[i] != '\n' && b[i] != '/') i++;
        nome_a = i;
        if (i == n) return D_ATTRIBUTO;
        while (i < n && (b[i] == ' ' || b[i] == '\t' || b[i] == '\n')) i++;
        if (i == n) return D_ATTRIBUTO;
        if (b[i] != '=') continue;
        i++;
        while (i < n && (b[i] == ' ' || b[i] == '\t' || b[i] == '\n')) i++;
        if (i == n) return D_VALORE;
        if (b[i] == '"' || b[i] == '\'') {
            char q = b[i];
            unsigned int v = ++i;

            while (i < n && b[i] != q) i++;
            if (i == n) {
                if (nome_a - nome_da == 5 && strncasecmp(b + nome_da, "style", 5) == 0)
                    return css_dove(b + v, n - v, 0, prop, np);
                return D_VALORE;
            }
            i++;
        } else {
            while (i < n && b[i] != ' ' && b[i] != '\t' && b[i] != '\n') i++;
            if (i == n) return D_VALORE;
        }
    }
}

/* Where the word starting at (r, c) is in an HTML page. Walks back to the
 * '<' or '>' before it; outside a tag, back to the last <style> or </style>. */
static int html_dove(ExcAiuto *a, unsigned int r, unsigned int c, char *prop, unsigned int np)
{
    unsigned int rr = r, k;
    const char *l = ex_textarea_line(a->area, rr);
    int fuori = 0;

    if (!l) return D_TESTO;
    k = c;
    /* the tag the caret is in: the first '<' or '>' going back */
    for (;;) {
        while (k > 0 && l[k - 1] != '<' && l[k - 1] != '>') k--;
        if (k > 0) break;
        if (rr == 0) { fuori = 1; break; }
        l = ex_textarea_line(a->area, --rr);
        if (!l) return D_TESTO;
        k = (unsigned int)strlen(l);
    }
    if (!fuori && l[k - 1] == '<' && l[k] != '!' && l[k] != '?') {
        unsigned int n;
        char *b = testo_fra(a, rr, k, r, c, &n);
        int d;

        if (!b) return D_CODICE;
        d = tag_dove(b, n, prop, np);
        free(b);
        return d;
    }
    /* outside the tags: inside <style> ... </style>? */
    for (;;) {
        while (k > 0) {
            k--;
            if (l[k] == '<') {
                const char *t = l + k + 1;
                int chiude = *t == '/';

                if (chiude) t++;
                if (strncasecmp(t, "style", 5) == 0 && !nome_css((unsigned char)t[5])) {
                    unsigned int g, n;
                    char *b;
                    int d;

                    if (chiude) return D_TESTO;
                    /* the CSS starts after the '>' of <style ...> */
                    g = (unsigned int)(t + 5 - l);
                    while (l[g] && l[g] != '>') g++;
                    if (!l[g] && rr == r) return D_ATTRIBUTO;
                    b = testo_fra(a, rr, l[g] ? g + 1 : g, r, c, &n);
                    if (!b) return D_CODICE;
                    d = css_dove(b, n, 1, prop, np);
                    free(b);
                    return d;
                }
            }
        }
        if (rr == 0) return D_TESTO;
        l = ex_textarea_line(a->area, --rr);
        if (!l) return D_TESTO;
        k = (unsigned int)strlen(l);
    }
}

/* The box for HTML and CSS; 1 when it decided (shown or closed). */
static int riempi_html(ExcAiuto *a, const char *riga, unsigned int r, unsigned int inizio, unsigned int lp,
                       int forzato)
{
    unsigned int i;

    a->dove = html_dove(a, r, inizio, a->css_prop, sizeof(a->css_prop));
    switch (a->dove) {
    case D_CSS_SEL:
        if (inizio > 0 && riga[inizio - 1] == ':') {
            /* a:hover, li:first-child, p::before */
            static const char *const pseudo[] = {
                "hover", "active", "focus", "focus-within", "visited", "link", "checked", "disabled",
                "enabled", "first-child", "last-child", "nth-child()", "nth-of-type()", "not()",
                "root", "empty", "before", "after", "first-line", "first-letter", "placeholder", 0
            };
            for (i = 0; pseudo[i]; i++)
                if (comincia_con(pseudo[i], riga + inizio, lp, 1)) aggiungi_voce(a, pseudo[i], EX_CODE_KEYWORD, 0);
            break;
        }
        /* fall through */
    case D_TAG:
        for (i = 0; html_tag[i]; i++)
            if (comincia_con(html_tag[i], riga + inizio, lp, 1)) aggiungi_voce(a, html_tag[i], EX_CODE_TAG, 0);
        if (a->dove == D_CSS_SEL && lp < 1 && !forzato) { chiudi_box(a); return 1; }
        break;
    case D_ATTRIBUTO:
        for (i = 0; html_attributi[i]; i++)
            if (comincia_con(html_attributi[i], riga + inizio, lp, 1))
                aggiungi_voce(a, html_attributi[i], EX_CODE_ATTRIBUTE, 0);
        break;
    case D_CSS_PROP:
        for (i = 0; i < css_proprieta_n(); i++)
            if (comincia_con(css_proprieta(i), riga + inizio, lp, 1))
                aggiungi_voce(a, css_proprieta(i), EX_CODE_ATTRIBUTE, 0);
        break;
    case D_CSS_VALORE: {
        const char *v = css_valori(a->css_prop), *t = css_valori_tutti();
        unsigned int lv = (unsigned int)strlen(v), lt = (unsigned int)strlen(t);
        char *q, *nuovo = (char *)malloc(lv + lt + 2);

        if (!nuovo) { chiudi_box(a); return 1; }
        memcpy(nuovo, v, lv);
        nuovo[lv] = ' ';
        memcpy(nuovo + lv + 1, t, lt + 1);
        free(a->valori);
        a->valori = nuovo;
        for (q = nuovo; *q; ) {
            char *f;

            while (*q == ' ') q++;
            if (!*q) break;
            f = q;
            while (*f && *f != ' ') f++;
            if (*f) *f++ = '\0';
            if (comincia_con(q, riga + inizio, lp, 1)) aggiungi_voce(a, q, EX_CODE_CONSTANT, 0);
            q = f;
        }
        break;
    }
    case D_VALORE:
        chiudi_box(a);
        return 1;
    case D_TESTO:
        /* the page's text: the tags, then the words already written */
        if (lp < 2 && !forzato) { chiudi_box(a); return 1; }
        for (i = 0; html_tag[i]; i++)
            if (comincia_con(html_tag[i], riga + inizio, lp, 1)) aggiungi_voce(a, html_tag[i], EX_CODE_TAG, 0);
        return 0;
    default:
        return 0;
    }
    /* the word itself, written out already, is not a suggestion */
    for (i = 0; i < a->n; i++)
        if (strlen(a->voci[i]) == lp && strncasecmp(a->voci[i], riga + inizio, lp) == 0 && a->n == 1) {
            chiudi_box(a);
            return 1;
        }
    ordina(a);
    a->scelta = 0;
    mostra_box(a);
    return 1;
}

/* Fills the box for the word that ends at the caret. `forzato`: Ctrl+Space,
 * also with no letter typed. */
static void riempi(ExcAiuto *a, int forzato)
{
    const Lingua *L = lingua_di(a->lingua);
    unsigned int r, c, inizio, lp, i, quale;
    const char *riga;
    int maiuscole = 1;          /* the box matches in any case; the order puts them together */
    char prima[4] = "";

    cursore(a, &r, &c, &riga);
    inizio = c;
    while (inizio > 0 && e_nome_c(a, (unsigned char)riga[inizio - 1])) inizio--;
    lp = c - inizio;
    a->riga = r;
    a->col = inizio;
    a->n = 0;
    if (inizio >= 2) { prima[0] = riga[inizio - 2]; prima[1] = riga[inizio - 1]; }
    else if (inizio == 1) prima[1] = riga[0];

    /* "x." "x->" "x::" : the members of x's type */
    if (a->lingua != EXC_HTML &&
        ((prima[1] == '.' && a->lingua != EXC_FREEBASIC) || (prima[1] == '.' && a->lingua == EXC_FREEBASIC) ||
         (prima[0] == '-' && prima[1] == '>') || (prima[0] == ':' && prima[1] == ':'))) {
        unsigned int fine = inizio - (prima[1] == '.' ? 1 : 2), da = fine;
        char tipo[160] = "";
        int statico = prima[1] == ':';

        while (da > 0 && e_nome_c(a, (unsigned char)riga[da - 1])) da--;
        if (fine > da) {
            unsigned int ln = fine - da;
            const char *nome = riga + da;

            if ((ln == 4 && (strncmp(nome, "this", 4) == 0 || strncasecmp(nome, "this", 4) == 0)) ||
                (ln == 4 && strncmp(nome, "self", 4) == 0) || (ln == 5 && strncmp(nome, "$this", 5) == 0) ||
                (ln == 4 && strncmp(nome, "Self", 4) == 0)) {
                const char *cl = classe_a(a->ix, r);

                if (cl) snprintf(tipo, sizeof(tipo), "%s", cl);
            } else {
                const ExcSimbolo *s = cerca_da(a, nome, ln, r);

                if (s && s->specie == EXC_CLASSE) {
                    snprintf(tipo, sizeof(tipo), "%s", s->nome);     /* Tipo::nuovo, Giorno.LUNEDI */
                    statico = 1;
                } else if (s) tipo_nudo(s->tipo, tipo, sizeof(tipo));
            }
        }
        if (tipo[0] && membri(a, tipo, riga + inizio, lp, maiuscole, statico)) {
            ordina(a);
            a->scelta = 0;
            mostra_box(a);
            return;
        }
        if (!forzato) { chiudi_box(a); return; }
    }

    /* HTML: the tags, the attributes, the CSS of <style> and style="" */
    a->dove = D_CODICE;
    if (a->lingua == EXC_HTML && riempi_html(a, riga, r, inizio, lp, forzato)) return;

    if (lp < 2 && !forzato) { chiudi_box(a); return; }

    /* the text's names - its locals only inside their function - then the
     * included files', the language's words, the text's words */
    funzione_a(a->ix, r, &quale);
    for (i = 0; i < excodice_indice_n(a->ix); i++) {
        const ExcSimbolo *s = excodice_indice_voce(a->ix, i);

        if (s->locale && s->ambito != quale) continue;
        /* a system header's insides (__x, _X) only to who types the "_" */
        if (s->esterno && s->nome[0] == '_' && (lp == 0 || riga[inizio] != '_') &&
            (s->nome[1] == '_' || (s->nome[1] >= 'A' && s->nome[1] <= 'Z')))
            continue;
        if (s->specie == EXC_CAMPO) continue;               /* after "." only */
        if (!comincia_con(s->nome, riga + inizio, lp, maiuscole)) continue;
        aggiungi_voce(a, s->nome, ruolo_di(s->specie), s);
    }
    for (i = 0; L->chiavi[i]; i++)
        if (comincia_con(L->chiavi[i], riga + inizio, lp, maiuscole)) aggiungi_voce(a, L->chiavi[i], EX_CODE_KEYWORD, 0);
    for (i = 0; L->tipi[i]; i++)
        if (comincia_con(L->tipi[i], riga + inizio, lp, maiuscole)) aggiungi_voce(a, L->tipi[i], EX_CODE_TYPE, 0);
    for (i = 0; L->costanti[i]; i++)
        if (comincia_con(L->costanti[i], riga + inizio, lp, maiuscole)) aggiungi_voce(a, L->costanti[i], EX_CODE_CONSTANT, 0);
    for (i = 0; i < indice_parole_n(a->ix); i++) {
        const char *w = indice_parola(a->ix, i);

        if (comincia_con(w, riga + inizio, lp, maiuscole)) aggiungi_voce(a, w, EX_CODE_NORMAL, 0);
    }

    /* the word itself, written out already, is not a suggestion */
    for (i = 0; i < a->n; i++)
        if (strlen(a->voci[i]) == lp && strncmp(a->voci[i], riga + inizio, lp) == 0) {
            if (a->n == 1) { chiudi_box(a); return; }
            memmove(&a->voci[i], &a->voci[i + 1], (a->n - i - 1) * sizeof(char *));
            memmove(&a->ruoli[i], &a->ruoli[i + 1], a->n - i - 1);
            memmove(&a->sim[i], &a->sim[i + 1], (a->n - i - 1) * sizeof(ExcSimbolo *));
            a->n--;
            break;
        }
    ordina(a);
    /* the first row is the first that starts with the same case */
    a->scelta = 0;
    for (i = 0; i < a->n; i++)
        if (strncmp(a->voci[i], riga + inizio, lp) == 0) { a->scelta = i; break; }
    mostra_box(a);
}

/* HTML and CSS write more than the name (0.002): a tag in the text
 * <tag></tag> with the caret between, an attribute nome="" with the caret
 * inside (and style="" opens the CSS box), a property "nome: " and the box
 * of its values. 1: done. */
static int accetta_html(ExcAiuto *a)
{
    unsigned int r, c, l, ln, cur, dopo = 0;
    const char *riga, *voce = a->voci[a->scelta];
    unsigned char ruolo = a->ruoli[a->scelta];
    char ins[160];
    char *nuova;
    int vuoto = 0;

    if (a->sim[a->scelta]) return 0;
    if (a->dove == D_TESTO && ruolo == EX_CODE_TAG) {
        guida_tag(voce, &vuoto);
        if (vuoto) snprintf(ins, sizeof(ins), "<%s>", voce);
        else snprintf(ins, sizeof(ins), "<%s></%s>", voce, voce);
        cur = (unsigned int)strlen(voce) + 2;
    } else if (a->dove == D_ATTRIBUTO) {
        guida_attributo(voce, &vuoto);
        if (vuoto || voce[strlen(voce) - 1] == '-') return 0;
        snprintf(ins, sizeof(ins), "%s=\"\"", voce);
        cur = (unsigned int)strlen(voce) + 2;
        dopo = strcasecmp(voce, "style") == 0;
    } else if (a->dove == D_CSS_PROP) {
        snprintf(ins, sizeof(ins), "%s: ", voce);
        cur = (unsigned int)strlen(ins);
        dopo = 1;
    } else {
        return 0;
    }
    cursore(a, &r, &c, &riga);
    if (r != a->riga || c < a->col) { chiudi_box(a); return 1; }
    l = (unsigned int)strlen(riga);
    ln = (unsigned int)strlen(ins);
    nuova = (char *)malloc(l + ln + 1);
    if (!nuova) { chiudi_box(a); return 1; }
    memcpy(nuova, riga, a->col);
    memcpy(nuova + a->col, ins, ln);
    while (c < l && e_nome_c(a, (unsigned char)riga[c])) c++;
    /* "nome" written again over an attribute that has its ="" already */
    if (a->dove == D_ATTRIBUTO && riga[c] == '=') { ln = (unsigned int)strlen(voce); cur = ln; dopo = 0; }
    if (a->dove == D_CSS_PROP && riga[c] == ':') { ln = (unsigned int)strlen(voce); cur = ln; dopo = 0; }
    memcpy(nuova + a->col + ln, riga + c, l - c + 1);
    cur += a->col;
    chiudi_box(a);
    ex_textarea_set_line(a->area, r, nuova);
    ex_textarea_move_cursor(a->area, r, cur);
    free(nuova);
    if (dopo) riempi(a, 1);
    return 1;
}

/* Writes the chosen row in place of the word. */
static void accetta(ExcAiuto *a)
{
    unsigned int r, c, l, ln;
    const char *riga, *voce;
    char *nuova;

    if (!a->aperto || a->scelta >= a->n) { chiudi_box(a); return; }
    if (a->lingua == EXC_HTML && accetta_html(a)) return;
    cursore(a, &r, &c, &riga);
    voce = a->voci[a->scelta];
    if (r != a->riga || c < a->col) { chiudi_box(a); return; }
    l = (unsigned int)strlen(riga);
    ln = (unsigned int)strlen(voce);
    nuova = (char *)malloc(l + ln + 1);
    if (!nuova) { chiudi_box(a); return; }
    memcpy(nuova, riga, a->col);
    memcpy(nuova + a->col, voce, ln);
    /* a name written over the middle of a word replaces the whole word */
    while (c < l && e_nome_c(a, (unsigned char)riga[c])) c++;
    memcpy(nuova + a->col + ln, riga + c, l - c + 1);
    {
        unsigned int col = a->col + ln;

        chiudi_box(a);
        ex_textarea_set_line(a->area, r, nuova);
        ex_textarea_move_cursor(a->area, r, col);
    }
    free(nuova);
}

/* ------------------------------------------------------------------------- */
/* The parameter tip                                                          */
/* ------------------------------------------------------------------------- */
/* The range of parameter `k` in a signature "tipo nome(a, b, c) ...". */
static void parametro(const char *firma, unsigned int k, unsigned int *da, unsigned int *a)
{
    const char *p = strchr(firma, '(');
    unsigned int i, conta = 0, inizio;
    int prof = 0;

    *da = *a = 0;
    if (!p) return;
    i = (unsigned int)(p - firma) + 1;
    inizio = i;
    for (; firma[i]; i++) {
        char ch = firma[i];

        if (ch == '(' || ch == '[' || ch == '<' || ch == '{') prof++;
        else if ((ch == ')' || ch == ']' || ch == '>' || ch == '}') && prof > 0) prof--;
        else if ((ch == ',' && prof == 0) || (ch == ')' && prof == 0)) {
            if (conta == k || (ch == ')' && k > conta && i > inizio &&
                               strstr(firma + inizio, "...") && strstr(firma + inizio, "...") < firma + i)) {
                while (firma[inizio] == ' ') inizio++;
                *da = inizio;
                *a = i;
                return;
            }
            if (ch == ')') return;
            conta++;
            inizio = i + 1;
        }
    }
}

static void tip_aggiorna(ExcAiuto *a)
{
    unsigned int r, c, i, k = 0, da, fino;
    const char *riga;
    int prof = 0;
    char str = 0;

    if (!a->tip) return;
    cursore(a, &r, &c, &riga);
    if (r != a->tip_riga || c <= a->tip_col) { chiudi_tip(a); return; }
    for (i = a->tip_col + 1; i < c && riga[i]; i++) {
        char ch = riga[i];

        if (str) { if (ch == '\\' && riga[i + 1]) i++; else if (ch == str) str = 0; continue; }
        if (ch == '"' || (ch == '\'' && a->lingua != EXC_FREEBASIC)) { str = ch; continue; }
        if (ch == '(' || ch == '[' || ch == '{') prof++;
        else if (ch == ')' || ch == ']' || ch == '}') {
            if (prof == 0) { chiudi_tip(a); return; }   /* the call's own ')' */
            prof--;
        } else if (ch == ',' && prof == 0) k++;
    }
    parametro(a->tip_firma, k, &da, &fino);
    snprintf(a->tip_testo, sizeof(a->tip_testo), "%s", a->tip_firma);
    ex_textarea_set_tip(a->area, a->tip_testo, da, fino, a->tip_col);
}

/* A '(' was typed at byte `par` of line r: whose parameters? */
static void tip_apri(ExcAiuto *a, unsigned int r, const char *riga, unsigned int par)
{
    unsigned int fine = par, da;
    const ExcSimbolo *s = 0;

    while (fine > 0 && (riga[fine - 1] == ' ' || riga[fine - 1] == '\t')) fine--;
    if (fine > 0 && riga[fine - 1] == '!' && a->lingua == EXC_RUST) fine--;   /* println!( */
    da = fine;
    while (da > 0 && e_nome_c(a, (unsigned char)riga[da - 1])) da--;
    if (da == fine) return;

    /* p.metodo( and Tipo::funzione( : a member first */
    if (da >= 1 && (riga[da - 1] == '.' || (da >= 2 && ((riga[da - 2] == '-' && riga[da - 1] == '>') ||
                                                         (riga[da - 2] == ':' && riga[da - 1] == ':'))))) {
        unsigned int i;

        for (i = 0; i < excodice_indice_n(a->ix); i++) {
            const ExcSimbolo *m = excodice_indice_voce(a->ix, i);

            if (m->padre[0] && m->firma[0] && strlen(m->nome) == fine - da &&
                strncmp(m->nome, riga + da, fine - da) == 0) { s = m; break; }
        }
    }
    if (!s) {
        s = cerca_da(a, riga + da, fine - da, r);
        /* the definition has the parameters' names; a prototype may not */
        if (s && !s->firma[0]) {
            unsigned int i;

            for (i = 0; i < excodice_indice_n(a->ix); i++) {
                const ExcSimbolo *m = excodice_indice_voce(a->ix, i);

                if (m->firma[0] && strlen(m->nome) == fine - da &&
                    stesso_nome(lingua_di(a->lingua), m->nome, riga + da, fine - da)) { s = m; break; }
            }
        }
    }
    if (!s || !s->firma[0]) return;
    a->tip = 1;
    a->tip_riga = r;
    a->tip_col = par;
    snprintf(a->tip_firma, sizeof(a->tip_firma), "%s", s->firma);
    tip_aggiorna(a);
}

/* ------------------------------------------------------------------------- */
/* The hook                                                                   */
/* ------------------------------------------------------------------------- */
/* The '"' just typed opens a value: style=" shows the CSS properties. */
static int dopo_uguale(ExcAiuto *a)
{
    unsigned int r, c;
    const char *riga;

    cursore(a, &r, &c, &riga);
    return c >= 2 && riga[c - 1] == '"' && riga[c - 2] == '=';
}

static int gancio(void *dato, ExWindow area, unsigned int tasto, int fase)
{
    ExcAiuto *a = (ExcAiuto *)dato;
    unsigned int c = tasto & KBD_KEY_MASK;

    (void)area;
    if (!a || !a->ix || a->lingua == EXC_TESTO) return 0;

    if (a->aperto && excodice_indice_giro(a->ix) != a->giro) {
        char era[128];
        unsigned int i;

        memcpy(era, a->scelto, sizeof(era));
        a->n = 0;                       /* the old pointers are not read again */
        riempi(a, 1);
        if (a->aperto) {
            for (i = 0; i < a->n; i++)
                if (!strcmp(a->voci[i], era)) { a->scelta = i; break; }
            mostra_box(a);
        }
    }

    if (fase == EX_AREA_CLIC) { excodice_aiuto_chiudi(a); return 0; }
    if (fase == EX_AREA_SCELTA) {
        if (a->aperto && tasto < a->n) { a->scelta = tasto; accetta(a); return 1; }
        return 0;
    }

    if (fase == EX_AREA_PRIMA) {
        if ((tasto & KBD_MOD_CTRL) && c == ' ') { riempi(a, 1); return 1; }
        if (tasto & (KBD_MOD_CTRL | KBD_MOD_ALT)) return 0;
        if (a->aperto) {
            unsigned int passo = 7;

            switch (c) {
            case KBD_K_UP:   a->scelta = a->scelta ? a->scelta - 1 : a->n - 1; mostra_box(a); return 1;
            case KBD_K_DOWN: a->scelta = (a->scelta + 1 < a->n) ? a->scelta + 1 : 0; mostra_box(a); return 1;
            case KBD_K_PGUP: a->scelta = a->scelta > passo ? a->scelta - passo : 0; mostra_box(a); return 1;
            case KBD_K_PGDN: a->scelta = a->scelta + passo < a->n ? a->scelta + passo : a->n - 1; mostra_box(a); return 1;
            case '\n': case '\r': case '\t': accetta(a); return 1;
            case 0x1B: chiudi_box(a); return 1;
            default: break;
            }
        }
        if (a->tip && c == 0x1B) { chiudi_tip(a); return 1; }
        return 0;
    }

    /* EX_AREA_DOPO: the area took the key; what does the text look like now? */
    if (tasto & (KBD_MOD_CTRL | KBD_MOD_ALT)) { excodice_aiuto_chiudi(a); return 0; }
    if (c == KBD_K_LEFT || c == KBD_K_RIGHT || c == KBD_K_HOME || c == KBD_K_END ||
        c == KBD_K_UP || c == KBD_K_DOWN || c == KBD_K_PGUP || c == KBD_K_PGDN) {
        chiudi_box(a);
        tip_aggiorna(a);
        return 0;
    }
    if (c == '\n' || c == '\r') { excodice_aiuto_chiudi(a); return 0; }
    if (c == '(' ) {
        unsigned int r, col;
        const char *riga;

        chiudi_box(a);
        cursore(a, &r, &col, &riga);
        if (col > 0 && riga[col - 1] == '(') tip_apri(a, r, riga, col - 1);
        return 0;
    }
    if (c == '\b' || c == KBD_K_DEL || c == KBD_K_UNICODE || (c >= 0x20 && c < 0x7F)) {
        tip_aggiorna(a);
        if (c == '\b' || c == KBD_K_DEL) {
            if (a->aperto) riempi(a, 0);
            return 0;
        }
        if (c == KBD_K_UNICODE || e_nome_c(a, (unsigned char)c) || c == '.' || c == '>' || c == ':' ||
            (c == '<' && a->lingua == EXC_HTML) || (c == ' ' && a->aperto == 0 && a->lingua == EXC_HTML) ||
            (c == ';' && a->lingua == EXC_HTML) || (c == '"' && a->lingua == EXC_HTML && dopo_uguale(a))) {
            riempi(a, 0);
        } else {
            chiudi_box(a);
        }
    }
    return 0;
}

ExcAiuto *excodice_aiuto_attacca(ExWindow area, int lingua, ExcIndice *ix)
{
    ExcAiuto *a = (ExcAiuto *)malloc(sizeof(ExcAiuto));

    if (!a) return 0;
    memset(a, 0, sizeof(*a));
    a->area = area;
    a->lingua = lingua;
    a->ix = ix;
    ex_textarea_set_key_hook(area, gancio, a);
    return a;
}

void excodice_aiuto_lingua(ExcAiuto *a, int lingua, ExcIndice *ix)
{
    if (!a) return;
    excodice_aiuto_chiudi(a);
    a->lingua = lingua;
    a->ix = ix;
}

void excodice_aiuto_stacca(ExcAiuto *a)
{
    if (!a) return;
    excodice_aiuto_chiudi(a);
    ex_textarea_set_key_hook(a->area, 0, 0);
    free(a->valori);
    free(a->voci);
    free(a->ruoli);
    free(a->sim);
    free(a);
}

/* ------------------------------------------------------------------------- */
/* The outline                                                                */
/* ------------------------------------------------------------------------- */
#define G_CLASSI    0
#define G_FUNZIONI  1
#define G_VARIABILI 2
#define G_PUNTATORI 3
#define G_COSTANTI  4
#define G_TIPI      5
#define G_N         6

static const char *nome_gruppo(int g, int lingua)
{
    static const char *const N[G_N] = {
        "Classi", "Funzioni", "Variabili", "Puntatori", "Costanti", "Tipi"
    };

    if (lingua == EXC_HTML && g == G_VARIABILI) return "Id";
    if (lingua == EXC_HTML && g == G_CLASSI) return "Classi CSS";
    if (lingua == EXC_C && g == G_CLASSI) return "Strutture";
    if (lingua == EXC_FREEBASIC && g == G_CLASSI) return "Type";
    return N[g];
}

static int gruppo_di(const ExcSimbolo *s)
{
    switch (s->specie) {
    case EXC_CLASSE:    return G_CLASSI;
    case EXC_FUNZIONE:  return G_FUNZIONI;
    case EXC_PROTOTIPO: return G_FUNZIONI;
    case EXC_MACRO:     return G_COSTANTI;
    case EXC_VARIABILE: return G_VARIABILI;
    case EXC_PUNTATORE: return G_PUNTATORI;
    case EXC_COSTANTE:  return G_COSTANTI;
    case EXC_TIPO:      return G_TIPI;
    default:            return -1;
    }
}

/* A function defined in the text hides its prototype; a prototype alone
 * (a header) shows. */
static int ha_definizione(const ExcIndice *ix, const ExcSimbolo *p)
{
    unsigned int i;

    for (i = 0; i < excodice_indice_n(ix); i++) {
        const ExcSimbolo *s = excodice_indice_voce(ix, i);

        if (s->esterno) break;
        if (s->specie == EXC_FUNZIONE && !strcmp(s->nome, p->nome) && !strcmp(s->padre, p->padre)) return 1;
    }
    return 0;
}

/* The group's item, made the first time, in the groups' fixed order. */
static ExTreeItem gruppo(ExWindow albero, ExTreeItem *g, int gr, int lingua)
{
    ExTreeItem dopo = 0;
    int j;

    if (g[gr]) return g[gr];
    for (j = gr - 1; j >= 0; j--) if (g[j]) { dopo = g[j]; break; }
    g[gr] = ex_tree_insert(albero, 0, dopo, nome_gruppo(gr, lingua));
    if (g[gr]) ex_tree_set_folder(albero, g[gr], 1);
    return g[gr];
}

/* ! THE TREE IS MADE AGAIN ONLY WHEN THE NAMES CHANGE: the index is made a
 * second after every pause, and a tree cleared each time would jump to its
 * top and close what the user opened while reading it. An imprint of the
 * text's names in index order (the items keep the index's numbers, so a new
 * local variable before them changes it too), one per tree. */
static struct { ExWindow albero; unsigned long firma; } *g_impronte;
static unsigned int g_impronte_n;

static unsigned long impronta(const ExcIndice *ix)
{
    unsigned long h = 2166136261ul;
    unsigned int i;

    h = (h ^ (unsigned long)(indice_lingua(ix) + 1)) * 16777619ul;
    for (i = 0; i < excodice_indice_n(ix); i++) {
        const ExcSimbolo *s = excodice_indice_voce(ix, i);
        const char *t;

        if (s->esterno) break;
        h = (h ^ (unsigned long)(s->specie * 2 + s->locale)) * 16777619ul;
        for (t = s->nome; *t; t++) h = (h ^ (unsigned char)*t) * 16777619ul;
        h = (h ^ 0x2Eu) * 16777619ul;
        for (t = s->padre; *t; t++) h = (h ^ (unsigned char)*t) * 16777619ul;
        h = (h ^ 0x2Fu) * 16777619ul;
    }
    return h ^ i;
}

/* 1: the tree already shows these names. */
static int albero_uguale(ExWindow albero, const ExcIndice *ix)
{
    unsigned long f = ix ? impronta(ix) : 0;
    unsigned int i;

    for (i = 0; i < g_impronte_n; i++)
        if (g_impronte[i].albero == albero) {
            if (g_impronte[i].firma == f && ex_tree_count(albero) > 0) return 1;
            g_impronte[i].firma = f;
            return 0;
        }
    {
        void *n = realloc(g_impronte, (g_impronte_n + 1) * sizeof(*g_impronte));

        if (n) {
            g_impronte = n;
            g_impronte[g_impronte_n].albero = albero;
            g_impronte[g_impronte_n].firma = f;
            g_impronte_n++;
        }
    }
    return 0;
}

void excodice_albero(ExWindow albero, const ExcIndice *ix)
{
    ExTreeItem g[G_N];
    ExTreeItem *cl = 0;                 /* each class's item, by index; members go under it */
    int chiuso[G_N], k;
    unsigned int i, n;
    int lingua = indice_lingua(ix);
    char testo[160];

    if (ix && albero_uguale(albero, ix)) return;

    /* the groups the user closed stay closed */
    for (k = 0; k < G_N; k++) chiuso[k] = 0;
    {
        ExTreeItem v = ex_tree_first_child(albero, 0);

        while (v) {
            char t[64];

            ex_tree_get_text(albero, v, t, sizeof(t));
            for (k = 0; k < G_N; k++)
                if (!strcmp(t, nome_gruppo(k, lingua)) && !ex_tree_is_expanded(albero, v)) chiuso[k] = 1;
            v = ex_tree_next(albero, v);
        }
    }
    ex_tree_clear(albero);
    for (k = 0; k < G_N; k++) g[k] = 0;
    if (!ix) return;

    /* the document's own names come first in the index, the included after */
    for (n = 0; n < excodice_indice_n(ix) && !excodice_indice_voce(ix, n)->esterno; n++) {}
    if (n) cl = (ExTreeItem *)calloc(n, sizeof(ExTreeItem));

    /* 1: the classes - the index holds a class after its fields (it is
     * known whole at its closing brace) */
    for (i = 0; i < n; i++) {
        const ExcSimbolo *s = excodice_indice_voce(ix, i);
        ExTreeItem v;

        if (s->specie != EXC_CLASSE || s->locale) continue;
        if (!gruppo(albero, g, G_CLASSI, lingua)) break;
        v = ex_tree_add(albero, g[G_CLASSI], s->nome);
        if (!v) break;
        ex_tree_set_data(albero, v, (unsigned long)i + 1);
        if (cl) cl[i] = v;
    }

    /* 2: the rest; a member under its class when the class is in the text */
    for (i = 0; i < n; i++) {
        const ExcSimbolo *s = excodice_indice_voce(ix, i);
        int gr = gruppo_di(s);
        ExTreeItem padre = 0, v;
        unsigned int j;

        if (s->locale || s->specie == EXC_CLASSE) continue;
        if (gr < 0 && s->specie != EXC_CAMPO) continue;
        if (s->specie == EXC_PROTOTIPO && ha_definizione(ix, s)) continue;
        if (s->padre[0] && cl)
            for (j = 0; j < n; j++)
                if (cl[j] && !strcmp(excodice_indice_voce(ix, j)->nome, s->padre)) { padre = cl[j]; break; }
        if (!padre) {
            if (gr < 0) gr = G_VARIABILI;
            padre = gruppo(albero, g, gr, lingua);
            if (!padre) break;
        }
        if (s->specie == EXC_FUNZIONE || s->specie == EXC_PROTOTIPO || s->specie == EXC_MACRO)
            snprintf(testo, sizeof(testo), "%s()", s->nome);
        else
            snprintf(testo, sizeof(testo), "%s", s->nome);
        v = ex_tree_add(albero, padre, testo);
        if (v) ex_tree_set_data(albero, v, (unsigned long)i + 1);
    }
    free(cl);
    for (k = 0; k < G_N; k++)
        if (g[k]) ex_tree_expand(albero, g[k], !chiuso[k]);
}

const ExcSimbolo *excodice_albero_voce(ExWindow albero, const ExcIndice *ix, ExTreeItem voce)
{
    unsigned long d;

    if (!voce || !ix) return 0;
    d = ex_tree_get_data(albero, voce);
    if (!d) return 0;
    return excodice_indice_voce(ix, (unsigned int)(d - 1));
}
