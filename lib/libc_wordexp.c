/* =============================================================================
 * lib/libc_wordexp.c -- wordexp and wordfree (22 December 2026, FileZilla)
 * EX-OS -- Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Included by lib/libc.c after libc_glob.c (static libc and ld-exos.so, not
 * the floppy's libc.so). FileZilla's fz_paths.cpp expands the paths of its
 * settings with wordexp(path, &p, WRDE_NOCMD).
 *
 * The word expansions of POSIX (XCU 2.6), in the shell's order:
 *   tilde          ~ and ~user at the start of a word (HOME, then passwd)
 *   parameters     $NAME ${NAME} ${#NAME} ${NAME:-w} ${NAME-w} ${NAME:=w}
 *                  ${NAME=w} ${NAME:?w} ${NAME?w} ${NAME:+w} ${NAME+w}
 *                  ${NAME%p} ${NAME%%p} ${NAME#p} ${NAME##p}; $$ the pid,
 *                  $# 0; the positional ones ($1, $@...) are never set
 *   commands       $(...) and `...`, run by /bin/sh -c, trailing newlines
 *                  dropped; WRDE_NOCMD refuses them (WRDE_CMDSUB)
 *   arithmetic     $((...)): integers, C's operators and precedence,
 *                  ?:, names read from the environment
 *   field splitting with IFS, on the unquoted results only
 *   pathnames      glob() on the fields with an unquoted * ? [, the field
 *                  itself when nothing matches
 *   quote removal  '...', "...", backslash
 * An unquoted | & ; < > ( ) { } or newline is WRDE_BADCHAR, as glibc.
 * Flags: WRDE_DOOFFS, WRDE_APPEND, WRDE_NOCMD, WRDE_REUSE, WRDE_SHOWERR,
 * WRDE_UNDEF. On an error the wordexp_t is left as it was.
 *
 * ! The nesting of ${...}, $(( )) and parentheses is bounded (WE_FONDO):
 * the parser recurses on them, and a hostile string must not eat the stack.
 * ! KEEP the structure and the numbers IDENTICAL to lib/include/wordexp.h.
 * ============================================================================= */

typedef struct {
    size_t we_wordc;
    char **we_wordv;
    size_t we_offs;
} wordexp_t;

#define WRDE_DOOFFS     (1 << 0)
#define WRDE_APPEND     (1 << 1)
#define WRDE_NOCMD      (1 << 2)
#define WRDE_REUSE      (1 << 3)
#define WRDE_SHOWERR    (1 << 4)
#define WRDE_UNDEF      (1 << 5)

#define WRDE_NOSPACE    1
#define WRDE_BADCHAR    2
#define WRDE_BADVAL     3
#define WRDE_CMDSUB     4
#define WRDE_SYNTAX     5

#define WE_FONDO        32      /* nesting allowed in one word */

typedef struct { char *s; size_t n, posti; } WeBuf;

typedef struct {
    int     flags;
    int     stringa;            /* 1: one string, no splitting, no glob */
    int     fondo;
    char  **v;                  /* the fields made so far */
    size_t  c, posti;
    WeBuf   campo;              /* the field, quotes removed */
    WeBuf   schema;             /* the same as a glob pattern */
    int     aperto;             /* a field exists, even "" */
    int     magia;              /* an unquoted * ? [ in it */
    const char *ifs;
} We;

static int we_buf(WeBuf *b, char c)
{
    if (b->n + 2 > b->posti) {
        size_t posti = b->posti ? b->posti * 2 : 64;
        char  *n = (char *)realloc(b->s, posti);

        if (n == NULL) return WRDE_NOSPACE;
        b->s = n;
        b->posti = posti;
    }
    b->s[b->n++] = c;
    b->s[b->n] = '\0';
    return 0;
}

static int we_buf_str(WeBuf *b, const char *s, size_t n)
{
    size_t i;
    int    r;

    for (i = 0; i < n; i++) if ((r = we_buf(b, s[i])) != 0) return r;
    return 0;
}

static int we_e_magia(char c) { return c == '*' || c == '?' || c == '['; }

/* A character whose quotes protected it: literal for glob too. */
static int we_quotato(We *w, char c)
{
    int r;

    w->aperto = 1;
    if ((r = we_buf(&w->campo, c)) != 0) return r;
    if (!w->stringa && (we_e_magia(c) || c == '\\'))
        if ((r = we_buf(&w->schema, '\\')) != 0) return r;
    return we_buf(&w->schema, c);
}

