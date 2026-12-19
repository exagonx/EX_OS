/* lib/excodice/prova/digita.c - host test of the helper: a fake text area,
 * keys typed one by one, the box and the tip printed after each step;
 * with a file and a seed, random keys over it (run under AddressSanitizer)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "interno.h"
#include "kbd_proto.h"
#include "fcntl.h"
#include "unistd.h"
#include "sys/stat.h"

long lseek(int fd, long off, int da);
int __exos_stat3(const char *p, struct stat *st)
{
    int fd = open(p, O_RDONLY);
    long n;

    if (fd < 0) return -1;
    n = lseek(fd, 0, 2);
    close(fd);
    if (n < 0) return -1;
    memset(st, 0, sizeof(*st));
    st->st_mode = S_IFREG | 0644;
    st->st_size = n;
    return 0;
}

/* the fake area */
static char *righe[4096];
static unsigned int nr, cr, cc;
static ExAreaHook g_fn;
static void *g_dato;
static char box[8192];
static char tip[1200];
static int box_su, tip_su;

unsigned int ex_textarea_line_count(ExWindow a) { (void)a; return nr; }
const char *ex_textarea_line(ExWindow a, unsigned int i) { (void)a; return i < nr ? righe[i] : 0; }
void ex_textarea_get_cursor(ExWindow a, unsigned int *r, unsigned int *c) { (void)a; *r = cr + 1; *c = cc + 1; }
void ex_textarea_move_cursor(ExWindow a, unsigned int r, unsigned int c) { (void)a; cr = r; cc = c; }
void ex_textarea_set_line(ExWindow a, unsigned int r, const char *t)
{
    (void)a;
    free(righe[r]);
    righe[r] = strdup(t);
}
void ex_textarea_set_key_hook(ExWindow a, ExAreaHook fn, void *d) { (void)a; g_fn = fn; g_dato = d; }
void ex_textarea_set_popup(ExWindow a, const char *const *v, const unsigned char *ru, unsigned int n,
                           unsigned int scelta, unsigned int col)
{
    unsigned int i, o = 0;

    (void)a; (void)ru;
    box_su = n > 0;
    box[0] = '\0';
    for (i = 0; i < n && i < 12 && o < sizeof(box) - 100; i++)
        o += (unsigned int)snprintf(box + o, sizeof(box) - o, "%s%s%s", i ? " " : "", i == scelta ? ">" : "", v[i]);
    if (n > 12) snprintf(box + o, sizeof(box) - o, " ...(%u)", n);
    (void)col;
}
void ex_textarea_set_tip(ExWindow a, const char *t, unsigned int da, unsigned int fino, unsigned int col)
{
    (void)a; (void)col;
    tip_su = t != 0;
    if (!t) { tip[0] = '\0'; return; }
    if (fino > da) snprintf(tip, sizeof(tip), "%.*s[%.*s]%s", (int)da, t, (int)(fino - da), t + da, t + fino);
    else snprintf(tip, sizeof(tip), "%s", t);
    for (char *q = tip; *q; q++) if (*q == '\n') *q = '|';
}
/* a small real tree: first child, next sibling */
static unsigned long g_dati[8192];
static char *g_testo[8192];
static unsigned int g_primo[8192], g_dopo[8192], g_padre[8192], g_nv;
ExTreeItem ex_tree_first_child(ExWindow t, ExTreeItem i) { (void)t; return g_primo[i]; }
ExTreeItem ex_tree_next(ExWindow t, ExTreeItem i) { (void)t; return g_dopo[i]; }
int ex_tree_get_text(ExWindow t, ExTreeItem i, char *b, unsigned int n)
{
    (void)t;
    snprintf(b, n, "%s", g_testo[i] ? g_testo[i] : "");
    return 0;
}
int ex_tree_is_expanded(ExWindow t, ExTreeItem i) { (void)t; (void)i; return 1; }
unsigned int ex_tree_count(ExWindow t) { (void)t; return g_nv; }
void ex_tree_clear(ExWindow t)
{
    (void)t;
    while (g_nv) { free(g_testo[g_nv]); g_testo[g_nv] = 0; g_nv--; }
    memset(g_primo, 0, sizeof(g_primo));
    memset(g_dopo, 0, sizeof(g_dopo));
}
ExTreeItem ex_tree_insert(ExWindow t, ExTreeItem p, ExTreeItem d, const char *s)
{
    unsigned int k = ++g_nv;

    (void)t;
    g_testo[k] = strdup(s);
    g_padre[k] = p;
    g_primo[k] = g_dopo[k] = 0;
    if (d == 0) { g_dopo[k] = g_primo[p]; g_primo[p] = k; }
    else if (d == EX_TREE_LAST) {
        unsigned int *q = &g_primo[p];

        while (*q) q = &g_dopo[*q];
        *q = k;
    } else { g_dopo[k] = g_dopo[d]; g_dopo[d] = k; }
    return k;
}
ExTreeItem ex_tree_add(ExWindow t, ExTreeItem p, const char *s) { return ex_tree_insert(t, p, EX_TREE_LAST, s); }
int ex_tree_set_folder(ExWindow t, ExTreeItem i, int o) { (void)t; (void)i; (void)o; return 1; }
int ex_tree_expand(ExWindow t, ExTreeItem i, int o) { (void)t; (void)i; (void)o; return 1; }
int ex_tree_set_data(ExWindow t, ExTreeItem i, unsigned long d) { (void)t; g_dati[i] = d; return 1; }
unsigned long ex_tree_get_data(ExWindow t, ExTreeItem i) { (void)t; return g_dati[i]; }
static void stampa_albero(unsigned int p, int prof)
{
    unsigned int k;

    for (k = g_primo[p]; k; k = g_dopo[k]) {
        const ExcSimbolo *s = excodice_albero_voce(0, 0, 0);

        (void)s;
        printf("    %*s%s%s\n", prof * 2, "", g_testo[k], g_dati[k] ? "" : "/");
        stampa_albero(k, prof + 1);
    }
}

