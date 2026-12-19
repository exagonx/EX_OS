/* =============================================================================
 * lib/excodice/indice.c - the names a text defines
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * ! THE TEXT IS CUT ONCE, INTO PIECES WITH THEIR LINE, by the same lexer the
 * colours use; then one reader per family walks the pieces:
 *
 *   graffe     C, C++, Java, PHP, JavaScript: braces make the scopes, a
 *              statement ends at ';' or '{', and its shape says what it is
 *   rust       the same braces, Rust's own words (fn, struct, impl, let)
 *   basic      FreeBASIC's statements are lines: Sub ... End Sub
 *
 * ! INCLUDED FILES ARE READ ONCE PER DATE. #include <stdio.h> brings libc.h,
 * five thousand lines: they are read the first time and kept, with the
 * file's date and size, in a cache every index of the program shares; an
 * edit that does not touch the #include lines costs nothing more.
 *
 * ! A HEADER KEEPS ITS OWN NAMES AND THE LIST OF ITS INCLUDES, NEVER THEIR
 * COPIES (0.003): until 0.002 every header copied all it included, and
 * libstdc++'s web of headers copied the same names once per path - one
 * #include <iostream> ate 10 GB, the .253 ran out of RAM. Now the open file
 * walks the web once, each header visited a single time.
 * ============================================================================= */
#include "interno.h"
#include "fcntl.h"
#include "unistd.h"
#include "sys/stat.h"
#include "dirent.h"

/* ------------------------------------------------------------------------- */
/* The index                                                                  */
/* ------------------------------------------------------------------------- */
typedef struct Blocco { struct Blocco *dopo; unsigned int usato, posti; char dati[]; } Blocco;

struct ExcIndice {
    ExcSimbolo   *v;
    unsigned int  n, posti;
    Blocco       *pool;
    unsigned int *hash;         /* index + 1, open addressing */
    unsigned int  hash_posti;
    const char  **parole;       /* the words of the text */
    unsigned int  parole_n, parole_posti;
    unsigned int *parole_hash;
    unsigned int  parole_hash_posti;
    char        **inclusi;      /* the paths asked by #include, in order */
    unsigned int  inclusi_n, inclusi_posti;
    int           lingua;
    unsigned int  giro;
    int           in_costruzione;   /* an include cycle stops here */
    unsigned int  propri;           /* v[0..propri) are this file's own */
    unsigned int *figli;            /* the cache slots of its includes */
    unsigned int  figli_n, figli_posti;
    int           copia;            /* its cache slot, -1 for an open text */
    unsigned int  visita;           /* the walk that saw it last */
    unsigned long long fatto;       /* an open text: when it was last made */
    int           aperto;           /* an open text in g_aperti */
};

static char *pool_copia(ExcIndice *ix, const char *s, unsigned int n)
{
    Blocco *b = ix->pool;
    char   *r;

    if (!b || b->usato + n + 1 > b->posti) {
        unsigned int posti = 32768;

        while (posti < n + 1) posti *= 2;
        b = (Blocco *)malloc(sizeof(Blocco) + posti);
        if (!b) return 0;
        b->dopo  = ix->pool;
        b->usato = 0;
        b->posti = posti;
        ix->pool = b;
    }
    r = b->dati + b->usato;
    memcpy(r, s, n);
    r[n] = '\0';
    b->usato += n + 1;
    return r;
}

static unsigned int hash_nome(const char *s, unsigned int n, int senza)
{
    unsigned int h = 2166136261u, k;

    for (k = 0; k < n; k++) {
        unsigned char c = (unsigned char)s[k];

        if (senza && c >= 'A' && c <= 'Z') c += 32;
        h = (h ^ c) * 16777619u;
    }
    return h;
}

static int senza_maiuscole(const ExcIndice *ix)
{
    return lingua_di(ix->lingua)->senza_maiuscole;
}

static void hash_rifai(ExcIndice *ix)
{
    unsigned int posti = 64, i;
    int senza = senza_maiuscole(ix);

    while (posti < ix->n * 2 + 2) posti *= 2;
    if (posti != ix->hash_posti) {
        unsigned int *h = (unsigned int *)realloc(ix->hash, posti * sizeof(unsigned int));

        if (!h) { free(ix->hash); ix->hash = 0; ix->hash_posti = 0; return; }
        ix->hash = h;
        ix->hash_posti = posti;
    }
    memset(ix->hash, 0, posti * sizeof(unsigned int));
    for (i = 0; i < ix->n; i++) {
        const ExcSimbolo *s = &ix->v[i];
        unsigned int lung = (unsigned int)strlen(s->nome);
        unsigned int k = hash_nome(s->nome, lung, senza) & (posti - 1);
        int c_e = 0;

        /* ! THE FIRST ONE WINS: the text's own names come before the
         * included files', a global before a later local of the same name */
        while (ix->hash[k]) {
            const ExcSimbolo *a = &ix->v[ix->hash[k] - 1];

            if (strlen(a->nome) == lung &&
                stesso_nome(lingua_di(ix->lingua), a->nome, s->nome, lung)) { c_e = 1; break; }
            k = (k + 1) & (posti - 1);
        }
        if (!c_e) ix->hash[k] = i + 1;
    }
}

const ExcSimbolo *indice_cerca(const ExcIndice *ix, const char *nome, unsigned int lung)
{
    unsigned int k;

    if (!ix || !ix->hash_posti) return 0;
    k = hash_nome(nome, lung, senza_maiuscole(ix)) & (ix->hash_posti - 1);
    while (ix->hash[k]) {
        const ExcSimbolo *a = &ix->v[ix->hash[k] - 1];

        if (strlen(a->nome) == lung && stesso_nome(lingua_di(ix->lingua), a->nome, nome, lung))
            return a;
        k = (k + 1) & (ix->hash_posti - 1);
    }
    return 0;
}

const ExcSimbolo *excodice_indice_trova(const ExcIndice *ix, const char *nome, unsigned int lung)
{
    return indice_cerca(ix, nome, lung);
}

unsigned int excodice_indice_n(const ExcIndice *ix) { return ix ? ix->n : 0; }
unsigned int excodice_indice_giro(const ExcIndice *ix) { return ix ? ix->giro : 0; }
int indice_lingua(const ExcIndice *ix) { return ix ? ix->lingua : EXC_TESTO; }

const ExcSimbolo *excodice_indice_voce(const ExcIndice *ix, unsigned int i)
{
    return (ix && i < ix->n) ? &ix->v[i] : 0;
}

unsigned int indice_parole_n(const ExcIndice *ix) { return ix ? ix->parole_n : 0; }
const char *indice_parola(const ExcIndice *ix, unsigned int i)
{
    return (ix && i < ix->parole_n) ? ix->parole[i] : 0;
}

ExcIndice *excodice_indice_nuovo(void)
{
    ExcIndice *ix = (ExcIndice *)malloc(sizeof(ExcIndice));

    if (ix) { memset(ix, 0, sizeof(*ix)); ix->copia = -1; }
    return ix;
}

static void indice_svuota(ExcIndice *ix)
{
    unsigned int i;

    while (ix->pool) { Blocco *b = ix->pool->dopo; free(ix->pool); ix->pool = b; }
    for (i = 0; i < ix->inclusi_n; i++) free(ix->inclusi[i]);
    ix->n = 0;
    ix->parole_n = 0;
    ix->inclusi_n = 0;
    ix->figli_n = 0;
    ix->propri = 0;
    if (ix->parole_hash) memset(ix->parole_hash, 0, ix->parole_hash_posti * sizeof(unsigned int));
}

static void aperti_togli(ExcIndice *ix);

void excodice_indice_libera(ExcIndice *ix)
{
    if (!ix) return;
    if (ix->aperto) aperti_togli(ix);
    indice_svuota(ix);
    free(ix->v);
    free(ix->hash);
    free(ix->parole);
    free(ix->parole_hash);
    free(ix->inclusi);
    free(ix->figli);
    free(ix);
}

/* A name into the index; the strings are copied. Returns its index or -1. */
static int aggiungi(ExcIndice *ix, int specie, const char *nome, unsigned int lung,
                    const char *tipo, const char *firma, const char *padre,
                    unsigned int riga, unsigned int col)
{
    ExcSimbolo *s;

    if (!lung) return -1;
    if (ix->n == ix->posti) {
        unsigned int posti = ix->posti ? ix->posti * 2 : 256;
        ExcSimbolo *v = (ExcSimbolo *)realloc(ix->v, posti * sizeof(ExcSimbolo));

        if (!v) return -1;
        ix->v = v;
        ix->posti = posti;
    }
    s = &ix->v[ix->n];
    memset(s, 0, sizeof(*s));
    s->nome  = pool_copia(ix, nome, lung);
    s->tipo  = pool_copia(ix, tipo ? tipo : "", tipo ? (unsigned int)strlen(tipo) : 0);
    s->firma = pool_copia(ix, firma ? firma : "", firma ? (unsigned int)strlen(firma) : 0);
    s->padre = pool_copia(ix, padre ? padre : "", padre ? (unsigned int)strlen(padre) : 0);
    s->file  = "";
    if (!s->nome || !s->tipo || !s->firma || !s->padre) return -1;
    s->specie = specie;
    s->riga = s->riga_fine = riga;
    s->col = col;
    return (int)ix->n++;
}

static void parola(ExcIndice *ix, const char *p, unsigned int n)
{
    unsigned int k, posti;

    if (n < 3 || n > 64) return;
    if (ix->parole_n * 2 + 2 > ix->parole_hash_posti) {
        unsigned int *h, i;

        posti = ix->parole_hash_posti ? ix->parole_hash_posti * 2 : 512;
        h = (unsigned int *)malloc(posti * sizeof(unsigned int));
        if (!h) return;
        memset(h, 0, posti * sizeof(unsigned int));
        for (i = 0; i < ix->parole_n; i++) {
            k = hash_nome(ix->parole[i], (unsigned int)strlen(ix->parole[i]), 0) & (posti - 1);
            while (h[k]) k = (k + 1) & (posti - 1);
            h[k] = i + 1;
        }
        free(ix->parole_hash);
        ix->parole_hash = h;
        ix->parole_hash_posti = posti;
    }
    posti = ix->parole_hash_posti;
    k = hash_nome(p, n, 0) & (posti - 1);
    while (ix->parole_hash[k]) {
        const char *w = ix->parole[ix->parole_hash[k] - 1];

        if (strlen(w) == n && strncmp(w, p, n) == 0) return;
        k = (k + 1) & (posti - 1);
    }
    if (ix->parole_n == ix->parole_posti) {
        unsigned int np = ix->parole_posti ? ix->parole_posti * 2 : 256;
        const char **v = (const char **)realloc(ix->parole, np * sizeof(char *));

        if (!v) return;
        ix->parole = v;
        ix->parole_posti = np;
    }
    ix->parole[ix->parole_n] = pool_copia(ix, p, n);
    if (!ix->parole[ix->parole_n]) return;
    ix->parole_hash[k] = ++ix->parole_n;
}

static void incluso(ExcIndice *ix, const char *p, unsigned int n, int sistema)
{
    char *s;

    if (!n || n > 1024) return;
    if (ix->inclusi_n == ix->inclusi_posti) {
        unsigned int np = ix->inclusi_posti ? ix->inclusi_posti * 2 : 16;
        char **v = (char **)realloc(ix->inclusi, np * sizeof(char *));

        if (!v) return;
        ix->inclusi = v;
        ix->inclusi_posti = np;
    }
    s = (char *)malloc(n + 2);
    if (!s) return;
    s[0] = sistema ? '<' : '"';
    memcpy(s + 1, p, n);
    s[n + 1] = '\0';
    ix->inclusi[ix->inclusi_n++] = s;
}

/* ------------------------------------------------------------------------- */
/* The pieces of the whole text                                               */
/* ------------------------------------------------------------------------- */
typedef struct {
    unsigned char tipo;         /* P_* */
    unsigned char primo;        /* the first piece of its line */
    unsigned int  riga;
    unsigned int  da, a;
    const char   *t;            /* the line */
} Tok;

typedef struct {
    Tok          *v;
    unsigned int  n, posti;
} Toks;

static int toks_metti(Toks *T, const Pezzo *p, unsigned int riga, const char *t, int primo)
{
    if (T->n == T->posti) {
        unsigned int np = T->posti ? T->posti * 2 : 4096;
        Tok *v = (Tok *)realloc(T->v, np * sizeof(Tok));

        if (!v) return 0;
        T->v = v;
        T->posti = np;
    }
    T->v[T->n].tipo  = (unsigned char)p->tipo;
    T->v[T->n].primo = (unsigned char)primo;
    T->v[T->n].riga  = riga;
    T->v[T->n].da    = p->da;
    T->v[T->n].a     = p->a;
    T->v[T->n].t     = t;
    T->n++;
    return 1;
}

