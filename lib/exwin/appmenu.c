/* =============================================================================
 * appmenu.c - the Start menu file (voce 140): read, write, change.
 * The format is in appmenu.h. Included by exwin.c (exwin.so) and by
 * netupdate.c (static), so: libc only, no fixed limits.
 * ============================================================================= */
#include "libc.h"
#include "appmenu.h"

/* --- small helpers ------------------------------------------------------- */
static void am_err(char *err, unsigned int n, const char *fmt, int riga, const char *cosa)
{
    if (!err || !n) return;
    snprintf(err, n, fmt, riga, cosa ? cosa : "");
}

static char *am_dup_n(const char *s, unsigned int n)
{
    char *d = (char *)malloc(n + 1);

    if (!d) return 0;
    memcpy(d, s, n);
    d[n] = 0;
    return d;
}

/* case-insensitive equality, ASCII */
static int am_ugual(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        char x = *a, y = *b;

        if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
        if (x != y) return 0;
    }
    return *a == *b;
}

/* &lt; &gt; &amp; back to < > &, in place */
static void am_decodifica(char *s)
{
    char *w = s;

    while (*s) {
        if (*s == '&' && strncmp(s, "&lt;", 4) == 0)       { *w++ = '<'; s += 4; }
        else if (*s == '&' && strncmp(s, "&gt;", 4) == 0)  { *w++ = '>'; s += 4; }
        else if (*s == '&' && strncmp(s, "&amp;", 5) == 0) { *w++ = '&'; s += 5; }
        else *w++ = *s++;
    }
    *w = 0;
}

/* trims blanks at both ends, in place; returns s */
static char *am_pulisci(char *s)
{
    char *e;

    while (*s == ' ' || *s == '\t' || *s == '\r') s++;
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) e--;
    *e = 0;
    return s;
}

/* the whole file in memory, 0-terminated */
static char *am_leggi(const char *path, char *err, unsigned int errlen)
{
    int          fd = open(path, O_RDONLY);
    char        *b = 0, *nb;
    unsigned int n = 0, posti = 0;
    int          r;

    if (fd < 0) { am_err(err, errlen, "%.0d%s: non si apre", 0, path); return 0; }
    for (;;) {
        if (n + 4096 + 1 > posti) {
            posti = posti ? posti * 2 : 8192;
            nb = (char *)realloc(b, posti);
            if (!nb) { free(b); close(fd); am_err(err, errlen, "%.0d%s: memoria finita", 0, path); return 0; }
            b = nb;
        }
        r = (int)read(fd, b + n, posti - n - 1);
        if (r < 0) { free(b); close(fd); am_err(err, errlen, "%.0d%s: errore di lettura", 0, path); return 0; }
        if (r == 0) break;
        n += (unsigned int)r;
    }
    close(fd);
    b[n] = 0;
    return b;
}

/* --- the tree ------------------------------------------------------------ */
static ExAppNode *am_nodo(int group, const char *name)
{
    ExAppNode *n = (ExAppNode *)malloc(sizeof(ExAppNode));

    if (!n) return 0;
    memset(n, 0, sizeof(*n));
    n->group = group;
    n->autostart = -1;
    n->name = strdup(name ? name : "");
    if (!n->name) { free(n); return 0; }
    return n;
}

/* into `in` after `after`; after = 0: first if `primo`, else last */
static void am_attacca(ExAppNode *in, ExAppNode *after, ExAppNode *n, int primo)
{
    n->parent = in;
    if (!after && !primo) after = in->last;
    n->prev = after;
    n->next = after ? after->next : in->first;
    if (n->next) n->next->prev = n; else in->last = n;
    if (after) after->next = n; else in->first = n;
}

static void am_stacca(ExAppNode *n)
{
    ExAppNode *p = n->parent;

    if (!p) return;
    if (n->prev) n->prev->next = n->next; else p->first = n->next;
    if (n->next) n->next->prev = n->prev; else p->last = n->prev;
    n->parent = n->next = n->prev = 0;
}