/* what the real area does with a key */
static void area_tasto(unsigned int k)
{
    unsigned int c = k & KBD_KEY_MASK;
    char *r = righe[cr];
    unsigned int l = (unsigned int)strlen(r);

    if (c == '\n') {
        char *dopo = strdup(r + cc);

        r[cc] = '\0';
        memmove(&righe[cr + 2], &righe[cr + 1], (nr - cr - 1) * sizeof(char *));
        righe[cr + 1] = dopo;
        nr++;
        cr++;
        cc = 0;
    } else if (c == '\b') {
        if (cc) { memmove(r + cc - 1, r + cc, l - cc + 1); cc--; }
    } else if (c == KBD_K_LEFT) { if (cc) cc--; }
    else if (c == KBD_K_RIGHT) { if (cc < l) cc++; }
    else if (c >= 0x20 && c < 0x7F) {
        char *n = (char *)malloc(l + 2);

        memcpy(n, r, cc);
        n[cc] = (char)c;
        memcpy(n + cc + 1, r + cc, l - cc + 1);
        free(r);
        righe[cr] = n;
        cc++;
    }
}

static ExcIndice *g_ix;
static int g_lingua;

static void batti(unsigned int k)
{
    if (g_fn && g_fn(g_dato, 0, k, EX_AREA_PRIMA)) return;
    area_tasto(k);
    if (g_fn) g_fn(g_dato, 0, k, EX_AREA_DOPO);
}

/* types a string; '\x01' = Ctrl+Space, '\x02' = Down, '\x1b' Esc, '\t' Tab */
static void scrivi(const char *s)
{
    for (; *s; s++) {
        unsigned int k = (unsigned char)*s;

        if (k == 1) k = ' ' | KBD_MOD_CTRL;
        else if (k == 2) k = KBD_K_DOWN;
        batti(k);
    }
}

static void mostra(const char *cosa)
{
    printf("  %-24s | riga %u: \"%s\"\n", cosa, cr + 1, righe[cr]);
    if (box_su) printf("  %-24s   box: %s\n", "", box);
    if (tip_su) printf("  %-24s   tip: %s\n", "", tip);
}

static void reindicizza(void)
{
    excodice_indice_righe(g_ix, g_lingua, (const char *const *)righe, nr, "inc");
}

static void carica(const char *file)
{
    static char buf[1 << 20];
    int fd = open(file, O_RDONLY);
    long n = fd >= 0 ? read(fd, buf, sizeof(buf) - 1) : -1;
    char *p, *q;

    if (fd >= 0) close(fd);
    if (n < 0) { printf("non leggo %s\n", file); exit(1); }
    buf[n] = '\0';
    while (nr) free(righe[--nr]);
    for (p = buf; *p; p = q) {
        q = strchr(p, '\n');
        if (!q) q = p + strlen(p);
        righe[nr++] = strndup(p, (size_t)(q - p));
        if (*q) q++;
    }
    if (nr == 0) righe[nr++] = strdup("");
    g_lingua = excodice_lingua(file);
    reindicizza();
}

/* puts the caret on a new line after line `dopo` (1-based) */
static void nuova_riga(unsigned int dopo)
{
    memmove(&righe[dopo + 1], &righe[dopo], (nr - dopo) * sizeof(char *));
    righe[dopo] = strdup("    ");
    nr++;
    cr = dopo;
    cc = 4;
}