/* Every piece but spaces and comments; the words go to the word list. */
static int toks_fai(ExcIndice *ix, const Lingua *L, const char *const *righe,
                    unsigned int n, Toks *T, int parole_si)
{
    unsigned int r, stato = 0;

    for (r = 0; r < n; r++) {
        const char  *t = righe[r] ? righe[r] : "";
        unsigned int fine = (unsigned int)strlen(t), i = 0;
        int primo = 1;
        Pezzo p;

        while (i < fine) {
            pezzo_dopo(L, t, fine, &i, &stato, &p);
            if (p.tipo == P_FINE) break;
            if (p.tipo == P_SPAZIO || p.tipo == P_COMMENTO) continue;
            if (!toks_metti(T, &p, r, t, primo)) return 0;
            primo = 0;
            if (parole_si && (p.tipo == P_NOME || p.tipo == P_VARIABILE) &&
                !nella(L->chiavi, t + p.da, p.a - p.da, L->senza_maiuscole))
                parola(ix, t + p.da, p.a - p.da);
        }
        /* a line comment or a string that does not go on ends with the line */
        if (S_TIPO(stato) == S_STRINGA && !L->stringhe_su_righe) stato = 0;
    }
    return 1;
}

static int tok_e(const Tok *k, const char *s)
{
    unsigned int n = (unsigned int)strlen(s);

    return k->a - k->da == n && strncmp(k->t + k->da, s, n) == 0;
}

static int tok_e_ci(const Tok *k, const char *s)      /* case ignored */
{
    unsigned int n = (unsigned int)strlen(s);

    return k->a - k->da == n && strncasecmp(k->t + k->da, s, n) == 0;
}

static int tok_car(const Tok *k, char c)
{
    return k->a - k->da == 1 && k->t[k->da] == c;
}

/* The text of pieces [da, a) with one space where the source had space
 * between two words, none elsewhere: "int *conta(const char *s, int n)". */
static void tok_testo(const Tok *v, unsigned int da, unsigned int a, char *out, unsigned int max)
{
    unsigned int o = 0, k;

    for (k = da; k < a && o + 1 < max; k++) {
        unsigned int n = v[k].a - v[k].da, j;

        if (k > da) {
            const Tok *p = &v[k - 1];
            int spazio = (p->riga != v[k].riga) || (p->a < v[k].da);

            if (spazio && !(tok_car(&v[k], ',') || tok_car(&v[k], ')') || tok_car(&v[k], ']') ||
                            tok_car(p, '(') || tok_car(p, '[') ||
                            (tok_car(&v[k], '(') && p->tipo == P_NOME)))
                out[o++] = ' ';
            if (tok_car(p, ',') && o + 1 < max && out[o - 1] != ' ') out[o++] = ' ';
        }
        for (j = 0; j < n && o + 1 < max; j++) out[o++] = v[k].t[v[k].da + j];
    }
    out[o] = '\0';
}

/* The matching closer of v[i] ('(' '[' '{' '<'), or n. */
static unsigned int chiude(const Tok *v, unsigned int i, unsigned int n)
{
    char a = v[i].t[v[i].da], c = a == '(' ? ')' : a == '[' ? ']' : a == '{' ? '}' : '>';
    int prof = 0;

    for (; i < n; i++) {
        const Tok *k = &v[i];

        if (k->tipo == P_SIMBOLO || k->tipo == P_OPERATORE) {
            unsigned int j;

            for (j = k->da; j < k->a; j++) {
                if (k->t[j] == a) prof++;
                else if (k->t[j] == c && --prof == 0) return i;
            }
        }
    }
    return n;
}

/* ------------------------------------------------------------------------- */
/* Braces: C, C++, Java, PHP, JavaScript                                      */
/* ------------------------------------------------------------------------- */
#define A_FILE      0
#define A_CLASSE    1
#define A_FUNZIONE  2
#define A_BLOCCO    3
#define A_ENUM      4
#define A_SPAZIO    5       /* namespace, extern "C", Rust's mod and impl: transparent */

typedef struct {
    int          tipo;
    int          simbolo;       /* the class's or function's index, -1 */
    char         nome[96];      /* the class's name (for its members) */
    int          typedef_si;    /* "typedef struct { ... } Nome;" */
    unsigned int primo;         /* the first name added inside it */
} Ambito;

typedef struct {
    ExcIndice    *ix;
    const Lingua *L;
    Tok          *v;
    unsigned int  n;
    Ambito       *pila;
    unsigned int  prof, pila_posti;
    int           famiglia;     /* EXC_C ... EXC_HTML (JavaScript) */
    unsigned int  anon_da, anon_a;  /* an anonymous struct's members, until its typedef name comes */
    unsigned int  anon_riga, anon_fine;
} Lettore;

static Ambito *cima(Lettore *R) { return &R->pila[R->prof - 1]; }

static int spingi(Lettore *R, int tipo, int simbolo, const char *nome, unsigned int lung)
{
    Ambito *a;

    if (R->prof == R->pila_posti) {
        unsigned int np = R->pila_posti * 2;
        Ambito *p = (Ambito *)realloc(R->pila, np * sizeof(Ambito));

        if (!p) return 0;
        R->pila = p;
        R->pila_posti = np;
    }
    a = &R->pila[R->prof++];
    memset(a, 0, sizeof(*a));
    a->tipo = tipo;
    a->simbolo = simbolo;
    a->primo = R->ix->n;
    if (nome) {
        if (lung >= sizeof(a->nome)) lung = sizeof(a->nome) - 1;
        memcpy(a->nome, nome, lung);
        a->nome[lung] = '\0';
    }
    return 1;
}

/* The class a member belongs to: the nearest class scope. */
static const char *classe_attorno(Lettore *R)
{
    unsigned int k;

    for (k = R->prof; k > 0; k--)
        if (R->pila[k - 1].tipo == A_CLASSE || R->pila[k - 1].tipo == A_ENUM)
            return R->pila[k - 1].nome;
        else if (R->pila[k - 1].tipo == A_FUNZIONE) return "";
    return "";
}

/* The function we are in: its index + 1, or 0. */
static unsigned int funzione_attorno(Lettore *R)
{
    unsigned int k;

    for (k = R->prof; k > 0; k--)
        if (R->pila[k - 1].tipo == A_FUNZIONE) return (unsigned int)(R->pila[k - 1].simbolo + 1);
    return 0;
}

static const char *const qualificatori[] = {
    "static", "extern", "const", "volatile", "register", "inline", "__inline",
    "__inline__", "mutable", "constexpr", "consteval", "constinit",
    "thread_local", "_Thread_local", "virtual", "explicit", "friend",
    "public", "private", "protected", "final", "transient", "abstract",
    "synchronized", "native", "strictfp", "default", "readonly", "typename",
    "__extension__", "_Noreturn", "noreturn", "restrict", "__restrict", 0
};

static int e_qualificatore(Lettore *R, const Tok *k)
{
    return k->tipo == P_NOME && nella(qualificatori, k->t + k->da, k->a - k->da, 0) &&
           !(R->famiglia == EXC_C && tok_e(k, "auto"));
}

/* Words that open a statement which is not a declaration. */
static const char *const non_dichiara[] = {
    "return", "if", "else", "for", "while", "do", "switch", "case", "goto",
    "break", "continue", "throw", "delete", "new", "sizeof", "echo", "print",
    "yield", "co_return", "co_yield", "co_await", "using", "namespace",
    "import", "package", "assert", "unset", "global", "default", "try",
    "catch", "finally", "await", "export", 0
};

/* A declarator's pointer marks: '*', '&', '&&' and Java's nothing. */
static int e_stella(const Tok *k)
{
    unsigned int j;

    if (k->tipo != P_OPERATORE) return 0;
    for (j = k->da; j < k->a; j++)
        if (k->t[j] != '*' && k->t[j] != '&') return 0;
    return 1;
}

static void tipo_con_stelle(char *out, unsigned int max, const char *base, unsigned int stelle,
                            int riferimento)
{
    unsigned int o = (unsigned int)strlen(base), k;

    if (o >= max) o = max - 1;
    memmove(out, base, o);
    if (stelle || riferimento) { if (o + 1 < max) out[o++] = ' '; }
    for (k = 0; k < stelle && o + 1 < max; k++) out[o++] = '*';
    if (riferimento && o + 1 < max) out[o++] = '&';
    out[o] = '\0';
}

/* The parameters of a function, as locals of that function. */
static void parametri(Lettore *R, unsigned int da, unsigned int a, unsigned int ambito);

/* ! A DECLARATION IS: qualifiers, a type, then names separated by commas,
 * each with its stars, brackets and initializer. The type is the part
 * before the first name that is followed by '=' ',' ';' '[' ')' or ':'
 * (a bit field). `Foo bar;` and `Foo *bar;` are declarations of an unknown
 * type; `a = b;` and `foo(x);` are not. Returns 1 if it was one. */
static int dichiarazione(Lettore *R, unsigned int da, unsigned int a, int specie_campo,
                         const char *tipo_imposto)
{
    Tok *v = R->v;
    unsigned int i = da, t0, t1, nomi = 0;
    char tipo[160], tp[176];
    unsigned int ambito = funzione_attorno(R);
    int locale = ambito != 0;
    const char *padre = classe_attorno(R);

    while (i < a && e_qualificatore(R, &v[i])) i++;
    if (i >= a) return 0;
    if (v[i].tipo == P_NOME && nella(non_dichiara, v[i].t + v[i].da, v[i].a - v[i].da, 0)) return 0;

    t0 = i;
    if (tipo_imposto) {
        t1 = i;
    } else {
        /* the type: words, "::", "." between words, <...> after a word */
        int parole = 0;

        while (i < a) {
            const Tok *k = &v[i];

            if (k->tipo == P_NOME) {
                if (parole && !(R->L->tipi && nella(R->L->tipi, k->t + k->da, k->a - k->da, 0)) &&
                    !(tok_e(&v[i - 1], "struct") || tok_e(&v[i - 1], "union") ||
                      tok_e(&v[i - 1], "enum") || tok_e(&v[i - 1], "class")))
                    break;      /* a second plain word: the name */
                parole++;
                i++;
                continue;
            }
            if (k->tipo == P_OPERATORE && (tok_e(k, "::")) && i + 1 < a) { i++; parole = 0; continue; }
            if (k->tipo == P_SIMBOLO && tok_car(k, '.') && R->famiglia == EXC_JAVA) { i++; parole = 0; continue; }
            if (k->tipo == P_OPERATORE && k->t[k->da] == '<' && parole) {
                unsigned int c = chiude(v, i, a);

                if (c >= a) return 0;
                i = c + 1;
                continue;
            }
            if (k->tipo == P_SIMBOLO && tok_car(k, '[') && R->famiglia == EXC_JAVA && parole) {
                unsigned int c = chiude(v, i, a);       /* int[] a */

                if (c >= a) return 0;
                i = c + 1;
                continue;
            }
            if (k->tipo == P_NOME || e_qualificatore(R, k)) { i++; continue; }
            break;
        }
        if (!parole && !(i > t0)) return 0;
        t1 = i;
        if (t1 == t0) return 0;
    }
    if (tipo_imposto) {
        strncpy(tipo, tipo_imposto, sizeof(tipo) - 1);
        tipo[sizeof(tipo) - 1] = '\0';
    } else {
        tok_testo(v, t0, t1, tipo, sizeof(tipo));
    }

    /* the declarators */
    while (i < a) {
        unsigned int stelle = 0, nome_i = 0, lung;
        int rif = 0, fptr = 0;

        while (i < a && (e_stella(&v[i]) || e_qualificatore(R, &v[i]))) {
            unsigned int j;

            if (v[i].tipo == P_OPERATORE)
                for (j = v[i].da; j < v[i].a; j++) { if (v[i].t[j] == '*') stelle++; else rif = 1; }
            i++;
        }
        if (i < a && tok_car(&v[i], '(') && i + 2 < a && e_stella(&v[i + 1])) {
            /* (*fp)(int) - a pointer to a function */
            i++;
            while (i < a && (e_stella(&v[i]) || e_qualificatore(R, &v[i]))) i++;
            if (i < a && v[i].tipo == P_NOME) { nome_i = i; fptr = 1; i++; }
            if (i < a && tok_car(&v[i], ')')) i++; else return nomi > 0;
            if (i < a && tok_car(&v[i], '(')) { unsigned int c = chiude(v, i, a); i = c < a ? c + 1 : a; }
        } else if (i < a && (v[i].tipo == P_NOME || v[i].tipo == P_VARIABILE)) {
            nome_i = i++;
        } else {
            return nomi > 0;
        }
        /* what may follow a name */
        while (i < a && tok_car(&v[i], '[')) {
            unsigned int c = chiude(v, i, a);

            if (c >= a) return nomi > 0;
            i = c + 1;
        }
        if (i < a && !(tok_car(&v[i], ',') || tok_e(&v[i], "=") || tok_car(&v[i], ':') ||
                       tok_car(&v[i], '(') || tok_car(&v[i], '{')))
            return nomi > 0;
        if (i < a && tok_car(&v[i], '(') && !fptr) {
            /* C++'s "Foo f(1, 2);" or a prototype: the caller deals with prototypes */
            if (R->famiglia != EXC_CPP || !ambito) return nomi > 0;
        }

        lung = v[nome_i].a - v[nome_i].da;
        tipo_con_stelle(tp, sizeof(tp), tipo, stelle, rif);
        {
            int specie = specie_campo ? EXC_CAMPO
                       : (stelle || rif || fptr) ? EXC_PUNTATORE : EXC_VARIABILE;
            int s = aggiungi(R->ix, specie, v[nome_i].t + v[nome_i].da, lung, tp, "",
                             specie_campo ? padre : "", v[nome_i].riga, v[nome_i].da);

            if (s >= 0) {
                R->ix->v[s].locale = locale;
                R->ix->v[s].ambito = ambito;
            }
        }
        nomi++;

        /* skip the initializer up to the next ',' at the top */
        while (i < a && !tok_car(&v[i], ',')) {
            if (tok_car(&v[i], '(') || tok_car(&v[i], '[') || tok_car(&v[i], '{')) {
                unsigned int c = chiude(v, i, a);

                i = c < a ? c + 1 : a;
                continue;
            }
            i++;
        }
        if (i < a) i++;     /* the comma */
    }
    return nomi > 0;
}