static void am_libera(ExAppNode *n)
{
    while (n->first) {
        ExAppNode *c = n->first;

        am_stacca(c);
        am_libera(c);
    }
    free(n->name);
    free(n->path);
    free(n->icon);
    free(n->other);
    free(n);
}

ExAppMenu *ex_appmenu_new(void)
{
    ExAppMenu *m = (ExAppMenu *)malloc(sizeof(ExAppMenu));

    if (!m) return 0;
    memset(m, 0, sizeof(*m));
    m->menu.group = m->hidden.group = 1;
    m->menu.autostart = m->hidden.autostart = -1;
    return m;
}

void ex_appmenu_free(ExAppMenu *m)
{
    ExAppNode *r[2];
    int        i;

    if (!m) return;
    r[0] = &m->menu;
    r[1] = &m->hidden;
    for (i = 0; i < 2; i++)
        while (r[i]->first) {
            ExAppNode *c = r[i]->first;

            am_stacca(c);
            am_libera(c);
        }
    free(m);
}

ExAppNode *ex_appmenu_add(ExAppNode *in, ExAppNode *after, int group, const char *name)
{
    ExAppNode *n;

    if (!in || !in->group || (after && after->parent != in)) return 0;
    n = am_nodo(group, name);
    if (n) am_attacca(in, after, n, 0);
    return n;
}

void ex_appmenu_remove(ExAppNode *n)
{
    if (!n || !n->parent) return;      /* the two roots are not removed */
    am_stacca(n);
    am_libera(n);
}

int ex_appmenu_move(ExAppNode *n, ExAppNode *in, ExAppNode *after)
{
    ExAppNode *p;

    if (!n || !n->parent || !in || !in->group || (after && after->parent != in) || after == n) return -1;
    for (p = in; p; p = p->parent) if (p == n) return -1;
    am_stacca(n);
    am_attacca(in, after, n, 1);
    return 0;
}

ExAppNode *ex_appmenu_group(ExAppNode *in, const char *path, int create)
{
    const char *s = path;

    if (!in || !in->group || !path) return 0;
    while (*s) {
        const char  *e = strchr(s, '/');
        unsigned int l = e ? (unsigned int)(e - s) : (unsigned int)strlen(s);
        ExAppNode   *c;

        if (l) {
            for (c = in->first; c; c = c->next)
                if (c->group && strlen(c->name) == l && strncmp(c->name, s, l) == 0) break;
            if (!c) {
                char *nm;

                if (!create) return 0;
                nm = am_dup_n(s, l);
                if (!nm) return 0;
                c = ex_appmenu_add(in, 0, 1, nm);
                free(nm);
                if (!c) return 0;
            }
            in = c;
        }
        if (!e) break;
        s = e + 1;
    }
    return in;
}

static ExAppNode *am_cerca(ExAppNode *in, const char *path)
{
    ExAppNode *c, *t;

    for (c = in->first; c; c = c->next) {
        if (!c->group && c->path && strcmp(c->path, path) == 0) return c;
        if (c->group && (t = am_cerca(c, path)) != 0) return t;
    }
    return 0;
}

ExAppNode *ex_appmenu_find(ExAppMenu *m, const char *program_path)
{
    ExAppNode *t;

    if (!m || !program_path) return 0;
    t = am_cerca(&m->menu, program_path);
    return t ? t : am_cerca(&m->hidden, program_path);
}

unsigned int ex_appmenu_count(const ExAppNode *in)
{
    const ExAppNode *c;
    unsigned int     n = 0;

    if (!in) return 0;
    for (c = in->first; c; c = c->next) n += c->group ? ex_appmenu_count(c) : 1;
    return n;
}

int ex_appmenu_set(ExAppNode *n, int field, const char *s)
{
    char **dove, *v = 0;

    if (!n) return -1;
    if (field == EX_APP_NAME) dove = &n->name;
    else if (field == EX_APP_PATH) dove = &n->path;
    else if (field == EX_APP_ICON) dove = &n->icon;
    else return -1;
    if (s && *s) { v = strdup(s); if (!v) return -1; }
    else if (field == EX_APP_NAME) return -1;
    free(*dove);
    *dove = v;
    return 0;
}