int main(int argc, char **argv)
{
    ExcAiuto *a;
    unsigned int prima;

    g_ix = excodice_indice_nuovo();
    if (argc > 2) {
        /* random keys over a file: argv[1] the file, argv[2] the seed */
        static const unsigned int K[] = { 'a', 'b', 's', 'o', 'm', 'x', 'p', '_', '$', '.', '-', '>', ':', '(', ')',
                                          ',', ' ', '"', '<', ';', '=', '{', '}', '\n', '\b', '\t', 0x1B, 1, 2 };
        unsigned long seme = strtoul(argv[2], 0, 10);
        unsigned int i;

        carica(argv[1]);
        a = excodice_aiuto_attacca(0, g_lingua, g_ix);
        cr = nr / 2;
        cc = 0;
        for (i = 0; i < 4000; i++) {
            unsigned int k;

            seme = seme * 1103515245ul + 12345ul;
            k = K[(seme >> 16) % (sizeof(K) / sizeof(K[0]))];
            if (k == 1) k = ' ' | KBD_MOD_CTRL;
            else if (k == 2) k = ((seme >> 8) & 1) ? KBD_K_DOWN : KBD_K_UP;
            batti(k);
            if (cr >= nr) { printf("cursore fuori: %u/%u\n", cr, nr); return 1; }
            if (i % 97 == 0) reindicizza();
            if (i % 389 == 0 && g_fn) g_fn(g_dato, 0, (unsigned int)(seme % 7), EX_AREA_SCELTA);
            if (i % 211 == 0 && g_fn) g_fn(g_dato, 0, 0, EX_AREA_CLIC);
            if (nr > 4000) break;
        }
        excodice_albero(0, g_ix);
        excodice_aiuto_stacca(a);
        excodice_indice_libera(g_ix);
        ex_tree_clear(0);
        while (nr) free(righe[--nr]);
        return 0;
    }

    printf("== C\n");
    carica("campioni/esempio.c");
    a = excodice_aiuto_attacca(0, g_lingua, g_ix);
    nuova_riga(40);                               /* inside stampa() */
    scrivi("vo");            mostra("vo");
    scrivi("\t");            mostra("Tab");
    scrivi(" = so");         mostra("= so");
    scrivi("\n");            mostra("Invio sceglie");
    scrivi("(");             mostra("(");
    scrivi("1, ");           mostra("1, ");
    scrivi("2)");            mostra("2)");
    scrivi(";");             mostra(";");
    nuova_riga(cr + 1);
    scrivi("p->");           mostra("p->");
    scrivi("n");             mostra("p->n");
    scrivi("\x1b");          mostra("Esc");
    nuova_riga(cr + 1);
    scrivi("testa.");        mostra("testa.");
    nuova_riga(cr + 1);
    scrivi("mia_f");         mostra("mia_f (mio.h)");
    scrivi("\t(");           mostra("Tab (");
    nuova_riga(cr + 1);
    scrivi("pri");           mostra("pri (stdio.h)");
    scrivi("\x02\x02");      mostra("giu' giu'");
    nuova_riga(cr + 1);
    scrivi("printf(\"%d, %s\", ");  mostra("printf(\"%d, %s\", ");
    nuova_riga(cr + 1);
    scrivi("\x01");          mostra("Ctrl+Spazio");
    scrivi("\x1b");
    nuova_riga(cr + 1);
    scrivi("bu");            mostra("bu (locale)");
    scrivi("\x1b");
    /* a local of another function is not offered */
    nuova_riga(cr + 1);
    scrivi("risu");          mostra("risu (locale di somma)");
    scrivi("\x1b");

    printf("== C++\n");
    carica("campioni/esempio.cpp");
    excodice_aiuto_lingua(a, g_lingua, g_ix);
    nuova_riga(17);
    scrivi("geo::Forma::");  mostra("geo::Forma::");
    scrivi("\x1b");
    nuova_riga(cr + 1);
    scrivi("this->");        mostra("this->");
    scrivi("\x1b");
    nuova_riga(cr + 1);
    scrivi("massimo(");      mostra("massimo(");

    printf("== FreeBASIC\n");
    carica("campioni/esempio.bas");
    excodice_aiuto_lingua(a, g_lingua, g_ix);
    nuova_riga(20);
    scrivi("som");           mostra("som");
    scrivi("\t(");           mostra("Tab (");
    nuova_riga(cr + 1);
    scrivi("p->");           mostra("p->");
    scrivi("\x1b");
    nuova_riga(cr + 1);
    scrivi("dim x as inte"); mostra("as inte");

    printf("== Java\n");
    carica("campioni/Esempio.java");
    excodice_aiuto_lingua(a, g_lingua, g_ix);
    nuova_riga(16);
    scrivi("this.");         mostra("this.");
    scrivi("\x1b");
    nuova_riga(cr + 1);
    scrivi("Giorno.");       mostra("Giorno.");
    scrivi("\x1b");
    nuova_riga(cr + 1);
    scrivi("somma(");        mostra("somma(");

    printf("== Rust\n");
    carica("campioni/esempio.rs");
    excodice_aiuto_lingua(a, g_lingua, g_ix);
    nuova_riga(28);
    scrivi("p.");            mostra("p.");
    scrivi("\x1b");
    nuova_riga(cr + 1);
    scrivi("Punto::");       mostra("Punto::");
    scrivi("nuovo(");        mostra("nuovo(");
    scrivi("1, ");           mostra("1, ");

    printf("== PHP\n");
    carica("campioni/esempio.php");
    excodice_aiuto_lingua(a, g_lingua, g_ix);
    nuova_riga(24);
    scrivi("$fr");           mostra("$fr");
    scrivi("\x1b");
    nuova_riga(cr + 1);
    scrivi("$conto->");      mostra("$conto->");
    scrivi("v");             mostra("$conto->v");
    scrivi("\t(");           mostra("Tab (");
    nuova_riga(cr + 1);
    scrivi("str_rep");       mostra("str_rep");
    scrivi("\t(");           mostra("Tab (");

    printf("== HTML\n");
    carica("campioni/esempio.html");
    excodice_aiuto_lingua(a, g_lingua, g_ix);
    prima = nr;
    nuova_riga(13);
    righe[cr][0] = '\0';
    cc = 0;
    scrivi("<");             mostra("<");
    scrivi("di");            mostra("<di");
    scrivi("\t");            mostra("Tab");
    scrivi(" cl");           mostra("<div cl");
    /* 0.002: the guide (the user: "sty" gave style without its syntax) */
    scrivi("\x1b");
    free(righe[cr]);
    righe[cr] = strdup("<div class=\"x\">");
    nuova_riga(cr + 1);
    scrivi("sty");           mostra("sty (text)");
    scrivi("\t");            mostra("Tab: <style></style>");
    nuova_riga(cr + 1);
    scrivi("<p sty");        mostra("<p sty");
    scrivi("\t");            mostra("Tab: style=\"\" + properties");
    scrivi("col");           mostra("col");
    scrivi("\t");            mostra("Tab: color: + values");
    scrivi("bl");            mostra("bl");
    scrivi("\t;");           mostra("Tab ;");
    scrivi(" bor");          mostra(" bor");
    nuova_riga(cr + 1);
    scrivi("<p style=\"");   mostra("<p style=\" typed");
    scrivi("\x1b");
    nuova_riga(4);           /* inside <style> */
    righe[cr][0] = '\0';
    cc = 0;
    scrivi("di");            mostra("<style>: di");
    scrivi("\x1b");
    scrivi(" { mar");        mostra("<style>: div { mar");
    scrivi("\t");            mostra("Tab: margin:");
    scrivi("\x1b");
    righe[cr][0] = '\0';
    cc = 0;
    scrivi("a:h");           mostra("<style>: a:h (selector)");
    (void)prima;

    printf("== albero di esempio.c\n");
    carica("campioni/esempio.c");
    excodice_albero(0, g_ix);
    stampa_albero(0, 0);
    {
        static const char *const f[] = { "campioni/esempio.cpp", "campioni/esempio.bas", "campioni/Esempio.java",
                                         "campioni/esempio.rs", "campioni/esempio.php", "campioni/esempio.html", 0 };
        int k;

        for (k = 0; f[k]; k++) {
            printf("== albero di %s\n", f[k]);
            carica(f[k]);
            excodice_albero(0, g_ix);
            stampa_albero(0, 0);
        }
    }
    /* a tree item back to its line */
    {
        unsigned int k;

        for (k = 1; k <= g_nv; k++)
            if (g_testo[k] && !strcmp(g_testo[k], "incrementa()")) {
                const ExcSimbolo *s = excodice_albero_voce(0, g_ix, k);

                printf("  voce incrementa() -> riga %u colonna %u\n", s ? s->riga + 1 : 0, s ? s->col + 1 : 0);
            }
    }
    ex_tree_clear(0);

    excodice_aiuto_stacca(a);
    excodice_indice_libera(g_ix);
    while (nr) free(righe[--nr]);
    return 0;
}