/* An unquoted character: a wildcard counts. */
static int we_nudo(We *w, char c)
{
    int r;

    w->aperto = 1;
    if (we_e_magia(c)) w->magia = 1;
    if ((r = we_buf(&w->campo, c)) != 0) return r;
    return we_buf(&w->schema, c);
}

static int we_aggiungi(We *w, char *s)
{
    if (w->c + 1 > w->posti) {
        size_t posti = w->posti ? w->posti * 2 : 8;
        char **n = (char **)realloc(w->v, posti * sizeof(char *));

        if (n == NULL) { free(s); return WRDE_NOSPACE; }
        w->v = n;
        w->posti = posti;
    }
    w->v[w->c++] = s;
    return 0;
}

static char *we_dup(const char *s, size_t n)
{
    char *d = (char *)malloc(n + 1);

    if (d) { memcpy(d, s, n); d[n] = '\0'; }
    return d;
}

/* The field ends: through glob if it has an unquoted wildcard. */
static int we_fine_campo(We *w)
{
    int r = 0;

    if (w->stringa || !w->aperto) return 0;
    if (w->magia) {
        glob_t g;
        size_t i;

        memset(&g, 0, sizeof(g));
        if (glob(w->schema.s, 0, NULL, &g) == 0 && g.gl_pathc > 0) {
            for (i = 0; i < g.gl_pathc && r == 0; i++) {
                char *d = we_dup(g.gl_pathv[i], strlen(g.gl_pathv[i]));

                r = d ? we_aggiungi(w, d) : WRDE_NOSPACE;
            }
            globfree(&g);
            goto fatto;
        }
        globfree(&g);
    }
    {
        char *d = we_dup(w->campo.s ? w->campo.s : "", w->campo.n);

        r = d ? we_aggiungi(w, d) : WRDE_NOSPACE;
    }
fatto:
    w->campo.n = w->schema.n = 0;
    if (w->campo.s) w->campo.s[0] = '\0';
    if (w->schema.s) w->schema.s[0] = '\0';
    w->aperto = w->magia = 0;
    return r;
}

static int we_e_ifs(We *w, char c) { return c != '\0' && strchr(w->ifs, c) != NULL; }
static int we_e_bianco(char c)      { return c == ' ' || c == '\t' || c == '\n'; }

/* An expansion's result: quoted, or split by IFS and open to glob. */
static int we_risultato(We *w, const char *s, size_t n, int quotato)
{
    size_t i;
    int    r;

    for (i = 0; i < n; i++) {
        char c = s[i];

        if (quotato || w->stringa) {
            if ((r = we_quotato(w, c)) != 0) return r;
        } else if (we_e_ifs(w, c)) {
            if (we_e_bianco(c)) {
                if ((r = we_fine_campo(w)) != 0) return r;
            } else {
                w->aperto = 1;          /* a, : , b: an empty field counts */
                if ((r = we_fine_campo(w)) != 0) return r;
            }
        } else if ((r = we_nudo(w, c)) != 0) return r;
    }
    return 0;
}

static int we_parola(We *w, const char *s, size_t n, int quotato);

/* `s[0..n)` expanded as one string (the word of ${x:-word}, $(( ))). */
static int we_come_stringa(We *padre, const char *s, size_t n, char **out)
{
    We  w;
    int r;

    memset(&w, 0, sizeof(w));
    w.flags = padre->flags;
    w.stringa = 1;
    w.fondo = padre->fondo + 1;
    w.ifs = padre->ifs;
    if (w.fondo > WE_FONDO) return WRDE_SYNTAX;
    r = we_parola(&w, s, n, 0);
    if (r == 0) {
        *out = w.campo.s ? w.campo.s : we_dup("", 0);
        if (*out == NULL) r = WRDE_NOSPACE;
    } else free(w.campo.s);
    free(w.schema.s);
    return r;
}

/* Where the construct opened at s[i] ends: the index of its closing
 * character. Quotes, backslashes and nested ones are skipped. */