/* --- reading the .cfg ---------------------------------------------------- */
static int am_numero(const char *s, unsigned int *v)
{
    unsigned int n = 0;

    if (!*s) return -1;
    for (; *s; s++) {
        if (*s < '0' || *s > '9' || n > 400000000u) return -1;
        n = n * 10 + (unsigned int)(*s - '0');
    }
    *v = n;
    return 0;
}

static int am_altro(ExAppNode *p, const char *tag)
{
    unsigned int l = p->other ? (unsigned int)strlen(p->other) : 0;
    char        *nb = (char *)realloc(p->other, l + strlen(tag) + 4);

    if (!nb) return -1;
    p->other = nb;
    snprintf(nb + l, strlen(tag) + 4, "%s<%s>", l ? "\n" : "", tag);
    return 0;
}

ExAppMenu *ex_appmenu_load(const char *path, char *err, unsigned int errlen)
{
    char       *b = am_leggi(path, err, errlen), *s;
    ExAppMenu  *m;
    ExAppNode  *cur = 0, *prog = 0;
    int         riga = 1, inizio = 1, sez = 0;    /* sez: 1 mainmenu, 2 hidden */
    const char *perche = 0, *tag = "";

    if (!b) return 0;
    m = ex_appmenu_new();
    if (!m) { free(b); am_err(err, errlen, "%.0d%smemoria finita", 0, 0); return 0; }
    for (s = b; *s; ) {
        char *t, *e, *nome, *val;

        if (*s == '\n') { riga++; inizio = 1; s++; continue; }
        if (*s == ' ' || *s == '\t' || *s == '\r') { s++; continue; }
        if (*s == '#' && inizio) { while (*s && *s != '\n') s++; continue; }
        inizio = 0;
        if (*s != '<') { perche = "riga %d: testo fuori da un'etichetta (%s)"; break; }
        t = s + 1;
        for (e = t; *e && *e != '>' && *e != '\n'; e++) ;
        if (*e != '>') { perche = "riga %d: etichetta non chiusa da > (%s)"; break; }
        *e = 0;
        s = e + 1;
        val = strchr(t, '=');
        if (val) *val++ = 0;
        nome = am_pulisci(t);
        tag = nome;
        if (val) { val = am_pulisci(val); am_decodifica(val); }

        if (am_ugual(nome, "mainmenu") || am_ugual(nome, "hiddenprogram")) {
            if (sez) { perche = "riga %d: <%s> dentro un'altra sezione"; break; }
            sez = am_ugual(nome, "mainmenu") ? 1 : 2;
            cur = sez == 1 ? &m->menu : &m->hidden;
        } else if (am_ugual(nome, "/mainmenu") || am_ugual(nome, "/hiddenprogram")) {
            int quale = am_ugual(nome, "/mainmenu") ? 1 : 2;

            if (sez != quale || prog || cur != (quale == 1 ? &m->menu : &m->hidden)) {
                perche = prog ? "riga %d: <%s> con un <program> aperto"
                              : "riga %d: <%s> senza la sua apertura o con un <submenu> aperto";
                break;
            }
            sez = 0;
            cur = 0;
        } else if (am_ugual(nome, "submenu")) {
            if (!sez || prog) { perche = "riga %d: <submenu> fuori posto%s"; break; }
            if (!val || !*val) { perche = "riga %d: <submenu> senza nome (<submenu=Nome>)%s"; break; }
            cur = ex_appmenu_add(cur, 0, 1, val);
            if (!cur) { perche = "riga %d: memoria finita%s"; break; }
        } else if (am_ugual(nome, "/submenu")) {
            if (!sez || prog || !cur || !cur->parent) { perche = "riga %d: </submenu> fuori posto%s"; break; }
            cur = cur->parent;
        } else if (am_ugual(nome, "program")) {
            if (!sez || prog) { perche = "riga %d: <program> fuori posto%s"; break; }
            prog = ex_appmenu_add(cur, 0, 0, "");
            if (!prog) { perche = "riga %d: memoria finita%s"; break; }
        } else if (am_ugual(nome, "/program")) {
            if (!prog) { perche = "riga %d: </program> senza <program>%s"; break; }
            if (!prog->name[0]) { perche = "riga %d: programma senza <programname=...>%s"; break; }
            if (!prog->path) { perche = "riga %d: programma senza <programpath=...>%s"; break; }
            prog = 0;
        } else if (!prog) {
            perche = "riga %d: <%s> fuori da un <program>";
            break;
        } else if (am_ugual(nome, "programname")) {
            if (!val || !*val || ex_appmenu_set(prog, EX_APP_NAME, val)) { perche = "riga %d: nome vuoto%s"; break; }
        } else if (am_ugual(nome, "programpath")) {
            if (!val || !*val || ex_appmenu_set(prog, EX_APP_PATH, val)) { perche = "riga %d: percorso vuoto%s"; break; }
        } else if (am_ugual(nome, "programicon")) {
            if (ex_appmenu_set(prog, EX_APP_ICON, val)) { perche = "riga %d: memoria finita%s"; break; }
        } else if (am_ugual(nome, "programram")) {
            if (!val || am_numero(val, &prog->ram)) { perche = "riga %d: <programram=...> vuole i megabyte%s"; break; }
        } else if (am_ugual(nome, "root")) {
            unsigned int si = 1;

            if (val && am_numero(val, &si)) { perche = "riga %d: <root=...> vuole 1 o 0%s"; break; }
            prog->root = si != 0;
        } else if (am_ugual(nome, "autostart")) {
            unsigned int sec = 0;

            if (val && am_numero(val, &sec)) { perche = "riga %d: <autostart=...> vuole i secondi%s"; break; }
            prog->autostart = (int)sec;
        } else {
            /* a tag of a later version: kept as written */
            char tag[600];

            snprintf(tag, sizeof(tag), "%s%s%s", nome, val ? "=" : "", val ? val : "");
            if (am_altro(prog, tag)) { perche = "riga %d: memoria finita%s"; break; }
        }
    }
    if (!perche && prog) perche = "riga %d: manca </program>%s";
    if (!perche && sez) perche = sez == 1 ? "riga %d: manca </mainmenu>%s" : "riga %d: manca </hiddenprogram>%s";
    if (perche) {
        char cosa[48];

        /* the message names the tag (<%s>) or shows the text where it stopped */
        snprintf(cosa, sizeof(cosa), "%.40s", s);
        if (strchr(cosa, '\n')) *strchr(cosa, '\n') = 0;
        am_err(err, errlen, perche, riga, strstr(perche, "<%s>") ? tag : cosa);
        free(b);
        ex_appmenu_free(m);
        return 0;
    }
    free(b);
    return m;
}