static const char *const non_funzioni[] = {
    "if", "for", "while", "switch", "catch", "return", "sizeof", "else",
    "do", "foreach", "elseif", "using", "synchronized", "alignof", "typeof",
    "decltype", "static_assert", "__attribute__", "defined", "throw", "new",
    "array", "list", "isset", "unset", "empty", "echo", "print", "match",
    "fn", "function", 0
};

/* The name before the statement's first '(' at the top: a function? */
static int nome_funzione(Lettore *R, unsigned int da, unsigned int a, unsigned int *pn,
                         unsigned int *pp, unsigned int *pc)
{
    Tok *v = R->v;
    unsigned int i;

    for (i = da; i < a; i++) {
        if (tok_car(&v[i], '(')) {
            unsigned int c = chiude(v, i, a);

            if (i == da || c >= a) return 0;
            if (v[i - 1].tipo != P_NOME && !(v[i - 1].tipo == P_OPERATORE && i >= da + 2 &&
                                             tok_e(&v[i - 2], "operator")))
                return 0;
            if (nella(non_funzioni, v[i - 1].t + v[i - 1].da, v[i - 1].a - v[i - 1].da,
                      R->L->senza_maiuscole))
                return 0;
            *pn = i - 1;
            *pp = i;
            *pc = c;
            return 1;
        }
        if (tok_e(&v[i], "=") && R->famiglia != EXC_PHP) return 0;
        if (tok_car(&v[i], '[') || tok_car(&v[i], '{')) {
            unsigned int c = chiude(v, i, a);

            if (c >= a) return 0;
            i = c;
        }
    }
    return 0;
}

static void parametri(Lettore *R, unsigned int da, unsigned int a, unsigned int ambito)
{
    unsigned int i = da;

    if (!spingi(R, A_FUNZIONE, (int)ambito - 1, 0, 0)) return;
    while (i < a) {
        unsigned int f = i;

        while (f < a && !tok_car(&R->v[f], ',')) {
            if (tok_car(&R->v[f], '(') || tok_car(&R->v[f], '[') || tok_car(&R->v[f], '{') ||
                (R->v[f].tipo == P_OPERATORE && R->v[f].t[R->v[f].da] == '<' &&
                 R->famiglia != EXC_PHP && R->famiglia != EXC_HTML)) {
                unsigned int c = chiude(R->v, f, a);

                f = c < a ? c + 1 : a;
                continue;
            }
            f++;
        }
        if (f > i) {
            if (R->famiglia == EXC_PHP || R->famiglia == EXC_HTML) {
                /* PHP: [type] [&] [...] $name [= v]; JavaScript: name [= v] */
                unsigned int k;

                for (k = i; k < f; k++)
                    if (R->v[k].tipo == P_VARIABILE ||
                        (R->famiglia == EXC_HTML && R->v[k].tipo == P_NOME)) {
                        int s = aggiungi(R->ix, EXC_VARIABILE, R->v[k].t + R->v[k].da,
                                         R->v[k].a - R->v[k].da, "", "", "", R->v[k].riga, R->v[k].da);

                        if (s >= 0) { R->ix->v[s].locale = 1; R->ix->v[s].ambito = ambito; }
                        break;
                    }
            } else {
                dichiarazione(R, i, f, 0, 0);
            }
        }
        i = f + 1;
    }
    R->prof--;
}

/* A function's signature: from the statement's first piece that is not a
 * storage word to the parameters' ')'. */
static unsigned int salta_template(Lettore *R, unsigned int da, unsigned int a)
{
    while (da + 1 < a && tok_e(&R->v[da], "template") && R->v[da + 1].t[R->v[da + 1].da] == '<') {
        unsigned int c = chiude(R->v, da + 1, a);

        if (c >= a) break;
        da = c + 1;
    }
    return da;
}

static void firma_di(Lettore *R, unsigned int da, unsigned int c, char *out, unsigned int max)
{
    da = salta_template(R, da, c);
    while (da < c && (tok_e(&R->v[da], "static") || tok_e(&R->v[da], "extern") ||
                      tok_e(&R->v[da], "inline") || tok_e(&R->v[da], "public") ||
                      tok_e(&R->v[da], "private") || tok_e(&R->v[da], "protected") ||
                      tok_e(&R->v[da], "virtual") || tok_e(&R->v[da], "__inline__") ||
                      R->v[da].tipo == P_PREPRO))
        da++;
    tok_testo(R->v, da, c + 1, out, max);
}

/* The return type: what comes before the name. */
static void ritorno_di(Lettore *R, unsigned int da, unsigned int nome, char *out, unsigned int max)
{
    da = salta_template(R, da, nome);
    while (da < nome && e_qualificatore(R, &R->v[da])) da++;
    /* Tipo geo::Forma::metodo: the return type ends before geo */
    while (nome >= da + 2 && tok_e(&R->v[nome - 1], "::") && R->v[nome - 2].tipo == P_NOME) nome -= 2;
    tok_testo(R->v, da, nome, out, max);
}

static int e_classe_parola(Lettore *R, const Tok *k)
{
    static const char *const P[] = {
        "struct", "class", "union", "interface", "enum", "namespace", "record",
        "trait", 0
    };

    if (R->famiglia == EXC_C && (tok_e(k, "class") || tok_e(k, "namespace") ||
                                 tok_e(k, "interface") || tok_e(k, "trait") ||
                                 tok_e(k, "record")))
        return 0;
    return k->tipo == P_NOME && nella(P, k->t + k->da, k->a - k->da, 0);
}

/* The statement [da, a) before a '{'. */
static void prima_di_graffa(Lettore *R, unsigned int da, unsigned int a, unsigned int graffa)
{
    Tok *v = R->v;
    unsigned int i, nome_i, par, chiusa;
    int typedef_si = (da < a && tok_e(&v[da], "typedef"));

    /* class, struct, union, enum, interface, namespace */
    for (i = da; i < a; i++) {
        if (tok_car(&v[i], '(')) break;
        if (e_classe_parola(R, &v[i])) {
            unsigned int k = i + 1;
            int e_enum = tok_e(&v[i], "enum"), e_ns = tok_e(&v[i], "namespace");
            int s = -1;

            if (e_enum && k < a && (tok_e(&v[k], "class") || tok_e(&v[k], "struct"))) k++;
            while (k < a && (v[k].tipo == P_PREPRO || tok_e(&v[k], "final"))) k++;
            if (e_ns) { spingi(R, A_SPAZIO, -1, 0, 0); return; }
            if (k < a && v[k].tipo == P_NOME) {
                s = aggiungi(R->ix, EXC_CLASSE, v[k].t + v[k].da, v[k].a - v[k].da, v[i].t + v[i].da,
                             "", classe_attorno(R), v[k].riga, v[k].da);
                if (s >= 0) {
                    char tipo[16];
                    unsigned int l = v[i].a - v[i].da;

                    if (l > sizeof(tipo) - 1) l = sizeof(tipo) - 1;
                    memcpy(tipo, v[i].t + v[i].da, l);
                    tipo[l] = '\0';
                    R->ix->v[s].tipo = pool_copia(R->ix, tipo, l);
                    R->ix->v[s].locale = funzione_attorno(R) != 0;
                }
                spingi(R, e_enum ? A_ENUM : A_CLASSE, s, v[k].t + v[k].da, v[k].a - v[k].da);
            } else {
                spingi(R, e_enum ? A_ENUM : A_CLASSE, -1, "", 0);
            }
            cima(R)->typedef_si = typedef_si;
            return;
        }
    }
    if (da < a && v[da].tipo == P_STRINGA) { spingi(R, A_SPAZIO, -1, 0, 0); return; }   /* never */
    if (da + 1 < a && tok_e(&v[da], "extern") && v[da + 1].tipo == P_STRINGA) {
        spingi(R, A_SPAZIO, -1, 0, 0);      /* extern "C" { */
        return;
    }

    /* a function's body */
    if (nome_funzione(R, da, a, &nome_i, &par, &chiusa) &&
        (R->famiglia == EXC_PHP || R->famiglia == EXC_HTML ||
         nome_i > da || R->famiglia == EXC_JAVA || R->prof > 1)) {
        char firma[512], rit[160], padre[96] = "";
        int s;
        unsigned int ambito_fuori = funzione_attorno(R);

        if (ambito_fuori && R->famiglia != EXC_HTML && R->famiglia != EXC_PHP) {
            /* a lambda or a local class's method: not in the outline */
            spingi(R, A_BLOCCO, -1, 0, 0);
            return;
        }
        firma_di(R, da, chiusa, firma, sizeof(firma));
        ritorno_di(R, da, nome_i, rit, sizeof(rit));
        if (R->famiglia == EXC_PHP || R->famiglia == EXC_HTML) {
            /* function nome(...): tipo { */
            rit[0] = '\0';
            if (chiusa + 2 < a && tok_car(&v[chiusa + 1], ':')) tok_testo(v, chiusa + 2, a, rit, sizeof(rit));
            if (rit[0]) {
                unsigned int l = (unsigned int)strlen(firma);

                snprintf(firma + l, sizeof(firma) - l, ": %s", rit);
            }
        }
        strncpy(padre, classe_attorno(R), sizeof(padre) - 1);
        if (nome_i >= da + 2 && tok_e(&v[nome_i - 1], "::") && v[nome_i - 2].tipo == P_NOME) {
            unsigned int l = v[nome_i - 2].a - v[nome_i - 2].da;

            if (l > sizeof(padre) - 1) l = sizeof(padre) - 1;
            memcpy(padre, v[nome_i - 2].t + v[nome_i - 2].da, l);
            padre[l] = '\0';
        }
        s = aggiungi(R->ix, EXC_FUNZIONE, v[nome_i].t + v[nome_i].da, v[nome_i].a - v[nome_i].da,
                     rit, firma, padre, v[nome_i].riga, v[nome_i].da);
        if (s >= 0 && ambito_fuori) { R->ix->v[s].locale = 1; R->ix->v[s].ambito = ambito_fuori; }
        if (s >= 0) parametri(R, par + 1, chiusa, (unsigned int)s + 1);
        spingi(R, A_FUNZIONE, s, 0, 0);
        return;
    }

    /* "int v[] = { ... }" and other initializers */
    if (da < a && R->famiglia != EXC_JAVA) {
        for (i = da; i < a; i++)
            if (tok_e(&v[i], "=")) { dichiarazione(R, da, a, 0, 0); break; }
    }
    (void)graffa;
    spingi(R, A_BLOCCO, -1, 0, 0);
}