static int we_chiusura(const char *s, size_t n, size_t i, char apre, char chiude, size_t *fine)
{
    int livello = 0;

    for (; i < n; i++) {
        char c = s[i];

        if (c == '\\' && i + 1 < n) { i++; continue; }
        if (c == '\'') {
            for (i++; i < n && s[i] != '\''; i++) ;
            if (i >= n) return WRDE_SYNTAX;
            continue;
        }
        if (c == '"') {
            for (i++; i < n && s[i] != '"'; i++) if (s[i] == '\\') i++;
            if (i >= n) return WRDE_SYNTAX;
            continue;
        }
        if (c == apre) livello++;
        else if (c == chiude && --livello == 0) { *fine = i; return 0; }
    }
    return WRDE_SYNTAX;
}

static int we_e_nome1(char c) { return c == '_' || ((c | 32) >= 'a' && (c | 32) <= 'z'); }
static int we_e_nome(char c)  { return we_e_nome1(c) || (c >= '0' && c <= '9'); }

/* --- $(( )) ------------------------------------------------------------------- */

typedef struct { const char *p; int errore, fondo; } WeArit;

static long we_ar_cond(WeArit *a);

static void we_ar_spazi(WeArit *a) { while (*a->p == ' ' || *a->p == '\t' || *a->p == '\n') a->p++; }

static long we_ar_primario(WeArit *a)
{
    long v = 0;

    we_ar_spazi(a);
    if (++a->fondo > WE_FONDO) { a->errore = 1; return 0; }
    if (*a->p == '(') {
        a->p++;
        v = we_ar_cond(a);
        we_ar_spazi(a);
        if (*a->p != ')') a->errore = 1; else a->p++;
    } else if (*a->p == '-' || *a->p == '+' || *a->p == '!' || *a->p == '~') {
        char o = *a->p++;

        v = we_ar_primario(a);
        v = o == '-' ? -v : o == '!' ? !v : o == '~' ? ~v : v;
    } else if (*a->p >= '0' && *a->p <= '9') {
        char *f;

        v = strtol(a->p, &f, 0);
        a->p = f;
    } else if (we_e_nome1(*a->p)) {
        char        nome[128];
        size_t      k = 0;
        const char *e;

        while (we_e_nome(*a->p) && k < sizeof(nome) - 1) nome[k++] = *a->p++;
        nome[k] = '\0';
        e = getenv(nome);
        v = e ? strtol(e, NULL, 0) : 0;
    } else a->errore = 1;
    a->fondo--;
    return v;
}

/* the binary operators, by C's precedence: 0 the tightest */
static int we_ar_op(const char *p, int *lung)
{
    static const struct { const char *s; int liv; } t[] = {
        { "<<", 2 }, { ">>", 2 }, { "<=", 3 }, { ">=", 3 }, { "==", 4 }, { "!=", 4 },
        { "&&", 8 }, { "||", 9 }, { "*", 0 }, { "/", 0 }, { "%", 0 }, { "+", 1 },
        { "-", 1 }, { "<", 3 }, { ">", 3 }, { "&", 5 }, { "^", 6 }, { "|", 7 },
    };
    size_t i;

    for (i = 0; i < sizeof(t) / sizeof(t[0]); i++) {
        size_t l = strlen(t[i].s);

        if (strncmp(p, t[i].s, l) == 0) { *lung = (int)l; return t[i].liv; }
    }
    return -1;
}

static long we_ar_binario(WeArit *a, int liv)
{
    long v = liv == 0 ? we_ar_primario(a) : we_ar_binario(a, liv - 1);

    for (;;) {
        int  l, q;
        char op[3];
        long d;

        we_ar_spazi(a);
        q = we_ar_op(a->p, &l);
        if (q != liv || a->errore) return v;
        memcpy(op, a->p, (size_t)l);
        op[l] = '\0';
        a->p += l;
        d = liv == 0 ? we_ar_primario(a) : we_ar_binario(a, liv - 1);
        if ((op[0] == '/' || op[0] == '%') && d == 0) { a->errore = 1; return 0; }
        if      (!strcmp(op, "*"))  v *= d;
        else if (!strcmp(op, "/"))  v /= d;
        else if (!strcmp(op, "%"))  v %= d;
        else if (!strcmp(op, "+"))  v += d;
        else if (!strcmp(op, "-"))  v -= d;
        else if (!strcmp(op, "<<")) v <<= d;
        else if (!strcmp(op, ">>")) v >>= d;
        else if (!strcmp(op, "<"))  v = v < d;
        else if (!strcmp(op, "<=")) v = v <= d;
        else if (!strcmp(op, ">"))  v = v > d;
        else if (!strcmp(op, ">=")) v = v >= d;
        else if (!strcmp(op, "==")) v = v == d;
        else if (!strcmp(op, "!=")) v = v != d;
        else if (!strcmp(op, "&"))  v &= d;
        else if (!strcmp(op, "^"))  v ^= d;
        else if (!strcmp(op, "|"))  v |= d;
        else if (!strcmp(op, "&&")) v = v && d;
        else if (!strcmp(op, "||")) v = v || d;
    }
}