/* --- reading the old .txt ------------------------------------------------ */
/* One line "Group/Sub/Name | path | icon | ram=N" (changed in place) into m.
 * 0 = added or not a program line, -1 = out of memory. */
static int am_riga_txt(ExAppMenu *m, char *r)
{
    char      *campo[4], *sl, *nome;
    ExAppNode *in = &m->menu, *p;
    int        k = 0;

    if (!strchr(r, '|')) return 0;
    memset(campo, 0, sizeof(campo));
    campo[k++] = r;
    for (; *r && k < 4; r++) if (*r == '|') { *r = 0; campo[k++] = r + 1; }
    for (k = 0; k < 4; k++) if (campo[k]) campo[k] = am_pulisci(campo[k]);
    if (!campo[0][0] || !campo[1] || !campo[1][0]) return 0;
    nome = campo[0];
    sl = strrchr(nome, '/');
    if (sl) {
        *sl = 0;
        in = ex_appmenu_group(&m->menu, nome, 1);
        nome = sl + 1;
    }
    p = in ? ex_appmenu_add(in, 0, 0, nome) : 0;
    if (!p || ex_appmenu_set(p, EX_APP_PATH, campo[1]) || ex_appmenu_set(p, EX_APP_ICON, campo[2]))
        return -1;
    if (campo[3] && strncmp(campo[3], "ram=", 4) == 0) (void)am_numero(campo[3] + 4, &p->ram);
    return 0;
}