/* The statement [da, a) before a ';' (or a ',' / '}' inside an enum). */
static void prima_di_punto(Lettore *R, unsigned int da, unsigned int a, const char *tipo_imposto,
                           int typedef_si)
{
    Tok *v = R->v;
    Ambito *am = cima(R);
    unsigned int nome_i, par, chiusa;

    if (da >= a) return;

    if (am->tipo == A_ENUM) {
        if (v[da].tipo == P_NOME) {
            int s = aggiungi(R->ix, EXC_COSTANTE, v[da].t + v[da].da, v[da].a - v[da].da,
                             am->nome, "", am->nome, v[da].riga, v[da].da);

            if (s >= 0) R->ix->v[s].locale = funzione_attorno(R) != 0;
        }
        return;
    }

    if (tok_e(&v[da], "typedef") || typedef_si) {
        /* the name is the last word outside parentheses, or the one after
         * (* in a pointer to function */
        unsigned int i, nome = a;

        for (i = da; i < a; i++) {
            if (tok_car(&v[i], '(') && i + 2 < a && e_stella(&v[i + 1]) && v[i + 2].tipo == P_NOME) {
                nome = i + 2;
                break;
            }
            if (tok_car(&v[i], '(') || tok_car(&v[i], '[')) {
                unsigned int c = chiude(v, i, a);

                i = c < a ? c : a;
                continue;
            }
            if (v[i].tipo == P_NOME) nome = i;
            if (typedef_si && tok_car(&v[i], ',') && nome < a) {
                aggiungi(R->ix, EXC_TIPO, v[nome].t + v[nome].da, v[nome].a - v[nome].da,
                         tipo_imposto ? tipo_imposto : "", "", "", v[nome].riga, v[nome].da);
                nome = a;
            }
        }
        if (nome < a && tipo_imposto && !tipo_imposto[0]) {
            /* typedef struct { ... } Nome; - the struct is Nome, and so is
             * its members' parent */
            int s = aggiungi(R->ix, EXC_CLASSE, v[nome].t + v[nome].da, v[nome].a - v[nome].da,
                             "struct", "", "", R->anon_riga, 0);
            unsigned int f;

            if (s >= 0) {
                R->ix->v[s].riga_fine = R->anon_fine;
                for (f = R->anon_da; f < R->anon_a && f < R->ix->n; f++)
                    if (!R->ix->v[f].padre[0]) R->ix->v[f].padre = R->ix->v[s].nome;
            }
            return;
        }
        if (nome < a) {
            char tipo[160];

            if (tipo_imposto) strncpy(tipo, tipo_imposto, sizeof(tipo) - 1), tipo[sizeof(tipo) - 1] = 0;
            else tok_testo(v, da + 1, nome, tipo, sizeof(tipo));
            aggiungi(R->ix, EXC_TIPO, v[nome].t + v[nome].da, v[nome].a - v[nome].da,
                     tipo, "", "", v[nome].riga, v[nome].da);
        }
        return;
    }

    if (R->famiglia == EXC_CPP && tok_e(&v[da], "using") && da + 2 < a && v[da + 1].tipo == P_NOME &&
        tok_e(&v[da + 2], "=")) {
        char tipo[160];

        tok_testo(v, da + 3, a, tipo, sizeof(tipo));
        aggiungi(R->ix, EXC_TIPO, v[da + 1].t + v[da + 1].da, v[da + 1].a - v[da + 1].da,
                 tipo, "", "", v[da + 1].riga, v[da + 1].da);
        return;
    }

    /* a prototype: type name(...) ; */
    if (!tipo_imposto && am->tipo != A_FUNZIONE && am->tipo != A_BLOCCO &&
        nome_funzione(R, da, a, &nome_i, &par, &chiusa) && nome_i > da) {
        unsigned int k;
        int c_e_uguale = 0;

        for (k = da; k < nome_i; k++) if (tok_e(&v[k], "=")) c_e_uguale = 1;
        if (!c_e_uguale) {
            char firma[512], rit[160];

            firma_di(R, da, chiusa, firma, sizeof(firma));
            ritorno_di(R, da, nome_i, rit, sizeof(rit));
            aggiungi(R->ix, EXC_PROTOTIPO, v[nome_i].t + v[nome_i].da, v[nome_i].a - v[nome_i].da,
                     rit, firma, classe_attorno(R), v[nome_i].riga, v[nome_i].da);
            return;
        }
    }

    /* PHP and JavaScript have their own declarations */
    if (R->famiglia == EXC_PHP || R->famiglia == EXC_HTML) {
        unsigned int i = da;

        if (R->famiglia == EXC_PHP && tok_e(&v[i], "define") && i + 2 < a && tok_car(&v[i + 1], '(') &&
            v[i + 2].tipo == P_STRINGA && v[i + 2].a - v[i + 2].da > 2) {
            aggiungi(R->ix, EXC_COSTANTE, v[i + 2].t + v[i + 2].da + 1, v[i + 2].a - v[i + 2].da - 2,
                     "", "", "", v[i + 2].riga, v[i + 2].da + 1);
            return;
        }
        if (R->famiglia == EXC_PHP && v[i].tipo == P_NOME &&
            (tok_e_ci(&v[i], "include") || tok_e_ci(&v[i], "require") ||
             tok_e_ci(&v[i], "include_once") || tok_e_ci(&v[i], "require_once"))) {
            unsigned int k;

            for (k = i + 1; k < a; k++)
                if (v[k].tipo == P_STRINGA && v[k].a - v[k].da > 2) {
                    incluso(R->ix, v[k].t + v[k].da + 1, v[k].a - v[k].da - 2, 0);
                    break;
                }
            return;
        }
        while (i < a && e_qualificatore(R, &v[i]) && !tok_e(&v[i], "const")) i++;
        if (i < a && (tok_e(&v[i], "const") || tok_e(&v[i], "let") || tok_e(&v[i], "var") ||
                      (R->famiglia == EXC_PHP && v[i].tipo == P_NOME && i + 1 < a &&
                       v[i + 1].tipo == P_VARIABILE && am->tipo == A_CLASSE) ||
                      (i > da && am->tipo == A_CLASSE))) {
            /* const X = 1, let a = 2, public int $x, var $y */
            int costante = tok_e(&v[i], "const");
            unsigned int k;

            if (tok_e(&v[i], "const") || tok_e(&v[i], "let") || tok_e(&v[i], "var")) i++;
            for (k = i; k < a; k++) {
                if ((v[k].tipo == P_VARIABILE || v[k].tipo == P_NOME) &&
                    (k + 1 >= a || tok_e(&v[k + 1], "=") || tok_car(&v[k + 1], ',') ||
                     tok_car(&v[k + 1], ';'))) {
                    int s = aggiungi(R->ix, costante ? EXC_COSTANTE :
                                     am->tipo == A_CLASSE ? EXC_CAMPO : EXC_VARIABILE,
                                     v[k].t + v[k].da, v[k].a - v[k].da, "", "",
                                     am->tipo == A_CLASSE ? classe_attorno(R) : "",
                                     v[k].riga, v[k].da);

                    if (s >= 0) {
                        R->ix->v[s].ambito = funzione_attorno(R);
                        R->ix->v[s].locale = R->ix->v[s].ambito != 0;
                    }
                    /* skip to the next ',' at the top */
                    while (k < a && !tok_car(&v[k], ',')) {
                        if (tok_car(&v[k], '(') || tok_car(&v[k], '[') || tok_car(&v[k], '{')) {
                            unsigned int c = chiude(v, k, a);

                            k = c < a ? c : a;
                        }
                        k++;
                    }
                }
            }
            return;
        }
        /* $x = ... : the first assignment declares it (PHP has no other way) */
        if (v[da].tipo == P_VARIABILE && da + 1 < a && tok_e(&v[da + 1], "=") &&
            !tok_e(&v[da], "$this")) {
            char tipo[96] = "";
            unsigned int f = funzione_attorno(R);
            unsigned int k, gia = 0;

            if (da + 3 < a && tok_e(&v[da + 2], "new") && v[da + 3].tipo == P_NOME)
                tok_testo(v, da + 3, da + 4, tipo, sizeof(tipo));
            for (k = 0; k < R->ix->n; k++) {
                const ExcSimbolo *s = &R->ix->v[k];

                if (s->ambito == f && s->specie == EXC_VARIABILE &&
                    strlen(s->nome) == v[da].a - v[da].da &&
                    strncmp(s->nome, v[da].t + v[da].da, v[da].a - v[da].da) == 0) { gia = 1; break; }
            }
            if (!gia) {
                int s = aggiungi(R->ix, EXC_VARIABILE, v[da].t + v[da].da, v[da].a - v[da].da,
                                 tipo, "", "", v[da].riga, v[da].da);

                if (s >= 0) { R->ix->v[s].ambito = f; R->ix->v[s].locale = f != 0; }
            }
        }
        return;
    }

    dichiarazione(R, da, a, am->tipo == A_CLASSE, tipo_imposto);
}

/* The preprocessor's line: #define, #include. Returns the next piece. */
static unsigned int prepro(Lettore *R, unsigned int i)
{
    Tok *v = R->v;
    const Tok *d = &v[i];
    unsigned int riga = d->riga, j = d->da + 1;
    unsigned int k = i + 1;

    while (j < d->a && (d->t[j] == ' ' || d->t[j] == '\t')) j++;
    if (d->a - j == 6 && strncmp(d->t + j, "define", 6) == 0 && k < R->n &&
        v[k].riga == riga && v[k].tipo == P_NOME) {
        const Tok *nm = &v[k];

        if (k + 1 < R->n && v[k + 1].riga == riga && tok_car(&v[k + 1], '(') && v[k + 1].da == nm->a) {
            unsigned int c = chiude(v, k + 1, R->n);
            char firma[256];

            if (c < R->n && v[c].riga == riga) {
                tok_testo(v, k, c + 1, firma, sizeof(firma));
                aggiungi(R->ix, EXC_MACRO, nm->t + nm->da, nm->a - nm->da, "", firma, "", riga, nm->da);
            }
        } else {
            aggiungi(R->ix, EXC_COSTANTE, nm->t + nm->da, nm->a - nm->da, "", "", "", riga, nm->da);
        }
    } else if (d->a - j == 7 && strncmp(d->t + j, "include", 7) == 0 && k < R->n && v[k].riga == riga) {
        if (v[k].tipo == P_STRINGA && v[k].a - v[k].da > 2)
            incluso(R->ix, v[k].t + v[k].da + 1, v[k].a - v[k].da - 2, 0);
        else if (tok_car(&v[k], '<') || (v[k].tipo == P_OPERATORE && v[k].t[v[k].da] == '<')) {
            /* <stdio.h>: the line's bytes between < and > */
            const char *t = v[k].t;
            unsigned int a = v[k].da + 1, b = a;

            while (t[b] && t[b] != '>') b++;
            if (t[b] == '>') incluso(R->ix, t + a, b - a, 1);
        }
    }
    /* the rest of the line, and the lines a backslash continues */
    for (;;) {
        while (k < R->n && v[k].riga == riga) k++;
        {
            const char *t = d->t;
            unsigned int l;

            if (k > 0 && v[k - 1].riga == riga) t = v[k - 1].t;
            l = (unsigned int)strlen(t);
            while (l > 0 && (t[l - 1] == ' ' || t[l - 1] == '\t' || t[l - 1] == '\r')) l--;
            if (l > 0 && t[l - 1] == '\\' && k < R->n) { riga = v[k].riga; continue; }
        }
        break;
    }
    return k;
}

static void leggi_graffe(ExcIndice *ix, const Lingua *L, int famiglia, Tok *v, unsigned int n)
{
    Lettore R;
    unsigned int i = 0, st = 0;     /* st: where the current statement started */
    const char *tipo_dopo = 0;      /* after "} " of a struct: its declarators */
    char tipo_buf[128];
    int typedef_dopo = 0;

    memset(&R, 0, sizeof(R));
    R.ix = ix;
    R.L = L;
    R.v = v;
    R.n = n;
    R.famiglia = famiglia;
    R.pila_posti = 32;
    R.pila = (Ambito *)malloc(R.pila_posti * sizeof(Ambito));
    if (!R.pila) return;
    spingi(&R, A_FILE, -1, 0, 0);

    while (i < n) {
        Tok *k = &v[i];

        if (k->tipo == P_PREPRO) {
            if (k->t[k->da] == '#' && L->cancelletto) {
                i = prepro(&R, i);
                if (st < i && st >= i - 1) st = i;
                if (st < i) st = i;
                continue;
            }
            /* @Annotation(...) and #[attr]: not part of what follows */
            {
                unsigned int inizio = i;

                i++;
                if (i < n && tok_car(&v[i], '(') && v[i].riga == k->riga && v[i].da == k->a) {
                    unsigned int c = chiude(v, i, n);

                    i = c < n ? c + 1 : n;
                }
                if (st == inizio) st = i;
            }
            continue;
        }

        if (tok_car(k, '(') || tok_car(k, '[')) {
            unsigned int c = chiude(v, i, n);

            /* a statement never ends inside parentheses (for (;;)) - but a
             * lambda's or initializer's '{' inside them is not a scope */
            i = c < n ? c + 1 : n;
            continue;
        }

        if (tok_car(k, '{')) {
            if (cima(&R)->tipo == A_ENUM) { i++; continue; }
            prima_di_graffa(&R, st, i, i);
            i++;
            st = i;
            tipo_dopo = 0;
            continue;
        }

        if (tok_car(k, '}')) {
            Ambito am;

            if (R.prof <= 1) { i++; st = i; continue; }
            if (cima(&R)->tipo == A_ENUM) prima_di_punto(&R, st, i, 0, 0);
            am = *cima(&R);
            if (am.simbolo >= 0 && (unsigned int)am.simbolo < ix->n)
                ix->v[am.simbolo].riga_fine = k->riga;
            R.prof--;
            i++;
            st = i;
            tipo_dopo = 0;
            typedef_dopo = 0;
            if (am.tipo == A_CLASSE || am.tipo == A_ENUM) {
                /* "} nome;" after a struct: variables of it, or typedef names */
                if (am.nome[0] || am.typedef_si) {
                    snprintf(tipo_buf, sizeof(tipo_buf), "%s", am.nome);
                    tipo_dopo = tipo_buf;
                    typedef_dopo = am.typedef_si;
                    R.anon_da = am.primo;
                    R.anon_a = ix->n;
                    R.anon_riga = R.anon_fine = k->riga;
                    {
                        /* the line of the "struct {" */
                        unsigned int f;

                        for (f = st; f > 0 && R.anon_riga == k->riga; f--)
                            if (tok_e(&v[f - 1], "struct") || tok_e(&v[f - 1], "union")) R.anon_riga = v[f - 1].riga;
                    }
                }
            }
            continue;
        }

        if (tok_car(k, ';') || (cima(&R)->tipo == A_ENUM && tok_car(k, ','))) {
            prima_di_punto(&R, st, i, tipo_dopo, typedef_dopo);
            i++;
            st = i;
            tipo_dopo = 0;
            typedef_dopo = 0;
            continue;
        }

        /* "public:" in a C++ class starts a new statement */
        if (k->tipo == P_OPERATORE && tok_e(k, ":") && i == st + 1 &&
            (tok_e(&v[st], "public") || tok_e(&v[st], "private") || tok_e(&v[st], "protected") ||
             tok_e(&v[st], "signals") || tok_e(&v[st], "slots"))) {
            i++;
            st = i;
            continue;
        }
        i++;
    }

    free(R.pila);
}