static long we_ar_cond(WeArit *a)
{
    long c = we_ar_binario(a, 9), x, y;

    we_ar_spazi(a);
    if (*a->p != '?') return c;
    a->p++;
    x = we_ar_cond(a);
    we_ar_spazi(a);
    if (*a->p != ':') { a->errore = 1; return 0; }
    a->p++;
    y = we_ar_cond(a);
    return c ? x : y;
}

static int we_aritmetica(We *w, const char *s, size_t n, int quotato)
{
    char  *testo, num[24];
    WeArit a;
    long   v;
    int    r = we_come_stringa(w, s, n, &testo);

    if (r != 0) return r;
    a.p = testo;
    a.errore = 0;
    a.fondo = 0;
    v = we_ar_cond(&a);
    we_ar_spazi(&a);
    if (a.errore || *a.p != '\0') { free(testo); return WRDE_SYNTAX; }
    free(testo);
    snprintf(num, sizeof(num), "%ld", v);
    return we_risultato(w, num, strlen(num), quotato);
}

/* --- $( ) and ` ` ---------------------------------------------------------------- */

static int we_comando(We *w, const char *s, size_t n, int quotato)
{
    char       *cmd, *argv[4];
    SpawnRedir  rd[2];
    WeBuf       out = { 0, 0, 0 };
    int         p[2], pid, st, r = 0, nr = 1;
    char        b[512];
    ssize_t     l;

    if (w->flags & WRDE_NOCMD) return WRDE_CMDSUB;
    if ((cmd = we_dup(s, n)) == NULL) return WRDE_NOSPACE;
    if (pipe(p) != 0) { free(cmd); return WRDE_NOSPACE; }
    rd[0].fd = 1; rd[0].flags = 0; rd[0].percorso = NULL; rd[0].fd_padre = p[1];
    if (!(w->flags & WRDE_SHOWERR)) {       /* POSIX: its errors go nowhere */
        rd[1].fd = 2; rd[1].flags = O_WRONLY; rd[1].percorso = "/dev/null"; rd[1].fd_padre = -1;
        nr = 2;
    }
    argv[0] = (char *)"/bin/sh";
    argv[1] = (char *)"-c";
    argv[2] = cmd;
    argv[3] = NULL;
    pid = spawn_ex("/bin/sh", argv, environ, rd, nr);
    close(p[1]);
    free(cmd);
    if (pid < 0) { close(p[0]); return WRDE_NOSPACE; }
    while ((l = read(p[0], b, sizeof(b))) > 0 || (l < 0 && errno == EINTR))
        if (l > 0 && r == 0) r = we_buf_str(&out, b, (size_t)l);
    close(p[0]);
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) ;
    if (r == 0) {
        while (out.n > 0 && out.s[out.n - 1] == '\n') out.n--;
        r = we_risultato(w, out.s ? out.s : "", out.n, quotato);
    }
    free(out.s);
    return r;
}

/* --- parameters ------------------------------------------------------------- */


/* The value of a name; NULL when unset. `pid` holds $$ written out. */
static const char *we_valore(const char *nome, char *pid)
{
    if (!strcmp(nome, "$")) { snprintf(pid, 24, "%d", (int)getpid()); return pid; }
    if (!strcmp(nome, "#")) return "0";
    if (!strcmp(nome, "@") || !strcmp(nome, "*")) return "";   /* set, and empty */
    if (!we_e_nome1(nome[0])) return NULL;  /* $1, $@, $*, $?, $!, $-: unset */
    return getenv(nome);
}