ExAppNode *ex_appmenu_add_line(ExAppMenu *m, const char *line)
{
    char      *c, *r;
    ExAppNode *p = 0;

    if (!m || !line || !(c = strdup(line))) return 0;
    r = am_pulisci(c);
    if (am_riga_txt(m, r) == 0) {
        /* the program just added is the last one of its group: find it again
         * by the path, the second field */
        char *a = strchr(line, '|'), *e, *pe;

        if (a) {
            a++;
            while (*a == ' ' || *a == '\t') a++;
            e = a;
            while (*e && *e != '|' && *e != '\n' && *e != '\r') e++;
            while (e > a && (e[-1] == ' ' || e[-1] == '\t')) e--;
            pe = am_dup_n(a, (unsigned int)(e - a));
            if (pe) { p = am_cerca(&m->menu, pe); free(pe); }
        }
    }
    free(c);
    return p;
}

ExAppMenu *ex_appmenu_load_txt(const char *path, char *err, unsigned int errlen)
{
    char      *b = am_leggi(path, err, errlen), *s, *avvio = 0;
    ExAppMenu *m;

    if (!b) return 0;
    m = ex_appmenu_new();
    if (!m) { free(b); am_err(err, errlen, "%.0d%smemoria finita", 0, 0); return 0; }
    for (s = b; s && *s; ) {
        char *e = strchr(s, '\n'), *r;

        if (e) *e = 0;
        r = am_pulisci(s);
        s = e ? e + 1 : 0;
        if (!*r || *r == '#') continue;
        if (*r == '@') {
            if (strncmp(r, "@avvio", 6) == 0 && (r[6] == ' ' || r[6] == '\t')) avvio = am_pulisci(r + 7);
            continue;
        }
        if (am_riga_txt(m, r) < 0) {
            free(b); ex_appmenu_free(m);
            am_err(err, errlen, "%.0d%smemoria finita", 0, 0);
            return 0;
        }
    }
    if (avvio && *avvio) {
        ExAppNode *p = ex_appmenu_find(m, avvio);

        if (!p) {
            const char *nome = strrchr(avvio, '/');

            p = ex_appmenu_add(&m->hidden, 0, 0, nome ? nome + 1 : avvio);
            if (p) (void)ex_appmenu_set(p, EX_APP_PATH, avvio);
        }
        if (p) p->autostart = 0;
    }
    free(b);
    return m;
}

ExAppMenu *ex_appmenu_load_system(int *from_txt, char *err, unsigned int errlen)
{
    struct stat st;

    if (from_txt) *from_txt = 0;
    if (stat(EX_APPMENU_CFG, &st) == 0) return ex_appmenu_load(EX_APPMENU_CFG, err, errlen);
    if (from_txt) *from_txt = 1;
    return ex_appmenu_load_txt(EX_APPMENU_TXT, err, errlen);
}

/* --- writing ------------------------------------------------------------- */
typedef struct { char *b; unsigned int n, posti; int ko; } AmBuf;

static void am_metti(AmBuf *o, const char *s, unsigned int l)
{
    if (o->ko) return;
    if (o->n + l + 1 > o->posti) {
        unsigned int np = o->posti ? o->posti : 4096;
        char        *nb;

        while (o->n + l + 1 > np) np *= 2;
        nb = (char *)realloc(o->b, np);
        if (!nb) { o->ko = 1; return; }
        o->b = nb;
        o->posti = np;
    }
    memcpy(o->b + o->n, s, l);
    o->n += l;
    o->b[o->n] = 0;
}

static void am_testo(AmBuf *o, const char *s) { am_metti(o, s, (unsigned int)strlen(s)); }