/* ------------------------------------------------------------------------- */
/* Rust                                                                       */
/* ------------------------------------------------------------------------- */
static void leggi_rust(ExcIndice *ix, const Lingua *L, Tok *v, unsigned int n)
{
    Lettore R;
    unsigned int i = 0;
    char padre_impl[96] = "";

    memset(&R, 0, sizeof(R));
    R.ix = ix;
    R.L = L;
    R.v = v;
    R.n = n;
    R.famiglia = EXC_RUST;
    R.pila_posti = 32;
    R.pila = (Ambito *)malloc(R.pila_posti * sizeof(Ambito));
    if (!R.pila) return;
    spingi(&R, A_FILE, -1, 0, 0);

    while (i < n) {
        Tok *k = &v[i];

        if (k->tipo == P_PREPRO) { i++; continue; }
        if (tok_car(k, '{')) { spingi(&R, A_BLOCCO, -1, 0, 0); i++; continue; }
        if (tok_car(k, '}')) {
            if (R.prof > 1) {
                Ambito am = *cima(&R);

                if (am.simbolo >= 0 && (unsigned int)am.simbolo < ix->n) ix->v[am.simbolo].riga_fine = k->riga;
                R.prof--;
                if (am.tipo == A_SPAZIO && am.nome[0] == '@') padre_impl[0] = '\0';
            }
            i++;
            continue;
        }
        if (k->tipo != P_NOME) { i++; continue; }

        if (tok_e(k, "fn") && i + 1 < n && v[i + 1].tipo == P_NOME) {
            unsigned int nm = i + 1, p = nm + 1, c, f;
            char firma[512], rit[160] = "";
            unsigned int ambito = funzione_attorno(&R);
            const char *padre = cima(&R)->tipo == A_CLASSE ? cima(&R)->nome : padre_impl;
            int s;

            if (p < n && v[p].tipo == P_OPERATORE && v[p].t[v[p].da] == '<') {
                c = chiude(v, p, n);
                p = c < n ? c + 1 : n;
            }
            if (p >= n || !tok_car(&v[p], '(')) { i++; continue; }
            c = chiude(v, p, n);
            if (c >= n) break;
            f = c + 1;
            if (f < n && tok_e(&v[f], "->")) {
                unsigned int g = f + 1;

                while (g < n && !tok_car(&v[g], '{') && !tok_car(&v[g], ';') && !tok_e(&v[g], "where")) g++;
                tok_testo(v, f + 1, g, rit, sizeof(rit));
                f = g;
            }
            while (f < n && !tok_car(&v[f], '{') && !tok_car(&v[f], ';')) f++;
            tok_testo(v, i, c + 1, firma, sizeof(firma));
            if (rit[0]) {
                unsigned int l = (unsigned int)strlen(firma);

                snprintf(firma + l, sizeof(firma) - l, " -> %s", rit);
            }
            s = aggiungi(ix, (f < n && tok_car(&v[f], '{')) ? EXC_FUNZIONE : EXC_PROTOTIPO,
                         v[nm].t + v[nm].da, v[nm].a - v[nm].da, rit, firma, padre,
                         v[nm].riga, v[nm].da);
            if (s >= 0 && ambito) { ix->v[s].locale = 1; ix->v[s].ambito = ambito; }
            if (s >= 0) {
                /* the parameters: name: Type, &self... */
                unsigned int g = p + 1;

                while (g < c) {
                    unsigned int h = g;

                    while (h < c && !tok_car(&v[h], ',')) {
                        if (tok_car(&v[h], '(') || tok_car(&v[h], '[') ||
                            (v[h].tipo == P_OPERATORE && v[h].t[v[h].da] == '<')) {
                            unsigned int cc = chiude(v, h, c);

                            h = cc < c ? cc + 1 : c;
                            continue;
                        }
                        h++;
                    }
                    {
                        unsigned int q = g;

                        if (q < h && tok_e(&v[q], "mut")) q++;
                        if (q + 1 < h && v[q].tipo == P_NOME && tok_car(&v[q + 1], ':')) {
                            char tipo[160];
                            int ps;

                            tok_testo(v, q + 2, h, tipo, sizeof(tipo));
                            ps = aggiungi(ix, (tipo[0] == '&' || tipo[0] == '*') ? EXC_PUNTATORE : EXC_VARIABILE,
                                          v[q].t + v[q].da, v[q].a - v[q].da, tipo, "", "",
                                          v[q].riga, v[q].da);
                            if (ps >= 0) { ix->v[ps].locale = 1; ix->v[ps].ambito = (unsigned int)s + 1; }
                        }
                    }
                    g = h + 1;
                }
            }
            if (f < n && tok_car(&v[f], '{')) {
                spingi(&R, A_FUNZIONE, s, 0, 0);
                i = f + 1;
            } else {
                i = f + 1;
            }
            continue;
        }

        if ((tok_e(k, "struct") || tok_e(k, "enum") || tok_e(k, "trait") || tok_e(k, "union")) &&
            i + 1 < n && v[i + 1].tipo == P_NOME) {
            unsigned int nm = i + 1, f = nm + 1;
            int e_enum = tok_e(k, "enum");
            int s = aggiungi(ix, EXC_CLASSE, v[nm].t + v[nm].da, v[nm].a - v[nm].da,
                             k->t + k->da, "", "", v[nm].riga, v[nm].da);

            if (s >= 0) {
                ix->v[s].tipo = pool_copia(ix, k->t + k->da, k->a - k->da);
                ix->v[s].locale = funzione_attorno(&R) != 0;
            }
            while (f < n && !tok_car(&v[f], '{') && !tok_car(&v[f], ';') && !tok_car(&v[f], '(')) f++;
            if (f < n && tok_car(&v[f], '{') && !tok_e(k, "trait")) {
                unsigned int c = chiude(v, f, n), g = f + 1;

                /* fields "name: Type," or variants "Name," "Name(..)," "Name {..}," */
                while (g < c) {
                    unsigned int h = g, q = g;

                    while (h < c && !tok_car(&v[h], ',')) {
                        if (tok_car(&v[h], '(') || tok_car(&v[h], '[') || tok_car(&v[h], '{') ||
                            (v[h].tipo == P_OPERATORE && v[h].t[v[h].da] == '<')) {
                            unsigned int cc = chiude(v, h, c);

                            h = cc < c ? cc + 1 : c;
                            continue;
                        }
                        h++;
                    }
                    while (q < h && (v[q].tipo == P_PREPRO || tok_e(&v[q], "pub"))) {
                        q++;
                        if (q < h && tok_car(&v[q], '(')) { unsigned int cc = chiude(v, q, h); q = cc < h ? cc + 1 : h; }
                    }
                    if (q < h && v[q].tipo == P_NOME) {
                        if (e_enum) {
                            aggiungi(ix, EXC_COSTANTE, v[q].t + v[q].da, v[q].a - v[q].da,
                                     "", "", s >= 0 ? ix->v[s].nome : "", v[q].riga, v[q].da);
                        } else if (q + 1 < h && tok_car(&v[q + 1], ':')) {
                            char tipo[160];

                            tok_testo(v, q + 2, h, tipo, sizeof(tipo));
                            aggiungi(ix, EXC_CAMPO, v[q].t + v[q].da, v[q].a - v[q].da, tipo, "",
                                     s >= 0 ? ix->v[s].nome : "", v[q].riga, v[q].da);
                        }
                    }
                    g = h + 1;
                }
                if (s >= 0 && c < n) ix->v[s].riga_fine = v[c].riga;
                i = c < n ? c + 1 : n;
                continue;
            }
            if (f < n && tok_car(&v[f], '{')) {         /* a trait's body: its methods */
                spingi(&R, A_CLASSE, s, v[nm].t + v[nm].da, v[nm].a - v[nm].da);
                i = f + 1;
                continue;
            }
            i = f;
            continue;
        }

        if (tok_e(k, "impl")) {
            /* impl<T> Trait for Tipo<T> { : the methods' parent is Tipo */
            unsigned int f = i + 1, ult = 0;

            while (f < n && !tok_car(&v[f], '{')) {
                if (v[f].tipo == P_OPERATORE && v[f].t[v[f].da] == '<') {
                    unsigned int c = chiude(v, f, n);

                    f = c < n ? c + 1 : n;
                    continue;
                }
                if (v[f].tipo == P_NOME && !tok_e(&v[f], "for") && !tok_e(&v[f], "where")) ult = f;
                if (tok_e(&v[f], "where")) break;
                f++;
            }
            while (f < n && !tok_car(&v[f], '{')) f++;
            if (f >= n) break;
            if (ult) {
                unsigned int l = v[ult].a - v[ult].da;

                if (l > sizeof(padre_impl) - 1) l = sizeof(padre_impl) - 1;
                memcpy(padre_impl, v[ult].t + v[ult].da, l);
                padre_impl[l] = '\0';
            }
            spingi(&R, A_SPAZIO, -1, "@", 1);
            i = f + 1;
            continue;
        }

        if ((tok_e(k, "const") || tok_e(k, "static")) && i + 1 < n) {
            unsigned int nm = i + 1;

            if (tok_e(&v[nm], "mut")) nm++;
            if (nm + 1 < n && v[nm].tipo == P_NOME && tok_car(&v[nm + 1], ':')) {
                unsigned int f = nm + 2;
                char tipo[160];
                int s;

                while (f < n && !tok_e(&v[f], "=") && !tok_car(&v[f], ';')) f++;
                tok_testo(v, nm + 2, f, tipo, sizeof(tipo));
                s = aggiungi(ix, tok_e(k, "const") ? EXC_COSTANTE : EXC_VARIABILE,
                             v[nm].t + v[nm].da, v[nm].a - v[nm].da, tipo, "", "", v[nm].riga, v[nm].da);
                if (s >= 0) { ix->v[s].ambito = funzione_attorno(&R); ix->v[s].locale = ix->v[s].ambito != 0; }
                i = f;
                continue;
            }
        }

        if (tok_e(k, "let") && i + 1 < n) {
            unsigned int nm = i + 1;

            if (tok_e(&v[nm], "mut")) nm++;
            if (nm < n && v[nm].tipo == P_NOME) {
                char tipo[160] = "";
                unsigned int f = nm + 1;
                int s;

                if (f < n && tok_car(&v[f], ':')) {
                    unsigned int g = f + 1;

                    while (g < n && !tok_e(&v[g], "=") && !tok_car(&v[g], ';')) g++;
                    tok_testo(v, f + 1, g, tipo, sizeof(tipo));
                } else if (f + 2 < n && tok_e(&v[f], "=") && v[f + 1].tipo == P_NOME &&
                           (tok_e(&v[f + 2], "::") || tok_car(&v[f + 2], '{'))) {
                    tok_testo(v, f + 1, f + 2, tipo, sizeof(tipo));     /* Tipo::new() */
                }
                s = aggiungi(ix, (tipo[0] == '&' || tipo[0] == '*') ? EXC_PUNTATORE : EXC_VARIABILE,
                             v[nm].t + v[nm].da, v[nm].a - v[nm].da, tipo, "", "", v[nm].riga, v[nm].da);
                if (s >= 0) { ix->v[s].ambito = funzione_attorno(&R); ix->v[s].locale = ix->v[s].ambito != 0; }
            }
            i = nm + 1;
            continue;
        }

        if (tok_e(k, "type") && i + 2 < n && v[i + 1].tipo == P_NOME) {
            unsigned int f = i + 2;
            char tipo[160] = "";

            while (f < n && !tok_e(&v[f], "=") && !tok_car(&v[f], ';')) f++;
            if (f < n && tok_e(&v[f], "=")) {
                unsigned int g = f + 1;

                while (g < n && !tok_car(&v[g], ';')) g++;
                tok_testo(v, f + 1, g, tipo, sizeof(tipo));
            }
            aggiungi(ix, EXC_TIPO, v[i + 1].t + v[i + 1].da, v[i + 1].a - v[i + 1].da, tipo, "", "",
                     v[i + 1].riga, v[i + 1].da);
            i += 2;
            continue;
        }

        if (tok_e(k, "mod") && i + 1 < n && v[i + 1].tipo == P_NOME) {
            if (i + 2 < n && tok_car(&v[i + 2], ';')) {
                char nome[200];

                snprintf(nome, sizeof(nome), "%.*s.rs", (int)(v[i + 1].a - v[i + 1].da), v[i + 1].t + v[i + 1].da);
                incluso(ix, nome, (unsigned int)strlen(nome), 0);
                snprintf(nome, sizeof(nome), "%.*s/mod.rs", (int)(v[i + 1].a - v[i + 1].da), v[i + 1].t + v[i + 1].da);
                incluso(ix, nome, (unsigned int)strlen(nome), 0);
                i += 3;
                continue;
            }
            if (i + 2 < n && tok_car(&v[i + 2], '{')) {
                spingi(&R, A_SPAZIO, -1, 0, 0);
                i += 3;
                continue;
            }
        }

        if (tok_e(k, "macro_rules") && i + 2 < n && v[i + 2].tipo == P_NOME) {
            char firma[128];

            snprintf(firma, sizeof(firma), "%.*s!(...)", (int)(v[i + 2].a - v[i + 2].da), v[i + 2].t + v[i + 2].da);
            aggiungi(ix, EXC_MACRO, v[i + 2].t + v[i + 2].da, v[i + 2].a - v[i + 2].da, "", firma, "",
                     v[i + 2].riga, v[i + 2].da);
            i += 3;
            continue;
        }
        i++;
    }
    free(R.pila);
}