/* ${...}: `s[0..n)` is what stands between the braces. */
static int we_graffe(We *w, const char *s, size_t n, int quotato)
{
    char        nome[256], pid[24], *parola = NULL;
    const char *val;
    size_t      k = 0, i = 0;
    int         lunghezza = 0, due_punti = 0, r = 0;
    char        op = 0;

    if (n > 1 && s[0] == '#') { lunghezza = 1; i = 1; }
    if (i < n && we_e_nome1(s[i])) {
        while (i < n && we_e_nome(s[i]) && k < sizeof(nome) - 1) nome[k++] = s[i++];
    } else if (i < n && strchr("$#@*?!-0123456789", s[i])) {
        nome[k++] = s[i++];
    } else return WRDE_BADVAL;
    nome[k] = '\0';
    val = we_valore(nome, pid);

    if (lunghezza) {
        char num[24];

        if (i != n) return WRDE_SYNTAX;
        if (val == NULL && (w->flags & WRDE_UNDEF)) return WRDE_BADVAL;
        snprintf(num, sizeof(num), "%u", (unsigned)(val ? strlen(val) : 0));
        return we_risultato(w, num, strlen(num), quotato);
    }
    if (i == n) {
        if (val == NULL && (w->flags & WRDE_UNDEF)) return WRDE_BADVAL;
        return val ? we_risultato(w, val, strlen(val), quotato) : 0;
    }

    /* ${x%p} ${x%%p} ${x#p} ${x##p}: the shortest/longest suffix/prefix off */
    if (s[i] == '%' || s[i] == '#') {
        int    lungo = (i + 1 < n && s[i + 1] == s[i]), dietro = (s[i] == '%');
        size_t lv, j, da;
        char  *tmp;

        if ((r = we_come_stringa(w, s + i + 1 + lungo, n - i - 1 - lungo, &parola)) != 0) return r;
        if (val == NULL) {
            free(parola);
            if (w->flags & WRDE_UNDEF) return WRDE_BADVAL;
            return 0;
        }
        lv = strlen(val);
        if ((tmp = we_dup(val, lv)) == NULL) { free(parola); return WRDE_NOSPACE; }
        da = 0;
        j = lv;
        if (dietro) {                   /* off the end: the suffix from t */
            size_t t;

            if (lungo) { for (t = 0; t <= lv; t++) if (fnmatch(parola, val + t, 0) == 0) { j = t; break; } }
            else       { for (t = lv + 1; t-- > 0; ) if (fnmatch(parola, val + t, 0) == 0) { j = t; break; } }
        } else {                        /* off the start: the prefix of t */
            size_t t, q;

            for (q = 0; q <= lv; q++) {
                char c;

                t = lungo ? lv - q : q;
                c = tmp[t];
                tmp[t] = '\0';
                if (fnmatch(parola, tmp, 0) == 0) { tmp[t] = c; da = t; break; }
                tmp[t] = c;
            }
        }
        r = we_risultato(w, val + da, j >= da ? j - da : 0, quotato);
        free(tmp);
        free(parola);
        return r;
    }

    if (s[i] == ':') { due_punti = 1; i++; }
    if (i >= n || !strchr("-=?+", s[i])) return WRDE_SYNTAX;
    op = s[i++];
    {
        int vuoto = (val == NULL) || (due_punti && val[0] == '\0');

        switch (op) {
        case '-':
            if (!vuoto) return we_risultato(w, val, strlen(val), quotato);
            if ((r = we_come_stringa(w, s + i, n - i, &parola)) == 0)
                r = we_risultato(w, parola, strlen(parola), quotato);
            break;
        case '=':
            if (!vuoto) return we_risultato(w, val, strlen(val), quotato);
            if (!we_e_nome1(nome[0])) return WRDE_BADVAL;
            if ((r = we_come_stringa(w, s + i, n - i, &parola)) == 0) {
                if (setenv(nome, parola, 1) != 0) r = WRDE_NOSPACE;
                else r = we_risultato(w, parola, strlen(parola), quotato);
            }
            break;
        case '?':
            if (!vuoto) return we_risultato(w, val, strlen(val), quotato);
            if ((r = we_come_stringa(w, s + i, n - i, &parola)) == 0) {
                if (w->flags & WRDE_SHOWERR)
                    fprintf(stderr, "%s: %s\n", nome, parola[0] ? parola : "parameter null or not set");
                r = WRDE_BADVAL;
            }
            break;
        case '+':
            if (vuoto) {
                if (val == NULL && !due_punti && (w->flags & WRDE_UNDEF)) return WRDE_BADVAL;
                return 0;
            }
            if ((r = we_come_stringa(w, s + i, n - i, &parola)) == 0)
                r = we_risultato(w, parola, strlen(parola), quotato);
            break;
        }
    }
    free(parola);
    return r;
}