static void am_rientro(AmBuf *o, int liv)
{
    int i;

    for (i = 0; i < liv; i++) am_metti(o, "  ", 2);
}

/* a value, with < > & written as entities and line ends as blanks */
static void am_valore(AmBuf *o, const char *s)
{
    for (; *s; s++) {
        if (*s == '<') am_testo(o, "&lt;");
        else if (*s == '>') am_testo(o, "&gt;");
        else if (*s == '&') am_testo(o, "&amp;");
        else if (*s == '\n' || *s == '\r') am_metti(o, " ", 1);
        else am_metti(o, s, 1);
    }
}

static void am_campo(AmBuf *o, int liv, const char *tag, const char *v)
{
    am_rientro(o, liv);
    am_testo(o, "<");
    am_testo(o, tag);
    am_testo(o, "=");
    am_valore(o, v);
    am_testo(o, ">\n");
}

static void am_scrivi_gruppo(AmBuf *o, const ExAppNode *g, int liv)
{
    const ExAppNode *c;
    char             num[24];

    for (c = g->first; c; c = c->next) {
        if (c->group) {
            am_campo(o, liv, "submenu", c->name);
            am_scrivi_gruppo(o, c, liv + 1);
            am_rientro(o, liv);
            am_testo(o, "</submenu>\n");
            continue;
        }
        am_rientro(o, liv);
        am_testo(o, "<program>\n");
        am_campo(o, liv + 1, "programname", c->name);
        am_campo(o, liv + 1, "programpath", c->path ? c->path : "");
        if (c->icon) am_campo(o, liv + 1, "programicon", c->icon);
        if (c->ram) { snprintf(num, sizeof(num), "%u", c->ram); am_campo(o, liv + 1, "programram", num); }
        if (c->root) am_campo(o, liv + 1, "root", "1");
        if (c->autostart == 0) { am_rientro(o, liv + 1); am_testo(o, "<autostart>\n"); }
        else if (c->autostart > 0) {
            snprintf(num, sizeof(num), "%d", c->autostart);
            am_campo(o, liv + 1, "autostart", num);
        }
        if (c->other) {
            const char *s = c->other;

            while (*s) {
                const char *e = strchr(s, '\n');
                unsigned int l = e ? (unsigned int)(e - s) : (unsigned int)strlen(s);

                am_rientro(o, liv + 1);
                am_metti(o, s, l);
                am_testo(o, "\n");
                s += l + (e ? 1 : 0);
            }
        }
        am_rientro(o, liv);
        am_testo(o, "</program>\n");
    }
}

static int am_testo_tutto(const ExAppMenu *m, AmBuf *po)
{
    AmBuf o;

    memset(&o, 0, sizeof(o));
    am_testo(&o,
        "# Il menu Avvio di EX-OS (voce 140). Lo scrivono Impostazioni, netupdate e\n"
        "# chiunque con un editore di testo: contano le etichette, non il rientro.\n"
        "# <submenu=Nome> ... </submenu> e' un gruppo, anche dentro un altro;\n"
        "# <program> ha <programname=>, <programpath=>, <programicon=>, <programram=MB>\n"
        "# e <autostart> (parte con la scrivania) o <autostart=secondi>;\n"
        "# <root=1>: parte da root, chiedendo la password dell'utente.\n"
        "# <hiddenprogram> come <mainmenu>, ma le voci non si vedono nel menu.\n"
        "# Nei valori < > & si scrivono &lt; &gt; &amp;\n"
        "<mainmenu>\n");
    am_scrivi_gruppo(&o, &m->menu, 1);
    am_testo(&o, "</mainmenu>\n<hiddenprogram>\n");
    am_scrivi_gruppo(&o, &m->hidden, 1);
    am_testo(&o, "</hiddenprogram>\n");
    if (o.ko) { free(o.b); return -1; }
    *po = o;
    return 0;
}

char *ex_appmenu_text(const ExAppMenu *m, unsigned int *len)
{
    AmBuf o;

    if (!m || am_testo_tutto(m, &o) != 0) return 0;
    if (len) *len = o.n;
    if (!o.b) return strdup("");
    o.b[o.n] = 0;      /* am_metti keeps one byte more */
    return o.b;
}