/* ------------------------------------------------------------------------- */
/* FreeBASIC                                                                  */
/* ------------------------------------------------------------------------- */
/* The type after "As": "Integer", "Integer Ptr", "Punto Ptr Ptr"; *ptr gets
 * 1 for a pointer. Returns the piece after the type. */
static unsigned int fb_tipo(Tok *v, unsigned int i, unsigned int a, char *out, unsigned int max,
                            int *ptr)
{
    unsigned int da = i;

    *ptr = 0;
    out[0] = '\0';
    /* [Const] Nome[.Nome] [* 20] [Const] [Ptr|Pointer]... - one name, then
     * only the words that make it a pointer: "As Double a, b" ends at Double */
    if (i < a && tok_e_ci(&v[i], "const")) i++;
    if (i < a && v[i].tipo == P_NOME) {
        i++;
        while (i + 1 < a && tok_car(&v[i], '.') && v[i + 1].tipo == P_NOME) i += 2;
    }
    if (i + 1 < a && tok_e(&v[i], "*") && v[i + 1].tipo == P_NUMERO) i += 2;   /* ZString * 20 */
    while (i < a && (tok_e_ci(&v[i], "ptr") || tok_e_ci(&v[i], "pointer") || tok_e_ci(&v[i], "const"))) {
        if (!tok_e_ci(&v[i], "const")) *ptr = 1;
        i++;
    }
    tok_testo(v, da, i, out, max);
    return i;
}

static void fb_parametri(ExcIndice *ix, Tok *v, unsigned int da, unsigned int a, unsigned int ambito)
{
    unsigned int i = da;

    while (i < a) {
        unsigned int f = i, q = i;

        while (f < a && !tok_car(&v[f], ',')) {
            if (tok_car(&v[f], '(')) { unsigned int c = chiude(v, f, a); f = c < a ? c + 1 : a; continue; }
            f++;
        }
        while (q < f && (tok_e_ci(&v[q], "byval") || tok_e_ci(&v[q], "byref") ||
                         tok_e_ci(&v[q], "optional") || tok_e_ci(&v[q], "const"))) q++;
        if (q < f && v[q].tipo == P_NOME) {
            unsigned int nm = q, k = q + 1;
            char tipo[128] = "";
            int ptr = 0, s;

            if (k < f && tok_car(&v[k], '(')) { unsigned int c = chiude(v, k, f); k = c < f ? c + 1 : f; }
            if (k < f && tok_e_ci(&v[k], "as")) fb_tipo(v, k + 1, f, tipo, sizeof(tipo), &ptr);
            s = aggiungi(ix, ptr ? EXC_PUNTATORE : EXC_VARIABILE, v[nm].t + v[nm].da, v[nm].a - v[nm].da,
                         tipo, "", "", v[nm].riga, v[nm].da);
            if (s >= 0) { ix->v[s].locale = 1; ix->v[s].ambito = ambito; }
        }
        i = f + 1;
    }
}

static void leggi_basic(ExcIndice *ix, Tok *v, unsigned int n)
{
    unsigned int i = 0;
    int funz = -1;                  /* the Sub/Function we are in */
    int tipo_s = -1;                /* the Type we are in */
    char tipo_nome[96] = "";
    int in_enum = 0;
    char enum_nome[96] = "";

    while (i < n) {
        /* one statement: up to the end of the line (unless _ continues it) or ':' */
        unsigned int a = i, riga = v[i].riga, k;

        while (a < n) {
            if (v[a].riga != riga) {
                if (a > i && tok_e(&v[a - 1], "_")) { riga = v[a].riga; continue; }
                break;
            }
            if (tok_car(&v[a], ':') && v[a].tipo == P_OPERATORE) break;
            a++;
        }
        k = i;

        if (v[k].tipo == P_PREPRO) {
            /* #define, #include, #macro */
            const Tok *d = &v[k];
            unsigned int j = d->da + 1;

            while (j < d->a && (d->t[j] == ' ' || d->t[j] == '\t')) j++;
            if (d->a - j == 6 && strncasecmp(d->t + j, "define", 6) == 0 && k + 1 < a && v[k + 1].tipo == P_NOME) {
                const Tok *nm = &v[k + 1];

                if (k + 2 < a && tok_car(&v[k + 2], '(') && v[k + 2].da == nm->a) {
                    char firma[256];
                    unsigned int c = chiude(v, k + 2, a);

                    tok_testo(v, k + 1, c < a ? c + 1 : a, firma, sizeof(firma));
                    aggiungi(ix, EXC_MACRO, nm->t + nm->da, nm->a - nm->da, "", firma, "", nm->riga, nm->da);
                } else {
                    aggiungi(ix, EXC_COSTANTE, nm->t + nm->da, nm->a - nm->da, "", "", "", nm->riga, nm->da);
                }
            } else if (d->a - j == 5 && strncasecmp(d->t + j, "macro", 5) == 0 && k + 1 < a && v[k + 1].tipo == P_NOME) {
                char firma[256];

                tok_testo(v, k + 1, a, firma, sizeof(firma));
                aggiungi(ix, EXC_MACRO, v[k + 1].t + v[k + 1].da, v[k + 1].a - v[k + 1].da, "", firma, "",
                         v[k + 1].riga, v[k + 1].da);
            } else if (d->a - j == 7 && strncasecmp(d->t + j, "include", 7) == 0) {
                unsigned int q;

                for (q = k + 1; q < a; q++)
                    if (v[q].tipo == P_STRINGA && v[q].a - v[q].da > 2) {
                        incluso(ix, v[q].t + v[q].da + 1, v[q].a - v[q].da - 2, 0);
                        break;
                    }
            }
            i = (a < n && tok_car(&v[a], ':')) ? a + 1 : a;
            continue;
        }

        while (k < a && (tok_e_ci(&v[k], "public") || tok_e_ci(&v[k], "private") ||
                         tok_e_ci(&v[k], "protected") || tok_e_ci(&v[k], "static") ||
                         tok_e_ci(&v[k], "virtual") || tok_e_ci(&v[k], "abstract"))) k++;

        if (k < a && tok_e_ci(&v[k], "end")) {
            if (k + 1 < a && (tok_e_ci(&v[k + 1], "sub") || tok_e_ci(&v[k + 1], "function") ||
                              tok_e_ci(&v[k + 1], "constructor") || tok_e_ci(&v[k + 1], "destructor") ||
                              tok_e_ci(&v[k + 1], "property") || tok_e_ci(&v[k + 1], "operator"))) {
                if (funz >= 0 && (unsigned int)funz < ix->n) ix->v[funz].riga_fine = v[k].riga;
                funz = -1;
            } else if (k + 1 < a && (tok_e_ci(&v[k + 1], "type") || tok_e_ci(&v[k + 1], "union") ||
                                     tok_e_ci(&v[k + 1], "class"))) {
                if (tipo_s >= 0 && (unsigned int)tipo_s < ix->n) ix->v[tipo_s].riga_fine = v[k].riga;
                tipo_s = -1;
                tipo_nome[0] = '\0';
            } else if (k + 1 < a && tok_e_ci(&v[k + 1], "enum")) {
                in_enum = 0;
            }
        } else if (in_enum) {
            /* A, B = 2, C */
            unsigned int q = k;

            while (q < a) {
                if (v[q].tipo == P_NOME)
                    aggiungi(ix, EXC_COSTANTE, v[q].t + v[q].da, v[q].a - v[q].da, enum_nome, "",
                             enum_nome, v[q].riga, v[q].da);
                while (q < a && !tok_car(&v[q], ',')) q++;
                q++;
            }
        } else if (k < a && (tok_e_ci(&v[k], "sub") || tok_e_ci(&v[k], "function") ||
                             tok_e_ci(&v[k], "constructor") || tok_e_ci(&v[k], "destructor") ||
                             tok_e_ci(&v[k], "property") || tok_e_ci(&v[k], "operator") ||
                             tok_e_ci(&v[k], "declare")) &&
                   !(k + 1 < a && tok_e(&v[k + 1], "="))) {
            int dichiara = tok_e_ci(&v[k], "declare");
            unsigned int q = dichiara ? k + 1 : k;
            unsigned int nm, par = a, c = a;
            char firma[512], tipo[128] = "", padre[96] = "";
            int ptr = 0, s;

            nm = q + 1;
            if (nm >= a || v[nm].tipo != P_NOME) {
                /* Constructor/Destructor of a Type, inside it: the type's name */
                if (tipo_s >= 0) nm = q;
                else { i = a; continue; }
            }
            /* Sub Tipo.nome */
            if (nm + 2 < a && tok_car(&v[nm + 1], '.') && v[nm + 2].tipo == P_NOME) {
                unsigned int l = v[nm].a - v[nm].da;

                if (l > sizeof(padre) - 1) l = sizeof(padre) - 1;
                memcpy(padre, v[nm].t + v[nm].da, l);
                padre[l] = '\0';
                nm += 2;
            } else if (tipo_s >= 0) {
                strncpy(padre, tipo_nome, sizeof(padre) - 1);
            }
            for (par = nm + 1; par < a && !tok_car(&v[par], '('); par++)
                if (tok_e_ci(&v[par], "as")) break;
            if (par < a && tok_car(&v[par], '(')) c = chiude(v, par, a);
            {
                unsigned int dopo = c < a ? c + 1 : par;

                if (dopo < a && tok_e_ci(&v[dopo], "as")) fb_tipo(v, dopo + 1, a, tipo, sizeof(tipo), &ptr);
            }
            tok_testo(v, q, a, firma, sizeof(firma));
            s = aggiungi(ix, (dichiara || tipo_s >= 0) ? EXC_PROTOTIPO : EXC_FUNZIONE,
                         v[nm].t + v[nm].da, v[nm].a - v[nm].da, tipo, firma, padre, v[nm].riga, v[nm].da);
            if (s >= 0 && !dichiara && tipo_s < 0) {
                funz = s;
                if (c < a) fb_parametri(ix, v, par + 1, c, (unsigned int)s + 1);
            }
        } else if (k < a && (tok_e_ci(&v[k], "type") || tok_e_ci(&v[k], "union") ||
                             tok_e_ci(&v[k], "class")) && k + 1 < a && v[k + 1].tipo == P_NOME) {
            if (k + 2 < a && tok_e_ci(&v[k + 2], "as")) {
                char tipo[128];
                int ptr;

                fb_tipo(v, k + 3, a, tipo, sizeof(tipo), &ptr);
                aggiungi(ix, EXC_TIPO, v[k + 1].t + v[k + 1].da, v[k + 1].a - v[k + 1].da, tipo, "", "",
                         v[k + 1].riga, v[k + 1].da);
            } else {
                unsigned int l = v[k + 1].a - v[k + 1].da;

                tipo_s = aggiungi(ix, EXC_CLASSE, v[k + 1].t + v[k + 1].da, l, "Type", "", "",
                                  v[k + 1].riga, v[k + 1].da);
                if (l > sizeof(tipo_nome) - 1) l = sizeof(tipo_nome) - 1;
                memcpy(tipo_nome, v[k + 1].t + v[k + 1].da, l);
                tipo_nome[l] = '\0';
            }
        } else if (k < a && tok_e_ci(&v[k], "enum")) {
            in_enum = 1;
            enum_nome[0] = '\0';
            if (k + 1 < a && v[k + 1].tipo == P_NOME) {
                unsigned int l = v[k + 1].a - v[k + 1].da;

                aggiungi(ix, EXC_CLASSE, v[k + 1].t + v[k + 1].da, l, "Enum", "", "", v[k + 1].riga, v[k + 1].da);
                if (l > sizeof(enum_nome) - 1) l = sizeof(enum_nome) - 1;
                memcpy(enum_nome, v[k + 1].t + v[k + 1].da, l);
                enum_nome[l] = '\0';
            }
        } else if (k < a && tok_e_ci(&v[k], "const")) {
            unsigned int q = k + 1;

            while (q < a) {
                if (v[q].tipo == P_NOME) {
                    char tipo[128] = "";
                    int ptr;

                    if (q + 1 < a && tok_e_ci(&v[q + 1], "as")) fb_tipo(v, q + 2, a, tipo, sizeof(tipo), &ptr);
                    aggiungi(ix, EXC_COSTANTE, v[q].t + v[q].da, v[q].a - v[q].da, tipo, "", "",
                             v[q].riga, v[q].da);
                }
                while (q < a && !tok_car(&v[q], ',')) {
                    if (tok_car(&v[q], '(')) { unsigned int c = chiude(v, q, a); q = c < a ? c : a; }
                    q++;
                }
                q++;
            }
        } else if (k < a && (tok_e_ci(&v[k], "dim") || tok_e_ci(&v[k], "redim") ||
                             tok_e_ci(&v[k], "common") || tok_e_ci(&v[k], "var") ||
                             (k > i && tok_e_ci(&v[k - 1], "static")) ||
                             (tipo_s >= 0 && v[k].tipo == P_NOME) ||
                             (tipo_s >= 0 && tok_e_ci(&v[k], "as")))) {
            /* Dim a As T, b As T  /  Dim As T a, b  /  Var a = 1  / a As T inside Type */
            unsigned int q = k;
            char tipo_tutti[128] = "";
            int ptr_tutti = 0, e_var = tok_e_ci(&v[k], "var");
            int campo = (tipo_s >= 0 && funz < 0);

            if (tok_e_ci(&v[q], "dim") || tok_e_ci(&v[q], "redim") || tok_e_ci(&v[q], "common") ||
                tok_e_ci(&v[q], "var")) q++;
            while (q < a && (tok_e_ci(&v[q], "shared") || tok_e_ci(&v[q], "preserve") ||
                             tok_e_ci(&v[q], "byref"))) q++;
            if (q < a && tok_e_ci(&v[q], "as")) q = fb_tipo(v, q + 1, a, tipo_tutti, sizeof(tipo_tutti), &ptr_tutti);
            while (q < a) {
                if (v[q].tipo == P_NOME && !tok_e_ci(&v[q], "declare")) {
                    unsigned int nm = q, r2 = q + 1;
                    char tipo[128];
                    int ptr = ptr_tutti, s;

                    strncpy(tipo, tipo_tutti, sizeof(tipo) - 1);
                    tipo[sizeof(tipo) - 1] = '\0';
                    if (r2 < a && tok_car(&v[r2], '(')) { unsigned int c = chiude(v, r2, a); r2 = c < a ? c + 1 : a; }
                    if (r2 < a && tok_e_ci(&v[r2], "as")) r2 = fb_tipo(v, r2 + 1, a, tipo, sizeof(tipo), &ptr);
                    if (e_var && r2 + 2 < a && tok_e(&v[r2], "=") && tok_e_ci(&v[r2 + 1], "new"))
                        tok_testo(v, r2 + 2, r2 + 3, tipo, sizeof(tipo));
                    s = aggiungi(ix, campo ? EXC_CAMPO : ptr ? EXC_PUNTATORE : EXC_VARIABILE,
                                 v[nm].t + v[nm].da, v[nm].a - v[nm].da, tipo, "", campo ? tipo_nome : "",
                                 v[nm].riga, v[nm].da);
                    if (s >= 0 && funz >= 0) { ix->v[s].locale = 1; ix->v[s].ambito = (unsigned int)funz + 1; }
                    q = r2;
                }
                while (q < a && !tok_car(&v[q], ',')) {
                    if (tok_car(&v[q], '(')) { unsigned int c = chiude(v, q, a); q = c < a ? c : a; }
                    q++;
                }
                q++;
            }
        } else if (k < a && tok_e_ci(&v[k], "namespace")) {
            /* transparent */
        }
        i = (a < n && tok_car(&v[a], ':')) ? a + 1 : a;
        if (i == k && i < n) i++;
    }
}