/* The '$' at s[*i]: what follows it, expanded; *i moves past it. */
static int we_dollaro(We *w, const char *s, size_t n, size_t *i, int quotato)
{
    size_t j = *i + 1, fine;
    int    r;

    if (j < n && s[j] == '{') {
        if ((r = we_chiusura(s, n, j, '{', '}', &fine)) != 0) return r;
        if (++w->fondo > WE_FONDO) return WRDE_SYNTAX;
        r = we_graffe(w, s + j + 1, fine - j - 1, quotato);
        w->fondo--;
        *i = fine + 1;
        return r;
    }
    if (j + 1 < n && s[j] == '(' && s[j + 1] == '(') {
        size_t f2;

        if ((r = we_chiusura(s, n, j, '(', ')', &fine)) != 0) return r;
        /* "$((" closes with "))": the inner ( ) pair ends one before */
        if ((r = we_chiusura(s, n, j + 1, '(', ')', &f2)) != 0) return r;
        if (f2 + 1 != fine) return WRDE_SYNTAX;
        if (++w->fondo > WE_FONDO) return WRDE_SYNTAX;
        r = we_aritmetica(w, s + j + 2, f2 - j - 2, quotato);
        w->fondo--;
        *i = fine + 1;
        return r;
    }
    if (j < n && s[j] == '(') {
        if ((r = we_chiusura(s, n, j, '(', ')', &fine)) != 0) return r;
        r = we_comando(w, s + j + 1, fine - j - 1, quotato);
        *i = fine + 1;
        return r;
    }
    if (j < n && (we_e_nome1(s[j]) || strchr("$#@*?!-0123456789", s[j]))) {
        char        nome[256], pid[24];
        const char *val;
        size_t      k = 0;

        if (we_e_nome1(s[j])) {
            while (j < n && we_e_nome(s[j]) && k < sizeof(nome) - 1) nome[k++] = s[j++];
        } else nome[k++] = s[j++];
        nome[k] = '\0';
        *i = j;
        val = we_valore(nome, pid);
        if (val == NULL) return (w->flags & WRDE_UNDEF) ? WRDE_BADVAL : 0;
        return we_risultato(w, val, strlen(val), quotato);
    }
    *i = j;                                 /* a lone '$' is itself */
    return quotato ? we_quotato(w, '$') : we_nudo(w, '$');
}

/* `...`: inside, a backslash quotes only $ ` and \ */
static int we_apice(We *w, const char *s, size_t n, size_t *i, int quotato)
{
    WeBuf  cmd = { 0, 0, 0 };
    size_t j;
    int    r = 0;

    for (j = *i + 1; j < n && s[j] != '`'; j++) {
        if (s[j] == '\\' && j + 1 < n && strchr("$`\\", s[j + 1])) j++;
        if ((r = we_buf(&cmd, s[j])) != 0) break;
    }
    if (r == 0 && j >= n) r = WRDE_SYNTAX;
    if (r == 0) r = we_comando(w, cmd.s ? cmd.s : "", cmd.n, quotato);
    free(cmd.s);
    *i = j + 1;
    return r;
}

/* ~ and ~user at the start of a word; `*i` on the '~'. */
static int we_tilde(We *w, const char *s, size_t n, size_t *i)
{
    char        nome[256];
    size_t      j = *i + 1, k = 0;
    const char *casa = NULL;

    while (j < n && s[j] != '/' && !(we_e_bianco(s[j]) && !w->stringa)) {
        if (strchr("'\"\\$`", s[j]) || k >= sizeof(nome) - 1)
            return we_nudo(w, s[(*i)++]);   /* quoted or expanded: no tilde */
        nome[k++] = s[j++];
    }
    nome[k] = '\0';
    if (k == 0) {
        casa = getenv("HOME");
        if (casa == NULL) { struct passwd *p = getpwuid(getuid()); casa = p ? p->pw_dir : NULL; }
    } else {
        struct passwd *p = getpwnam(nome);

        casa = p ? p->pw_dir : NULL;
    }
    if (casa == NULL) return we_nudo(w, s[(*i)++]);     /* stays as written */
    *i = j;
    return we_risultato(w, casa, strlen(casa), 1);
}