int ex_appmenu_save(const ExAppMenu *m, const char *path, char *err, unsigned int errlen)
{
    AmBuf        o;
    char         tmp[1024];
    int          fd;
    unsigned int fatto = 0;

    if (!m || !path) return -1;
    if (am_testo_tutto(m, &o) != 0) { am_err(err, errlen, "%.0d%smemoria finita", 0, 0); return -1; }
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) { free(o.b); am_err(err, errlen, "%.0d%s: non si crea", 0, tmp); return -1; }
    while (fatto < o.n) {
        int r = (int)write(fd, o.b + fatto, o.n - fatto);

        if (r <= 0) break;
        fatto += (unsigned int)r;
    }
    free(o.b);
    if (close(fd) != 0 || fatto < o.n) {
        unlink(tmp);
        am_err(err, errlen, "%.0d%s: scrittura non riuscita (disco pieno?)", 0, tmp);
        return -1;
    }
    if (rename(tmp, path) != 0) {
        unlink(tmp);
        am_err(err, errlen, "%.0d%s: non si sostituisce", 0, path);
        return -1;
    }
    return 0;
}

/* --- merging --------------------------------------------------------------- */
/* The group of `dst` that stands where `g` stands in its own menu (same names
 * from the root down), made if missing. */
static ExAppNode *am_catena(ExAppNode *droot, const ExAppNode *sroot, const ExAppNode *g)
{
    ExAppNode *su, *c;

    if (g == sroot) return droot;
    su = am_catena(droot, sroot, g->parent);
    if (!su) return 0;
    for (c = su->first; c; c = c->next)
        if (c->group && strcmp(c->name, g->name) == 0) return c;
    return ex_appmenu_add(su, 0, 1, g->name);
}

static int am_in(const ExAppNode *n, const ExAppNode *root)
{
    for (; n; n = n->parent) if (n == root) return 1;
    return 0;
}

static int am_unisci(ExAppMenu *d, const ExAppMenu *s, const ExAppNode *sroot, const ExAppNode *g,
                     int (*keep)(const char *), int how)
{
    const ExAppNode *c;
    int              n = 0;
    ExAppNode       *droot = sroot == &s->menu ? &d->menu : &d->hidden;

    for (c = g->first; c; c = c->next) {
        ExAppNode *x, *in;

        if (c->group) { n += am_unisci(d, s, sroot, c, keep, how); continue; }
        if (!c->path) continue;
        x = ex_appmenu_find(d, c->path);
        if (x) {
            if ((how & EX_MERGE_AUTOSTART) && c->autostart >= 0) x->autostart = c->autostart;
            /* (0.040, voce 152) the system's menu says a program needs root:
             * that is a fact about the program, not a taste of the user */
            if (c->root) x->root = 1;
            if ((how & EX_MERGE_HIDDEN) && am_in(x, &d->hidden) != (sroot == &s->hidden) &&
                (in = am_catena(droot, sroot, c->parent)) != 0)
                ex_appmenu_move(x, in, in->last);
            continue;
        }
        if (keep && !keep(c->path)) continue;
        in = am_catena(droot, sroot, c->parent);
        x = in ? ex_appmenu_add(in, 0, 0, c->name) : 0;
        if (!x) continue;
        ex_appmenu_set(x, EX_APP_PATH, c->path);
        ex_appmenu_set(x, EX_APP_ICON, c->icon);
        x->ram = c->ram;
        x->root = c->root;
        x->autostart = c->autostart;
        if (c->other) x->other = strdup(c->other);
        n++;
    }
    return n;
}

int ex_appmenu_merge(ExAppMenu *dst, const ExAppMenu *src, int (*keep)(const char *), int how)
{
    if (!dst || !src) return 0;
    return am_unisci(dst, src, &src->menu, &src->menu, keep, how) +
           am_unisci(dst, src, &src->hidden, &src->hidden, keep, how);
}