/* ------------------------------------------------------------------------- */
/* HTML: ids and classes, and the pieces that are PHP or JavaScript           */
/* ------------------------------------------------------------------------- */
static void leggi_html(ExcIndice *ix, const char *const *righe, unsigned int n, int php)
{
    ExcColora c = { php ? EXC_PHP : EXC_HTML, 0 };
    unsigned int r, stato = 0, posti = 256;
    unsigned char *ruoli = (unsigned char *)malloc(posti), *zona = (unsigned char *)malloc(posti);
    char **pezzi_php = (char **)malloc(n ? n * sizeof(char *) : 1);
    char **pezzi_js  = (char **)malloc(n ? n * sizeof(char *) : 1);
    int c_e_php = 0, c_e_js = 0;

    if (!ruoli || !zona || !pezzi_php || !pezzi_js) goto via;
    memset(pezzi_php, 0, n * sizeof(char *));
    memset(pezzi_js, 0, n * sizeof(char *));

    for (r = 0; r < n; r++) {
        const char *t = righe[r] ? righe[r] : "";
        unsigned int l = (unsigned int)strlen(t), j;

        if (l + 1 > posti) {
            unsigned char *a, *b;

            while (l + 1 > posti) posti *= 2;
            a = (unsigned char *)realloc(ruoli, posti);
            if (a) ruoli = a;
            b = (unsigned char *)realloc(zona, posti);
            if (b) zona = b;
            if (!a || !b) goto via;
        }
        memset(ruoli, EX_CODE_NORMAL, l + 1);
        memset(zona, Z_HTML, l + 1);
        stato = colora_html(&c, t, ruoli, stato, php, zona);

        /* the page's copies with only PHP or only JavaScript, same columns */
        pezzi_php[r] = (char *)malloc(l + 1);
        pezzi_js[r]  = (char *)malloc(l + 1);
        if (!pezzi_php[r] || !pezzi_js[r]) goto via;
        for (j = 0; j < l; j++) {
            pezzi_php[r][j] = zona[j] == Z_PHP ? t[j] : ' ';
            pezzi_js[r][j]  = zona[j] == Z_SCRIPT ? t[j] : ' ';
            if (zona[j] == Z_PHP) c_e_php = 1;
            if (zona[j] == Z_SCRIPT) c_e_js = 1;
        }
        pezzi_php[r][l] = pezzi_js[r][l] = '\0';

        /* id="..." and class="a b" */
        for (j = 0; j < l; j++) {
            unsigned int e, q;
            int e_id;

            if (zona[j] != Z_HTML || ruoli[j] != EX_CODE_ATTRIBUTE || (j > 0 && ruoli[j - 1] == EX_CODE_ATTRIBUTE))
                continue;
            e = j;
            while (e < l && ruoli[e] == EX_CODE_ATTRIBUTE) e++;
            e_id = (e - j == 2 && strncasecmp(t + j, "id", 2) == 0);
            if (!e_id && !(e - j == 5 && strncasecmp(t + j, "class", 5) == 0)) continue;
            q = e;
            while (q < l && (t[q] == ' ' || t[q] == '=')) q++;
            if (q >= l || (t[q] != '"' && t[q] != '\'')) continue;
            {
                char qq = t[q];
                unsigned int f = q + 1, w = f;

                while (f < l && t[f] != qq) f++;
                while (w < f) {
                    unsigned int s = w;

                    while (w < f && t[w] != ' ') w++;
                    if (w > s && !memchr(t + s, '<', w - s)) {
                        if (e_id) aggiungi(ix, EXC_VARIABILE, t + s, w - s, "id", "", "", r, s);
                        else {
                            unsigned int k;
                            int gia = 0;

                            for (k = 0; k < ix->n; k++)
                                if (ix->v[k].specie == EXC_CLASSE && strlen(ix->v[k].nome) == w - s &&
                                    strncmp(ix->v[k].nome, t + s, w - s) == 0) { gia = 1; break; }
                            if (!gia) aggiungi(ix, EXC_CLASSE, t + s, w - s, "class", "", "", r, s);
                        }
                        parola(ix, t + s, w - s);
                    }
                    while (w < f && t[w] == ' ') w++;
                }
            }
        }
    }

    if (c_e_php) {
        Toks T = { 0, 0, 0 };

        if (toks_fai(ix, lingua_di(EXC_PHP), (const char *const *)pezzi_php, n, &T, 1))
            leggi_graffe(ix, lingua_di(EXC_PHP), EXC_PHP, T.v, T.n);
        free(T.v);
    }
    if (c_e_js) {
        Toks T = { 0, 0, 0 };

        if (toks_fai(ix, lingua_js(), (const char *const *)pezzi_js, n, &T, 1))
            leggi_graffe(ix, lingua_js(), EXC_HTML, T.v, T.n);
        free(T.v);
    }
    /* ! the pieces' text is in the copies, freed below: the names were
     * copied into the pool by aggiungi(), the words by parola() */
via:
    if (pezzi_php) { for (r = 0; r < n; r++) free(pezzi_php[r]); free(pezzi_php); }
    if (pezzi_js)  { for (r = 0; r < n; r++) free(pezzi_js[r]);  free(pezzi_js); }
    free(ruoli);
    free(zona);
}

/* ------------------------------------------------------------------------- */
/* Included files                                                             */
/* ------------------------------------------------------------------------- */
typedef struct {
    char      *perc;
    long long  mtime, byte;
    int        lingua;
    ExcIndice *ix;
} Copia;

static Copia       *g_copie;
static unsigned int g_copie_n, g_copie_posti;
static unsigned int g_profondita;

/* The open texts' indexes, and the cached ones retired under them */
typedef struct { ExcIndice *ix; unsigned long long quando; } Ritirato;

static ExcIndice        **g_aperti;
static unsigned int       g_aperti_n, g_aperti_posti;
static Ritirato          *g_ritirati;
static unsigned int       g_ritirati_n, g_ritirati_posti;
static unsigned long long g_tempo;

static void aperti_metti(ExcIndice *ix)
{
    if (ix->aperto) return;
    if (g_aperti_n == g_aperti_posti) {
        unsigned int np = g_aperti_posti ? g_aperti_posti * 2 : 8;
        ExcIndice **nv = (ExcIndice **)realloc(g_aperti, np * sizeof(ExcIndice *));

        if (!nv) return;
        g_aperti = nv;
        g_aperti_posti = np;
    }
    g_aperti[g_aperti_n++] = ix;
    ix->aperto = 1;
}

static void aperti_togli(ExcIndice *ix)
{
    unsigned int i;

    for (i = 0; i < g_aperti_n; i++)
        if (g_aperti[i] == ix) { g_aperti[i] = g_aperti[--g_aperti_n]; break; }
    ix->aperto = 0;
}

static void ritira(ExcIndice *ix)
{
    if (g_ritirati_n == g_ritirati_posti) {
        unsigned int np = g_ritirati_posti ? g_ritirati_posti * 2 : 8;
        Ritirato *nv = (Ritirato *)realloc(g_ritirati, np * sizeof(Ritirato));

        if (!nv) return;            /* no room to remember it: it stays alive */
        g_ritirati = nv;
        g_ritirati_posti = np;
    }
    g_ritirati[g_ritirati_n].ix = ix;
    g_ritirati[g_ritirati_n].quando = g_tempo;
    g_ritirati_n++;
}

/* A retired index nobody can point into any more: every open text, a box
 * over it included (aiuto.c fills it again when the index moved on), was made
 * after it left. An open text never registered (its owner gone) holds none. */
static void ritirati_libera(void)
{
    unsigned long long minimo = g_tempo + 1;
    unsigned int i;

    for (i = 0; i < g_aperti_n; i++)
        if (g_aperti[i]->fatto < minimo) minimo = g_aperti[i]->fatto;
    for (i = 0; i < g_ritirati_n; )
        if (g_ritirati[i].quando < minimo) {
            excodice_indice_libera(g_ritirati[i].ix);
            g_ritirati[i] = g_ritirati[--g_ritirati_n];
        } else i++;
}

static int indice_righe_dentro(ExcIndice *ix, int lingua, const char *const *righe,
                               unsigned int n, const char *cartella, int esterno);

static const char *const cartelle_c[] = {
    "/exos/include", "/exos/include/exwin", "/exwin/include", "/usr/include", 0
};
static const char *const cartelle_fb[] = {
    "/exos/include/freebasic", "/exos/lib/freebasic/inc", 0
};