static int we_parola(We *w, const char *s, size_t n, int quotato)
{
    size_t i = 0;
    int    r = 0, inizio = 1;

    while (i < n && r == 0) {
        char c = s[i];

        if (quotato) {                      /* inside "..." */
            if (c == '"') return 0;
            if (c == '\\' && i + 1 < n && strchr("$`\"\\\n", s[i + 1])) {
                if (s[i + 1] != '\n') r = we_quotato(w, s[i + 1]);
                i += 2;
            } else if (c == '$') r = we_dollaro(w, s, n, &i, 1);
            else if (c == '`')  r = we_apice(w, s, n, &i, 1);
            else { r = we_quotato(w, c); i++; }
            continue;
        }
        if (!w->stringa && (c == ' ' || c == '\t')) {
            r = we_fine_campo(w);
            i++;
            inizio = 1;
            continue;
        }
        if (!w->stringa && strchr("|&;<>(){}\n", c)) return WRDE_BADCHAR;
        if (c == '~' && inizio) { r = we_tilde(w, s, n, &i); inizio = 0; continue; }
        inizio = 0;
        if (c == '\'') {
            size_t j;

            w->aperto = 1;
            for (j = i + 1; j < n && s[j] != '\'' && r == 0; j++) r = we_quotato(w, s[j]);
            if (r == 0 && j >= n) r = WRDE_SYNTAX;
            i = j + 1;
        } else if (c == '"') {
            size_t fine;

            for (fine = i + 1; fine < n && s[fine] != '"'; fine++) if (s[fine] == '\\') fine++;
            if (fine >= n) return WRDE_SYNTAX;
            w->aperto = 1;
            r = we_parola(w, s + i + 1, fine - i, 1);
            i = fine + 1;
        } else if (c == '\\') {
            if (i + 1 >= n) return WRDE_SYNTAX;
            r = we_quotato(w, s[i + 1]);
            i += 2;
        } else if (c == '$') r = we_dollaro(w, s, n, &i, 0);
        else if (c == '`')   r = we_apice(w, s, n, &i, 0);
        else { r = we_nudo(w, c); i++; }
    }
    return r;
}

void wordfree(wordexp_t *p)
{
    size_t i;

    if (p == NULL || p->we_wordv == NULL) return;
    for (i = p->we_offs; p->we_wordv[i]; i++) free(p->we_wordv[i]);
    free(p->we_wordv);
    p->we_wordv = NULL;
    p->we_wordc = 0;
}

int wordexp(const char *parole, wordexp_t *p, int flags)
{
    We     w;
    int    r;
    size_t offs, vecchi, i;
    char **v;

    if (parole == NULL || p == NULL) return WRDE_SYNTAX;
    if (flags & WRDE_REUSE) wordfree(p);
    memset(&w, 0, sizeof(w));
    w.flags = flags;
    w.ifs = getenv("IFS");
    if (w.ifs == NULL) w.ifs = " \t\n";

    r = we_parola(&w, parole, strlen(parole), 0);
    if (r == 0) r = we_fine_campo(&w);
    free(w.campo.s);
    free(w.schema.s);
    if (r != 0) {
        for (i = 0; i < w.c; i++) free(w.v[i]);
        free(w.v);
        return r;
    }

    offs   = (flags & WRDE_DOOFFS) ? p->we_offs : 0;
    vecchi = ((flags & WRDE_APPEND) && p->we_wordv) ? p->we_wordc : 0;
    if (!(flags & WRDE_APPEND) || p->we_wordv == NULL) {
        v = (char **)malloc((offs + w.c + 1) * sizeof(char *));
        if (v) for (i = 0; i < offs; i++) v[i] = NULL;
    } else {
        v = (char **)realloc(p->we_wordv, (offs + vecchi + w.c + 1) * sizeof(char *));
    }
    if (v == NULL) {
        for (i = 0; i < w.c; i++) free(w.v[i]);
        free(w.v);
        return WRDE_NOSPACE;
    }
    for (i = 0; i < w.c; i++) v[offs + vecchi + i] = w.v[i];
    v[offs + vecchi + w.c] = NULL;
    free(w.v);
    p->we_wordv = v;
    p->we_wordc = vecchi + w.c;
    if (!(flags & WRDE_DOOFFS)) p->we_offs = 0;
    return 0;
}