static ExcIndice *leggi_file(const char *perc, int lingua)
{
    struct stat st;
    unsigned int k;
    int fd;
    char *buf = 0, **righe = 0;
    unsigned int nr = 0, posti = 0;
    long long letti = 0;
    ExcIndice *ix;

    if (stat(perc, &st) != 0 || !S_ISREG(st.st_mode)) return 0;
    for (k = 0; k < g_copie_n; k++)
        if (strcmp(g_copie[k].perc, perc) == 0 && g_copie[k].lingua == lingua) {
            if (g_copie[k].mtime == (long long)st.st_mtime && g_copie[k].byte == (long long)st.st_size)
                return g_copie[k].ix;
            break;
        }
    if (k < g_copie_n && g_copie[k].ix && g_copie[k].ix->in_costruzione) return 0;  /* a cycle */
    if (g_profondita > 16) return 0;

    fd = open(perc, O_RDONLY);
    if (fd < 0) return 0;
    buf = (char *)malloc((size_t)st.st_size + 1);
    if (!buf) { close(fd); return 0; }
    while (letti < (long long)st.st_size) {
        long r = (long)read(fd, buf + letti, (size_t)(st.st_size - letti));

        if (r <= 0) break;
        letti += r;
    }
    close(fd);
    buf[letti] = '\0';
    {
        char *p = buf;

        while (*p || p == buf) {
            char *e = strchr(p, '\n');

            if (nr == posti) {
                unsigned int np = posti ? posti * 2 : 1024;
                char **nv = (char **)realloc(righe, np * sizeof(char *));

                if (!nv) { free(righe); free(buf); return 0; }
                righe = nv;
                posti = np;
            }
            righe[nr++] = p;
            if (!e) break;
            *e = '\0';
            p = e + 1;
            if (!*p) break;
        }
    }

    if (k == g_copie_n) {
        if (g_copie_n == g_copie_posti) {
            unsigned int np = g_copie_posti ? g_copie_posti * 2 : 16;
            Copia *nv = (Copia *)realloc(g_copie, np * sizeof(Copia));

            if (!nv) { free(righe); free(buf); return 0; }
            g_copie = nv;
            g_copie_posti = np;
        }
        memset(&g_copie[k], 0, sizeof(Copia));
        g_copie[k].perc = strdup(perc);
        if (!g_copie[k].perc) { free(righe); free(buf); return 0; }
        g_copie_n++;
    }
    /* ! A CHANGED FILE GETS A NEW INDEX; THE OLD ONE IS RETIRED, NOT FREED:
     * the open texts copied names that point into its pool, and another tab's
     * is made again only when that tab comes back. It is freed once every
     * open text was made after this moment (ritirati_libera): until 0.002 it
     * lived for ever, a header saved a hundred times kept a hundred pools. */
    if (g_copie[k].ix) ritira(g_copie[k].ix);
    g_copie[k].ix = excodice_indice_nuovo();
    ix = g_copie[k].ix;
    if (!ix) { free(righe); free(buf); return 0; }
    ix->copia = (int)k;
    g_copie[k].mtime = (long long)st.st_mtime;
    g_copie[k].byte = (long long)st.st_size;
    g_copie[k].lingua = lingua;

    {
        char cartella[1024];
        const char *b = strrchr(perc, '/');
        unsigned int l = b ? (unsigned int)(b - perc) : 0;

        if (l >= sizeof(cartella)) l = sizeof(cartella) - 1;
        memcpy(cartella, perc, l);
        cartella[l] = '\0';
        ix->in_costruzione = 1;
        g_profondita++;
        indice_righe_dentro(ix, lingua, (const char *const *)righe, nr, l ? cartella : "/", 1);
        g_profondita--;
        ix->in_costruzione = 0;
    }
    {
        /* the file's name in its names, for the tip ("da stdio.h") */
        const char *nome = strrchr(perc, '/');
        const char *f = pool_copia(ix, nome ? nome + 1 : perc, (unsigned int)strlen(nome ? nome + 1 : perc));
        unsigned int s;

        for (s = 0; s < ix->propri; s++) if (!ix->v[s].file[0] && f) ix->v[s].file = f;
    }
    free(righe);
    free(buf);
    return ix;
}

/* libstdc++'s folders, /exos/include/c++/VERSION and VERSION/TRIPLET, found
 * once: the version is the compiler's, not ours to write down */
static char       **g_cxx;
static unsigned int g_cxx_n;
static int          g_cxx_fatto;

static void cxx_aggiungi(const char *perc)
{
    char **nv = (char **)realloc(g_cxx, (g_cxx_n + 1) * sizeof(char *));

    if (!nv) return;
    g_cxx = nv;
    if ((g_cxx[g_cxx_n] = strdup(perc)) != 0) g_cxx_n++;
}

static void cxx_cartelle(void)
{
    DIR *d, *d2;
    struct dirent *e, *e2;
    struct stat st;
    char perc[1024], sub[1024];

    if (g_cxx_fatto) return;
    g_cxx_fatto = 1;
    if ((d = opendir("/exos/include/c++")) == 0) return;
    while ((e = readdir(d)) != 0) {
        if (e->d_name[0] == '.') continue;
        snprintf(perc, sizeof(perc), "/exos/include/c++/%s", e->d_name);
        if (stat(perc, &st) != 0 || !S_ISDIR(st.st_mode)) continue;
        cxx_aggiungi(perc);
        if ((d2 = opendir(perc)) == 0) continue;
        while ((e2 = readdir(d2)) != 0) {
            unsigned int l = (unsigned int)strlen(e2->d_name);

            if (l < 5 || strcmp(e2->d_name + l - 5, "-exos") != 0) continue;
            snprintf(sub, sizeof(sub), "%s/%s", perc, e2->d_name);
            if (stat(sub, &st) == 0 && S_ISDIR(st.st_mode)) cxx_aggiungi(sub);
        }
        closedir(d2);
    }
    closedir(d);
}

/* Where an included name is: the file's folder, then the system's. */
static ExcIndice *trova_incluso(const char *nome, int lingua, const char *cartella)
{
    char perc[1024];
    const char *const *dove = (lingua == EXC_FREEBASIC) ? cartelle_fb : cartelle_c;
    int sistema = nome[0] == '<';
    unsigned int i;
    ExcIndice *r;

    nome++;
    if (nome[0] == '/') return leggi_file(nome, lingua);
    if (!sistema && cartella && cartella[0]) {
        snprintf(perc, sizeof(perc), "%s/%s", cartella, nome);
        if ((r = leggi_file(perc, lingua)) != 0) return r;
    }
    if (lingua == EXC_PHP || lingua == EXC_RUST) return 0;
    if (lingua == EXC_CPP) {
        /* before the C folders: <cstdlib> and C++'s own <math.h> are there */
        cxx_cartelle();
        for (i = 0; i < g_cxx_n; i++) {
            snprintf(perc, sizeof(perc), "%s/%s", g_cxx[i], nome);
            if ((r = leggi_file(perc, lingua)) != 0) return r;
        }
    }
    for (i = 0; dove[i]; i++) {
        snprintf(perc, sizeof(perc), "%s/%s", dove[i], nome);
        if ((r = leggi_file(perc, lingua)) != 0) return r;
    }
    return 0;
}

/* The language's built-in functions, from its table: "Nome(params) ..." */
static void funzioni_della_lingua(ExcIndice *ix, const Lingua *L)
{
    unsigned int i;

    for (i = 0; L->funzioni[i]; i++) {
        const char *f = L->funzioni[i];
        unsigned int l = 0;
        int s;

        while (f[l] && (lettera((unsigned char)f[l]) || cifra((unsigned char)f[l]) || f[l] == '!')) l++;
        if (l && f[l - 1] == '!') l--;
        s = aggiungi(ix, EXC_PROTOTIPO, f, l, "", f, "", 0, 0);
        if (s >= 0) { ix->v[s].esterno = 1; ix->v[s].file = "(lingua)"; }
    }
}

/* Every header under `da`, each once, its own names into `ix`, in the order
 * a depth-first walk meets them (the first wins). The slot gives the header's
 * newest index. ! NO RECURSION: the web is as deep as somebody's headers, so
 * the walk keeps its own stack on the heap (slot, next child), never the
 * thread's. ! The strings stay in the cached index's pool: it lives as long
 * as the program, and the open text is rebuilt from scratch each time. */
typedef struct { const ExcIndice *ix; unsigned int k; } Passo;

static void copia_propri(ExcIndice *ix, const ExcIndice *sub)
{
    unsigned int s;

    for (s = 0; s < sub->propri; s++) {
        const ExcSimbolo *o = &sub->v[s];

        if (o->locale) continue;
        if (ix->n == ix->posti) {
            unsigned int np = ix->posti ? ix->posti * 2 : 256;
            ExcSimbolo *nv = (ExcSimbolo *)realloc(ix->v, np * sizeof(ExcSimbolo));

            if (!nv) return;
            ix->v = nv;
            ix->posti = np;
        }
        ix->v[ix->n] = *o;
        ix->v[ix->n].esterno = 1;
        ix->v[ix->n].ambito = 0;
        ix->n++;
    }
}

static void raccogli(ExcIndice *ix, const ExcIndice *da, unsigned int visita)
{
    Passo *pila = 0;
    unsigned int n = 0, posti = 0;

    if (!da->figli_n) return;
    pila = (Passo *)malloc(16 * sizeof(Passo));
    if (!pila) return;
    posti = 16;
    pila[n].ix = da; pila[n].k = 0; n++;
    while (n) {
        Passo *p = &pila[n - 1];
        ExcIndice *sub;

        if (p->k >= p->ix->figli_n) { n--; continue; }
        if (p->ix->figli[p->k] >= g_copie_n) { p->k++; continue; }
        sub = g_copie[p->ix->figli[p->k++]].ix;
        if (!sub || sub->visita == visita) continue;
        sub->visita = visita;
        copia_propri(ix, sub);
        if (!sub->figli_n) continue;
        if (n == posti) {
            Passo *nv = (Passo *)realloc(pila, posti * 2 * sizeof(Passo));

            if (!nv) break;
            pila = nv;
            posti *= 2;
        }
        pila[n].ix = sub; pila[n].k = 0; n++;
    }
    free(pila);
}

static int indice_righe_dentro(ExcIndice *ix, int lingua, const char *const *righe,
                               unsigned int n, const char *cartella, int esterno)
{
    const Lingua *L = lingua_di(lingua);
    unsigned int primi, k;

    indice_svuota(ix);
    ix->lingua = lingua;
    ix->giro++;

    if (lingua == EXC_HTML || lingua == EXC_PHP) {
        leggi_html(ix, righe, n, lingua == EXC_PHP);
    } else if (lingua != EXC_TESTO) {
        Toks T = { 0, 0, 0 };

        if (!toks_fai(ix, L, righe, n, &T, !esterno)) { free(T.v); return -1; }
        if (lingua == EXC_RUST)           leggi_rust(ix, L, T.v, T.n);
        else if (lingua == EXC_FREEBASIC) leggi_basic(ix, T.v, T.n);
        else                              leggi_graffe(ix, L, lingua, T.v, T.n);
        free(T.v);
    }
    primi = ix->n;
    ix->propri = primi;
    for (k = 0; k < primi; k++) ix->v[k].esterno = esterno;

    /* the includes, as cache slots: a header keeps only the list */
    for (k = 0; k < ix->inclusi_n; k++) {
        ExcIndice *sub = trova_incluso(ix->inclusi[k], lingua, cartella);

        if (!sub || sub->copia < 0) continue;
        if (ix->figli_n == ix->figli_posti) {
            unsigned int np = ix->figli_posti ? ix->figli_posti * 2 : 16;
            unsigned int *nv = (unsigned int *)realloc(ix->figli, np * sizeof(unsigned int));

            if (!nv) break;
            ix->figli = nv;
            ix->figli_posti = np;
        }
        ix->figli[ix->figli_n++] = (unsigned int)sub->copia;
    }
    /* the open text gathers the web's names, after its own (the first wins) */
    if (!esterno) {
        static unsigned int visita;

        if (++visita == 0) visita = 1;
        raccogli(ix, ix, visita);
        funzioni_della_lingua(ix, L);
        aperti_metti(ix);
        ix->fatto = ++g_tempo;
        if (g_ritirati_n) ritirati_libera();
    }
    hash_rifai(ix);
    return (int)ix->n;
}

int excodice_indice_righe(ExcIndice *ix, int lingua, const char *const *righe, unsigned int n,
                          const char *cartella)
{
    if (!ix) return -1;
    return indice_righe_dentro(ix, lingua, righe, n, cartella, 0);
}

int excodice_indice_area(ExcIndice *ix, int lingua, ExWindow area, const char *cartella)
{
    unsigned int n = ex_textarea_line_count(area), i;
    char **righe;
    int r;

    if (!ix) return -1;
    righe = (char **)malloc((n ? n : 1) * sizeof(char *));
    if (!righe) return -1;
    /* ! COPIES: ex_textarea_line() is valid until the area changes, and the
     * area does not change while we read - but a copy costs little and the
     * index never points into the area */
    for (i = 0; i < n; i++) {
        const char *t = ex_textarea_line(area, i);

        righe[i] = strdup(t ? t : "");
        if (!righe[i]) { while (i > 0) free(righe[--i]); free(righe); return -1; }
    }
    r = excodice_indice_righe(ix, lingua, (const char *const *)righe, n, cartella);
    for (i = 0; i < n; i++) free(righe[i]);
    free(righe);
    return r;
}
