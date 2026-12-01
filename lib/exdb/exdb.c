/* =============================================================================
 * exdb.c - /exwin/lib/exdb.so: sources of rows for the grid (see exdb.h)
 *
 * Three parts: the generic layer (open, profile, providers by name), the
 * providers built in (csv, mariadb), and the grid's binding (what was read,
 * what the grid shows now, what changed).
 *
 * ! WHAT CHANGED IS FOUND BY COMPARING, not by listening to the grid: after
 * a load the text of every cell is kept as the grid shows it (a date typed
 * 3/12/2026 is 2026-12-03 there), and at save time a cell is changed
 * if its text is not that one. Each row carries its record's number as a row
 * tag (ex_grid_set_row_tag), which moves with it if rows are inserted above:
 * tag 0 = a new row, a number no row carries any more = a deleted record.
 * ============================================================================= */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <fcntl.h>
#include <dlfcn.h>
#include "exdb.h"

#define ERR_MAX 512

struct ExDb {
    const ExDbProvider *p;
    void               *h;
    void               *lib;    /* exdb_<name>.so, if the provider is one */
    char                err[ERR_MAX];
};

static char g_ultimo[ERR_MAX];

static void err_metti(char *err, unsigned int max, const char *a, const char *b)
{
    snprintf(err, max, "%s%s", a, b ? b : "");
}

/* --- growing strings ------------------------------------------------------ */
typedef struct { char *s; size_t n, posti; int male; } Sb;

static void sb_add_n(Sb *b, const char *t, size_t l)
{
    if (b->male) return;
    if (b->n + l + 1 > b->posti) {
        size_t posti = b->posti ? b->posti : 256;
        char  *n;

        while (posti < b->n + l + 1) posti *= 2;
        n = (char *)realloc(b->s, posti);
        if (!n) { b->male = 1; return; }
        b->s = n; b->posti = posti;
    }
    memcpy(b->s + b->n, t, l);
    b->n += l;
    b->s[b->n] = '\0';
}
static void sb_add(Sb *b, const char *t) { sb_add_n(b, t, strlen(t)); }

static char *sdup_n(const char *s, size_t l)
{
    char *d = (char *)malloc(l + 1);

    if (d) { memcpy(d, s, l); d[l] = '\0'; }
    return d;
}
static char *sdup(const char *s) { return s ? sdup_n(s, strlen(s)) : 0; }

/* --- rows ------------------------------------------------------------------ */
void ex_db_rows_free(ExDbRows *r)
{
    unsigned int i;

    if (!r) return;
    for (i = 0; i < r->ncol; i++) free(r->nome ? r->nome[i] : 0);
    if (r->cella) for (i = 0; i < r->ncol * r->nrig; i++) free(r->cella[i]);
    free(r->nome); free(r->tipo); free(r->chiave); free(r->larg);
    free(r->cella); free(r->tabella);
    memset(r, 0, sizeof(*r));
}

static int righe_colonne(ExDbRows *r, unsigned int ncol)
{
    r->ncol = ncol;
    r->nome = (char **)calloc(ncol ? ncol : 1, sizeof(char *));
    r->tipo = (int *)calloc(ncol ? ncol : 1, sizeof(int));
    r->chiave = (int *)calloc(ncol ? ncol : 1, sizeof(int));
    r->larg = (int *)calloc(ncol ? ncol : 1, sizeof(int));
    return r->nome && r->tipo && r->chiave && r->larg;
}

/* room for one more row; returns its first cell */
static char **righe_nuova(ExDbRows *r, unsigned int *posti)
{
    if (r->nrig == *posti) {
        unsigned int p = *posti ? *posti * 2 : 64;
        char **n = (char **)realloc(r->cella, (size_t)p * (r->ncol ? r->ncol : 1) * sizeof(char *));

        if (!n) return 0;
        r->cella = n; *posti = p;
    }
    memset(&r->cella[r->nrig * r->ncol], 0, r->ncol * sizeof(char *));
    return &r->cella[r->nrig++ * r->ncol];
}

/* =============================================================================
 * CSV: csv:/path/file.csv. First line the names; ',' or ';' (the one the
 * first line has more of), quotes as RFC 4180. Types guessed from the values.
 * Saving writes the whole file again (a .tmp, then rename), refused if the
 * file changed since it was read.
 * ============================================================================= */
typedef struct { char *perc; char sep; long dim; long tempo; } Csv;

static void *csv_apri(const char *dove, const char *u, const char *p, char *err, unsigned int max)
{
    Csv *c;

    (void)u; (void)p;
    if (!dove || !dove[0]) { err_metti(err, max, "csv: manca il percorso del file", 0); return 0; }
    c = (Csv *)calloc(1, sizeof(Csv));
    if (!c || !(c->perc = sdup(dove))) { free(c); err_metti(err, max, "memoria finita", 0); return 0; }
    c->sep = ',';
    return c;
}

static char *file_tutto(const char *p, long *dim)
{
    int    fd = open(p, O_RDONLY, 0);
    Sb     b = {0, 0, 0, 0};
    char   buf[4096];
    long   n;

    if (fd < 0) return 0;
    while ((n = (long)read(fd, buf, sizeof(buf))) > 0) sb_add_n(&b, buf, (size_t)n);
    close(fd);
    if (b.male) { free(b.s); return 0; }
    if (!b.s) sb_add(&b, "");
    *dim = (long)b.n;
    return b.s;
}

/* one field from s; returns where the next starts; *fine = 1 at end of line */
static const char *csv_campo(const char *s, char sep, Sb *out, int *fine)
{
    *fine = 0;
    if (*s == '"') {
        s++;
        for (;;) {
            if (!*s) break;
            if (*s == '"') { if (s[1] == '"') { sb_add_n(out, s, 1); s += 2; continue; } s++; break; }
            sb_add_n(out, s++, 1);
        }
        while (*s && *s != sep && *s != '\n') s++;     /* junk after the quote */
    } else {
        const char *a = s;

        while (*s && *s != sep && *s != '\n') s++;
        sb_add_n(out, a, (size_t)(s - a));
        if (out->n && out->s[out->n - 1] == '\r') out->s[--out->n] = '\0';
    }
    if (*s == sep) return s + 1;
    *fine = 1;
    return *s == '\n' ? s + 1 : s;
}

static int csv_tipo_di(const char *v)
{
    const char *p = v;
    int punti = 0, cifre = 0;

    if (!*v) return -1;
    if (strlen(v) == 10 && v[4] == '-' && v[7] == '-') return EX_GRID_DATE;
    if (*p == '-' || *p == '+') p++;
    for (; *p; p++) {
        if (*p >= '0' && *p <= '9') cifre++;
        else if (*p == '.') punti++;
        else return EX_GRID_TEXT;
    }
    if (!cifre || punti > 1) return EX_GRID_TEXT;
    return punti ? EX_GRID_DOUBLE : EX_GRID_INT;
}

static int csv_leggi(void *h, const char *sorgente, ExDbRows *out, char *err, unsigned int max)
{
    Csv         *c = (Csv *)h;
    long         dim = 0;
    char        *t = file_tutto(c->perc, &dim);
    const char  *s, *q;
    unsigned int ncol = 0, posti = 0, i, virgole = 0, punti = 0;
    int          fine, dentro = 0;
    struct stat  st;

    (void)sorgente;
    if (!t) { err_metti(err, max, "csv: non si apre ", c->perc); return -1; }
    for (q = t; *q && (*q != '\n' || dentro); q++) {
        if (*q == '"') dentro = !dentro;
        else if (!dentro && *q == ',') virgole++;
        else if (!dentro && *q == ';') punti++;
    }
    c->sep = punti > virgole ? ';' : ',';
    /* the names */
    {
        Sb f = {0, 0, 0, 0};
        char **nomi = 0;

        s = t;
        do {
            char **n2;

            f.n = 0; if (f.s) f.s[0] = '\0';
            s = csv_campo(s, c->sep, &f, &fine);
            n2 = (char **)realloc(nomi, (ncol + 1) * sizeof(char *));
            if (!n2) break;
            nomi = n2;
            nomi[ncol++] = sdup(f.s ? f.s : "");
        } while (!fine && *s);
        free(f.s);
        if (!righe_colonne(out, ncol)) { free(t); err_metti(err, max, "memoria finita", 0); return -1; }
        for (i = 0; i < ncol; i++) { out->nome[i] = nomi[i]; out->tipo[i] = -1; }
        free(nomi);
    }
    while (*s) {
        Sb     f = {0, 0, 0, 0};
        char **r;

        if (*s == '\n' || (*s == '\r' && s[1] == '\n')) { s += *s == '\r' ? 2 : 1; continue; }
        if (!(r = righe_nuova(out, &posti))) break;
        i = 0;
        do {
            f.n = 0; if (f.s) f.s[0] = '\0';
            s = csv_campo(s, c->sep, &f, &fine);
            if (i < ncol) r[i] = sdup(f.s ? f.s : "");
            i++;
        } while (!fine && *s);
        free(f.s);
    }
    free(t);
    /* a column's type: the one all its values agree on, text otherwise */
    for (i = 0; i < ncol; i++) {
        unsigned int k, lmax = (unsigned int)strlen(out->nome[i]);
        int tipo = -1;

        for (k = 0; k < out->nrig; k++) {
            const char *v = out->cella[k * ncol + i];
            int tv = v ? csv_tipo_di(v) : -1;

            if (v && strlen(v) > lmax) lmax = (unsigned int)strlen(v);
            if (tv < 0) continue;
            if (tipo < 0) tipo = tv;
            else if (tipo != tv) tipo = (tipo == EX_GRID_INT && tv == EX_GRID_DOUBLE) ||
                                        (tipo == EX_GRID_DOUBLE && tv == EX_GRID_INT)
                                        ? EX_GRID_DOUBLE : EX_GRID_TEXT;
        }
        out->tipo[i] = tipo < 0 ? EX_GRID_TEXT : tipo;
        out->larg[i] = (int)lmax;
    }
    if (stat(c->perc, &st) == 0) { c->dim = (long)st.st_size; c->tempo = (long)st.st_mtime; }
    out->tabella = sdup(c->perc);
    return 0;
}

static void csv_scrivi_campo(Sb *b, const char *v, char sep)
{
    const char *p;

    if (!v) v = "";
    for (p = v; *p; p++) if (*p == sep || *p == '"' || *p == '\n' || *p == '\r') break;
    if (!*p && !(v[0] == ' ')) { sb_add(b, v); return; }
    sb_add(b, "\"");
    for (p = v; *p; p++) { if (*p == '"') sb_add(b, "\""); sb_add_n(b, p, 1); }
    sb_add(b, "\"");
}

static int csv_salva(void *h, const char *sorgente, const ExDbRows *letto,
                     const ExDbChange *mod, unsigned int nmod, char *err, unsigned int max)
{
    Csv         *c = (Csv *)h;
    struct stat  st;
    Sb           b = {0, 0, 0, 0};
    unsigned int i, k;
    char        *tmp;
    char         s2[2] = { c->sep, 0 };
    int          fd;

    (void)sorgente;
    if (stat(c->perc, &st) == 0 && ((long)st.st_size != c->dim || (long)st.st_mtime != c->tempo))
        return 1;               /* someone wrote it meanwhile */
    for (k = 0; k < letto->ncol; k++) {
        if (k) sb_add(&b, s2);
        csv_scrivi_campo(&b, letto->nome[k], c->sep);
    }
    sb_add(&b, "\n");
    for (i = 0; i < nmod; i++) {
        if (!mod[i].dopo) continue;
        for (k = 0; k < letto->ncol; k++) {
            if (k) sb_add(&b, s2);
            csv_scrivi_campo(&b, mod[i].dopo[k], c->sep);
        }
        sb_add(&b, "\n");
    }
    if (b.male) { free(b.s); err_metti(err, max, "memoria finita", 0); return -1; }
    tmp = (char *)malloc(strlen(c->perc) + 5);
    if (!tmp) { free(b.s); err_metti(err, max, "memoria finita", 0); return -1; }
    sprintf(tmp, "%s.tmp", c->perc);
    fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0 || write(fd, b.s, b.n) != (long)b.n) {
        if (fd >= 0) close(fd);
        unlink(tmp); free(tmp); free(b.s);
        err_metti(err, max, "csv: non si scrive ", c->perc);
        return -1;
    }
    close(fd);
    free(b.s);
    if (rename(tmp, c->perc) != 0) {
        unlink(tmp); free(tmp);
        err_metti(err, max, "csv: non si sostituisce ", c->perc);
        return -1;
    }
    free(tmp);
    if (stat(c->perc, &st) == 0) { c->dim = (long)st.st_size; c->tempo = (long)st.st_mtime; }
    return 0;
}

static void csv_chiudi(void *h)
{
    Csv *c = (Csv *)h;

    if (c) { free(c->perc); free(c); }
}

static const ExDbProvider g_csv = { "csv", csv_apri, csv_leggi, csv_salva, 0, csv_chiudi };

/* =============================================================================
 * MariaDB: mariadb://host[:port]/database, through libmariadb.so.3 opened
 * the first time (only who uses it needs [mariadb-connector]).
 * ============================================================================= */
#include <mysql.h>

static struct {
    void *lib;
    MYSQL *(*init)(MYSQL *);
    int (*options)(MYSQL *, enum mysql_option, const void *);
    MYSQL *(*connect)(MYSQL *, const char *, const char *, const char *, const char *,
                      unsigned int, const char *, unsigned long);
    const char *(*error)(MYSQL *);
    int (*query)(MYSQL *, const char *);
    MYSQL_RES *(*store)(MYSQL *);
    unsigned int (*nfield)(MYSQL_RES *);
    MYSQL_FIELD *(*field)(MYSQL_RES *, unsigned int);
    MYSQL_ROW (*row)(MYSQL_RES *);
    unsigned long *(*lengths)(MYSQL_RES *);
    void (*free_res)(MYSQL_RES *);
    void (*close)(MYSQL *);
    unsigned long (*escape)(MYSQL *, char *, const char *, unsigned long);
    unsigned long long (*affected)(MYSQL *);
    my_bool (*autocommit)(MYSQL *, my_bool);
    my_bool (*commit)(MYSQL *);
    my_bool (*rollback)(MYSQL *);
    int (*charset)(MYSQL *, const char *);
} M;

static int my_carica(char *err, unsigned int max)
{
    static const char *const nomi[] = { "libmariadb.so.3", "libmariadb.so" };
    unsigned int i;

    if (M.lib) return 0;
    for (i = 0; i < 2 && !M.lib; i++) M.lib = dlopen(nomi[i], RTLD_NOW);
    if (!M.lib) {
        err_metti(err, max, "mariadb: manca libmariadb.so.3 (netupdate -install:mariadb-connector)", 0);
        return -1;
    }
#define PRENDI(campo, nome) if (!(*(void **)&M.campo = dlsym(M.lib, nome))) goto manca
    PRENDI(init, "mysql_init");            PRENDI(options, "mysql_options");
    PRENDI(connect, "mysql_real_connect"); PRENDI(error, "mysql_error");
    PRENDI(query, "mysql_query");          PRENDI(store, "mysql_store_result");
    PRENDI(nfield, "mysql_num_fields");    PRENDI(field, "mysql_fetch_field_direct");
    PRENDI(row, "mysql_fetch_row");        PRENDI(lengths, "mysql_fetch_lengths");
    PRENDI(free_res, "mysql_free_result"); PRENDI(close, "mysql_close");
    PRENDI(escape, "mysql_real_escape_string"); PRENDI(affected, "mysql_affected_rows");
    PRENDI(autocommit, "mysql_autocommit"); PRENDI(commit, "mysql_commit");
    PRENDI(rollback, "mysql_rollback");    PRENDI(charset, "mysql_set_character_set");
#undef PRENDI
    return 0;
manca:
    dlclose(M.lib);
    M.lib = 0;
    err_metti(err, max, "mariadb: libmariadb.so.3 senza le funzioni attese: ", dlerror());
    return -1;
}

static void *my_apri(const char *dove, const char *u, const char *p, char *err, unsigned int max)
{
    char         host[256], db[256];
    unsigned int porta = 3306;
    const char  *s = dove, *barra;
    size_t       l;
    MYSQL       *m;

    if (my_carica(err, max) != 0) return 0;
    if (s[0] == '/' && s[1] == '/') s += 2;
    barra = strchr(s, '/');
    l = barra ? (size_t)(barra - s) : strlen(s);
    if (l >= sizeof(host)) l = sizeof(host) - 1;
    memcpy(host, s, l); host[l] = '\0';
    db[0] = '\0';
    if (barra) { strncpy(db, barra + 1, sizeof(db) - 1); db[sizeof(db) - 1] = '\0'; }
    {
        char *dp = strrchr(host, ':');

        if (dp && !strchr(dp, ']')) { porta = (unsigned int)atoi(dp + 1); *dp = '\0'; }
    }
    if (!host[0]) strcpy(host, "127.0.0.1");
    m = M.init(0);
    if (!m) { err_metti(err, max, "mariadb: memoria finita", 0); return 0; }
    if (!M.connect(m, host, u && u[0] ? u : 0, p, db[0] ? db : 0, porta, 0, CLIENT_FOUND_ROWS)) {
        err_metti(err, max, "mariadb: ", M.error(m));
        M.close(m);
        return 0;
    }
    M.charset(m, "utf8mb4");
    return m;
}

static int e_comando(const char *s)
{
    while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '(') s++;
    return strncasecmp(s, "select", 6) == 0 || strncasecmp(s, "with", 4) == 0 ||
           strncasecmp(s, "show", 4) == 0 || strncasecmp(s, "table", 5) == 0 ||
           strchr(s, ' ') != 0;
}

static void my_nome(Sb *b, const char *n)        /* `name`, backticks doubled */
{
    sb_add(b, "`");
    for (; *n; n++) { if (*n == '`') sb_add(b, "`"); sb_add_n(b, n, 1); }
    sb_add(b, "`");
}

static int my_valore(MYSQL *m, Sb *b, const char *v, int tipo)
{
    char *e;

    if (!v || (!v[0] && tipo != EX_GRID_TEXT)) { sb_add(b, "NULL"); return 0; }
    e = (char *)malloc(strlen(v) * 2 + 1);
    if (!e) { b->male = 1; return -1; }
    M.escape(m, e, v, (unsigned long)strlen(v));
    sb_add(b, "'"); sb_add(b, e); sb_add(b, "'");
    free(e);
    return 0;
}

static int my_tipo(const MYSQL_FIELD *f)
{
    switch (f->type) {
    case MYSQL_TYPE_TINY:
        if (f->length == 1) return EX_GRID_BOOL;
        /* fall through */
    case MYSQL_TYPE_SHORT: case MYSQL_TYPE_LONG: case MYSQL_TYPE_LONGLONG:
    case MYSQL_TYPE_INT24: case MYSQL_TYPE_YEAR:
        return EX_GRID_INT;
    case MYSQL_TYPE_DECIMAL: case MYSQL_TYPE_NEWDECIMAL:
    case MYSQL_TYPE_FLOAT: case MYSQL_TYPE_DOUBLE:
        return EX_GRID_DOUBLE;
    case MYSQL_TYPE_DATE: case MYSQL_TYPE_NEWDATE:
        return EX_GRID_DATE;
    default:
        return EX_GRID_TEXT;
    }
}

static int my_leggi(void *h, const char *sorgente, ExDbRows *out, char *err, unsigned int max)
{
    MYSQL       *m = (MYSQL *)h;
    Sb           q = {0, 0, 0, 0};
    MYSQL_RES   *r;
    MYSQL_ROW    riga;
    unsigned int n, i, posti = 0, nchiavi = 0;
    const char  *tab = 0, *tdb = 0;
    int          una = 1;

    if (e_comando(sorgente)) sb_add(&q, sorgente);
    else { sb_add(&q, "SELECT * FROM "); my_nome(&q, sorgente); }
    if (q.male) { err_metti(err, max, "memoria finita", 0); return -1; }
    if (M.query(m, q.s) != 0 || !(r = M.store(m))) {
        err_metti(err, max, "mariadb: ", M.error(m));
        free(q.s);
        return -1;
    }
    free(q.s);
    n = M.nfield(r);
    if (!righe_colonne(out, n)) { M.free_res(r); err_metti(err, max, "memoria finita", 0); return -1; }
    for (i = 0; i < n; i++) {
        MYSQL_FIELD *f = M.field(r, i);

        out->nome[i] = sdup(f->name);
        out->tipo[i] = my_tipo(f);
        out->larg[i] = (int)(f->max_length > strlen(f->name) ? f->max_length : strlen(f->name));
        out->chiave[i] = (f->flags & PRI_KEY_FLAG) != 0;
        if (out->chiave[i]) nchiavi++;
        if (!f->org_table || !f->org_table[0]) una = 0;
        else if (!tab) { tab = f->org_table; tdb = f->db; }
        else if (strcmp(tab, f->org_table) != 0 || (tdb && f->db && strcmp(tdb, f->db) != 0)) una = 0;
    }
    while ((riga = M.row(r)) != 0) {
        unsigned long *l = M.lengths(r);
        char         **c = righe_nuova(out, &posti);

        if (!c) break;
        for (i = 0; i < n; i++) c[i] = riga[i] ? sdup_n(riga[i], l[i]) : 0;
    }
    /* ! WRITABLE ONLY WITH THE WHOLE KEY of one table: half a composite key
     * in a SELECT would make an UPDATE touch more than one record. */
    if (una && tab && nchiavi) {
        Sb k = {0, 0, 0, 0};
        MYSQL_RES *kr;
        unsigned int tutte = 0;

        sb_add(&k, "SHOW KEYS FROM ");
        if (tdb && tdb[0]) { my_nome(&k, tdb); sb_add(&k, "."); }
        my_nome(&k, tab);
        sb_add(&k, " WHERE Key_name = 'PRIMARY'");
        if (!k.male && M.query(m, k.s) == 0 && (kr = M.store(m)) != 0) {
            while (M.row(kr)) tutte++;
            M.free_res(kr);
        }
        free(k.s);
        if (tutte == nchiavi) {
            Sb t = {0, 0, 0, 0};

            if (tdb && tdb[0]) { my_nome(&t, tdb); sb_add(&t, "."); }
            my_nome(&t, tab);
            out->tabella = t.s;
        }
    }
    if (!out->tabella) for (i = 0; i < n; i++) out->chiave[i] = 0;
    M.free_res(r);
    return 0;
}

/* WHERE: the key as read, and each changed cell as read (someone else may
 * have changed it: then no record is found and the row is a conflict) */
static void my_dove(MYSQL *m, Sb *q, const ExDbRows *letto, unsigned int riga,
                    const unsigned char *cambiata)
{
    unsigned int k, primo = 1;

    sb_add(q, " WHERE ");
    for (k = 0; k < letto->ncol; k++) {
        if (!letto->chiave[k] && !(cambiata && cambiata[k])) continue;
        if (!primo) sb_add(q, " AND ");
        primo = 0;
        my_nome(q, letto->nome[k]);
        sb_add(q, " <=> ");
        my_valore(m, q, letto->cella[riga * letto->ncol + k], EX_GRID_TEXT);
    }
    sb_add(q, " LIMIT 1");
}

static int my_salva(void *h, const char *sorgente, const ExDbRows *letto,
                    const ExDbChange *mod, unsigned int nmod, char *err, unsigned int max)
{
    MYSQL       *m = (MYSQL *)h;
    unsigned int i, k, conflitti = 0;

    (void)sorgente;
    M.autocommit(m, 0);
    for (i = 0; i < nmod; i++) {
        const ExDbChange *c = &mod[i];
        Sb q = {0, 0, 0, 0};
        int fare = 0;

        if (!c->dopo) {                                     /* deleted */
            sb_add(&q, "DELETE FROM "); sb_add(&q, letto->tabella);
            my_dove(m, &q, letto, c->prima - 1, 0);
            fare = 1;
        } else if (!c->prima) {                             /* new */
            unsigned int primo = 1;

            sb_add(&q, "INSERT INTO "); sb_add(&q, letto->tabella); sb_add(&q, " (");
            for (k = 0; k < letto->ncol; k++) {
                if (!c->dopo[k] || !c->dopo[k][0]) continue;
                if (!primo) sb_add(&q, ", ");
                primo = 0;
                my_nome(&q, letto->nome[k]);
            }
            sb_add(&q, ") VALUES (");
            primo = 1;
            for (k = 0; k < letto->ncol; k++) {
                if (!c->dopo[k] || !c->dopo[k][0]) continue;
                if (!primo) sb_add(&q, ", ");
                primo = 0;
                my_valore(m, &q, c->dopo[k], letto->tipo[k]);
            }
            sb_add(&q, ")");
            fare = 1;
        } else {                                            /* changed? */
            unsigned int primo = 1;

            for (k = 0; k < letto->ncol; k++) if (c->cambiata[k]) break;
            if (k < letto->ncol) {
                sb_add(&q, "UPDATE "); sb_add(&q, letto->tabella); sb_add(&q, " SET ");
                for (k = 0; k < letto->ncol; k++) {
                    if (!c->cambiata[k]) continue;
                    if (!primo) sb_add(&q, ", ");
                    primo = 0;
                    my_nome(&q, letto->nome[k]);
                    sb_add(&q, " = ");
                    my_valore(m, &q, c->dopo[k], letto->tipo[k]);
                }
                my_dove(m, &q, letto, c->prima - 1, c->cambiata);
                fare = 1;
            }
        }
        if (!fare) { free(q.s); continue; }
        if (q.male) { free(q.s); M.rollback(m); M.autocommit(m, 1); err_metti(err, max, "memoria finita", 0); return -1; }
        if (M.query(m, q.s) != 0) {
            err_metti(err, max, "mariadb: ", M.error(m));
            free(q.s);
            M.rollback(m);
            M.autocommit(m, 1);
            return -1;
        }
        free(q.s);
        if (c->prima && M.affected(m) == 0) conflitti++;
    }
    if (conflitti) M.rollback(m);
    else if (M.commit(m)) { err_metti(err, max, "mariadb: ", M.error(m)); M.autocommit(m, 1); return -1; }
    M.autocommit(m, 1);
    return (int)conflitti;
}

static int my_esegui(void *h, const char *comando, char *err, unsigned int max)
{
    MYSQL     *m = (MYSQL *)h;
    MYSQL_RES *r;

    if (M.query(m, comando) != 0) { err_metti(err, max, "mariadb: ", M.error(m)); return -1; }
    if ((r = M.store(m)) != 0) M.free_res(r);
    return 0;
}

static void my_chiudi(void *h) { if (h) M.close((MYSQL *)h); }

static const ExDbProvider g_mariadb = { "mariadb", my_apri, my_leggi, my_salva, my_esegui, my_chiudi };

/* =============================================================================
 * The generic layer
 * ============================================================================= */
static const ExDbProvider *provider_di(const char *nome, size_t l, void **lib)
{
    char so[96], sim[] = "exdb_provider";
    void *h;
    const ExDbProvider *p;

    *lib = 0;
    if (l == 3 && strncmp(nome, "csv", 3) == 0) return &g_csv;
    if ((l == 7 && strncmp(nome, "mariadb", 7) == 0) || (l == 5 && strncmp(nome, "mysql", 5) == 0))
        return &g_mariadb;
    if (l == 0 || l > 40) return 0;
    snprintf(so, sizeof(so), "exdb_%.*s.so", (int)l, nome);
    h = dlopen(so, RTLD_NOW);
    if (!h) return 0;
    p = (const ExDbProvider *)dlsym(h, sim);
    if (!p || !p->apri || !p->leggi || !p->chiudi) { dlclose(h); return 0; }
    *lib = h;
    return p;
}

ExDb *ex_db_open(const char *url, const char *user, const char *password)
{
    const char *dp;
    ExDb       *d;
    void       *lib;
    const ExDbProvider *p;

    g_ultimo[0] = '\0';
    if (!url || !(dp = strchr(url, ':'))) {
        err_metti(g_ultimo, ERR_MAX, "indirizzo senza tipo: mariadb://server/database oppure csv:/file.csv", 0);
        return 0;
    }
    p = provider_di(url, (size_t)(dp - url), &lib);
    if (!p) {
        snprintf(g_ultimo, ERR_MAX, "nessun fornitore per \"%.*s\" (manca exdb_%.*s.so)",
                 (int)(dp - url), url, (int)(dp - url), url);
        return 0;
    }
    d = (ExDb *)calloc(1, sizeof(ExDb));
    if (!d) { err_metti(g_ultimo, ERR_MAX, "memoria finita", 0); if (lib) dlclose(lib); return 0; }
    d->p = p;
    d->lib = lib;
    d->h = p->apri(dp + 1, user, password, g_ultimo, ERR_MAX);
    if (!d->h) { if (lib) dlclose(lib); free(d); return 0; }
    return d;
}

/* $HOME/.config/exdb/<name>.cfg: url, user, password; not for others' eyes */
ExDb *ex_db_open_profile(const char *name)
{
    char        p[512], *t, *r, *url = 0, *user = 0, *pass = 0;
    const char *home = getenv("HOME");
    long        dim;
    struct stat st;
    ExDb       *d;

    g_ultimo[0] = '\0';
    if (!name || !name[0] || strchr(name, '/')) {
        err_metti(g_ultimo, ERR_MAX, "nome del profilo non valido", 0);
        return 0;
    }
    snprintf(p, sizeof(p), "%s/.config/exdb/%s.cfg", home && home[0] ? home : "", name);
    if (stat(p, &st) != 0) { err_metti(g_ultimo, ERR_MAX, "manca il profilo ", p); return 0; }
    if (st.st_mode & 077) {
        snprintf(g_ultimo, ERR_MAX, "%s si legge da altri utenti: chmod 600 %s", p, p);
        return 0;
    }
    t = file_tutto(p, &dim);
    if (!t) { err_metti(g_ultimo, ERR_MAX, "non si legge ", p); return 0; }
    for (r = t; r && *r; ) {
        char *fine = strchr(r, '\n'), *uguale, *k, *v, *e;

        if (fine) *fine = '\0';
        uguale = strchr(r, '=');
        if (uguale && r[0] != '#') {
            *uguale = '\0';
            for (k = r; *k == ' ' || *k == '\t'; k++) ;
            for (e = uguale; e > k && (e[-1] == ' ' || e[-1] == '\t'); ) *--e = '\0';
            for (v = uguale + 1; *v == ' ' || *v == '\t'; v++) ;
            for (e = v + strlen(v); e > v && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r'); ) *--e = '\0';
            if (!strcmp(k, "url")) url = v;
            else if (!strcmp(k, "user") || !strcmp(k, "utente")) user = v;
            else if (!strcmp(k, "password") || !strcmp(k, "parola")) pass = v;
        }
        r = fine ? fine + 1 : 0;
    }
    if (!url) { free(t); err_metti(g_ultimo, ERR_MAX, "nel profilo manca url = ", p); return 0; }
    d = ex_db_open(url, user, pass);
    if (pass) memset(pass, 0, strlen(pass));
    free(t);
    return d;
}

const char *ex_db_error(const ExDb *db) { return db ? db->err : g_ultimo; }
const char *ex_db_last_error(void) { return g_ultimo; }

int ex_db_exec(ExDb *db, const char *command)
{
    if (!db) return -1;
    db->err[0] = '\0';
    if (!db->p->esegui) { snprintf(db->err, ERR_MAX, "%s: non esegue comandi", db->p->nome); return -1; }
    return db->p->esegui(db->h, command, db->err, ERR_MAX);
}

int ex_db_query(ExDb *db, const char *source, ExDbRows *out)
{
    if (!db || !out) return -1;
    memset(out, 0, sizeof(*out));
    db->err[0] = '\0';
    if (db->p->leggi(db->h, source ? source : "", out, db->err, ERR_MAX) != 0) {
        ex_db_rows_free(out);
        return -1;
    }
    return 0;
}

/* =============================================================================
 * The grid's binding
 * ============================================================================= */
typedef struct {
    ExWindow  g;
    ExDb     *db;
    char     *src;
    ExDbRows  letto;
    char    **vista;            /* the grid's text after the load, nrig * ncol */
} Legame;

static Legame     **g_leg = 0;
static unsigned int g_leg_n = 0;

static Legame *legame_di(ExWindow g)
{
    unsigned int i;

    for (i = 0; i < g_leg_n; i++) if (g_leg[i] && g_leg[i]->g == g) return g_leg[i];
    return 0;
}

static void legame_svuota(Legame *L)
{
    unsigned int i;

    if (L->vista) for (i = 0; i < L->letto.nrig * L->letto.ncol; i++) free(L->vista[i]);
    free(L->vista);
    L->vista = 0;
    ex_db_rows_free(&L->letto);
}

static char *cella_testo(ExWindow g, unsigned int r, unsigned int c)
{
    char  buf[256];
    int   n = ex_grid_get_text(g, r, c, buf, sizeof(buf));
    char *t;

    if (n < 0) return sdup("");
    if ((unsigned int)n < sizeof(buf)) return sdup(buf);
    t = (char *)malloc((size_t)n + 1);
    if (t) ex_grid_get_text(g, r, c, t, (unsigned int)n + 1);
    return t;
}

/* load L->src into the grid; the cursor stays where it was if it can */
static int legame_carica(Legame *L)
{
    ExDbRows    *R = &L->letto;
    unsigned int r, c, cr = 0, cc = 0;
    int          sola;

    ex_grid_get_cursor(L->g, &cr, &cc);
    legame_svuota(L);
    if (ex_db_query(L->db, L->src, R) != 0) return -1;
    sola = R->tabella == 0;
    ex_grid_clear(L->g);
    ex_grid_set_cols(L->g, R->ncol);
    for (c = 0; c < R->ncol; c++) {
        int l = R->larg[c] < 4 ? 4 : (R->larg[c] > 40 ? 40 : R->larg[c]);

        ex_grid_set_col(L->g, c, R->nome[c], R->tipo[c], l * 8 + 12);
        ex_grid_set_col_readonly(L->g, c, sola);
    }
    if (ex_grid_set_rows(L->g, R->nrig) != 0) {
        snprintf(L->db->err, ERR_MAX, "memoria finita per %u righe", R->nrig);
        return -1;
    }
    for (r = 0; r < R->nrig; r++) {
        for (c = 0; c < R->ncol; c++) {
            const char *v = R->cella[r * R->ncol + c];

            /* a value the column's type does not take (a YEAR 0000, a
             * strange date): the column becomes text, nothing is lost */
            if (ex_grid_set_text(L->g, r, c, v ? v : "") != 0 && R->tipo[c] != EX_GRID_TEXT) {
                unsigned int k;

                R->tipo[c] = EX_GRID_TEXT;
                ex_grid_set_col(L->g, c, R->nome[c], EX_GRID_TEXT, ex_grid_get_col_width(L->g, c));
                for (k = 0; k <= r; k++) {
                    const char *w = R->cella[k * R->ncol + c];
                    ex_grid_set_text(L->g, k, c, w ? w : "");
                }
            }
        }
        ex_grid_set_row_tag(L->g, r, (unsigned long)r + 1);
    }
    L->vista = (char **)calloc((size_t)R->nrig * R->ncol + 1, sizeof(char *));
    if (!L->vista) { snprintf(L->db->err, ERR_MAX, "memoria finita"); return -1; }
    for (r = 0; r < R->nrig; r++)
        for (c = 0; c < R->ncol; c++) L->vista[r * R->ncol + c] = cella_testo(L->g, r, c);
    if (R->nrig) ex_grid_set_cursor(L->g, cr < R->nrig ? cr : R->nrig - 1, cc < R->ncol ? cc : 0);
    return 0;
}

int ex_grid_bind(ExWindow grid, ExDb *db, const char *source)
{
    Legame *L;

    if (!grid || !db) return -1;
    L = legame_di(grid);
    if (!L) {
        Legame **n = (Legame **)realloc(g_leg, (g_leg_n + 1) * sizeof(Legame *));

        if (!n) { snprintf(db->err, ERR_MAX, "memoria finita"); return -1; }
        g_leg = n;
        L = (Legame *)calloc(1, sizeof(Legame));
        if (!L) { snprintf(db->err, ERR_MAX, "memoria finita"); return -1; }
        g_leg[g_leg_n++] = L;
        L->g = grid;
    }
    free(L->src);
    L->src = sdup(source ? source : "");
    L->db = db;
    return legame_carica(L);
}

int ex_grid_refresh(ExWindow grid)
{
    Legame *L = legame_di(grid);

    return L ? legame_carica(L) : -1;
}

ExDb *ex_grid_db(ExWindow grid)
{
    Legame *L = legame_di(grid);
    return L ? L->db : 0;
}

void ex_grid_unbind(ExWindow grid)
{
    unsigned int i;

    for (i = 0; i < g_leg_n; i++)
        if (g_leg[i] && g_leg[i]->g == grid) {
            legame_svuota(g_leg[i]);
            free(g_leg[i]->src);
            free(g_leg[i]);
            g_leg[i] = g_leg[--g_leg_n];
            return;
        }
}

int ex_grid_save(ExWindow grid)
{
    Legame      *L = legame_di(grid);
    ExDbRows    *R;
    ExDbChange  *mod;
    unsigned char *visto;
    unsigned int nr, r, c, n = 0, cambi = 0;
    int          esito;

    if (!L) return -1;
    R = &L->letto;
    L->db->err[0] = '\0';
    nr = ex_grid_rows(grid);
    mod = (ExDbChange *)calloc((size_t)nr + R->nrig + 1, sizeof(ExDbChange));
    visto = (unsigned char *)calloc((size_t)R->nrig + 1, 1);
    if (!mod || !visto) { free(mod); free(visto); snprintf(L->db->err, ERR_MAX, "memoria finita"); return -1; }
    /* every row in the grid's order (CSV writes them so), then the deleted */
    for (r = 0; r < nr; r++) {
        unsigned long tag = ex_grid_get_row_tag(grid, r);
        ExDbChange   *m = &mod[n];
        int           vuota = 1;

        if (tag > R->nrig || (tag && visto[tag - 1])) tag = 0;     /* a copy: a new row */
        m->prima = (unsigned int)tag;
        m->dopo = (char **)calloc(R->ncol + 1, sizeof(char *));
        m->cambiata = (unsigned char *)calloc(R->ncol + 1, 1);
        if (!m->dopo || !m->cambiata) { esito = -1; snprintf(L->db->err, ERR_MAX, "memoria finita"); n++; goto fine; }
        for (c = 0; c < R->ncol; c++) {
            m->dopo[c] = cella_testo(grid, r, c);
            if (m->dopo[c] && m->dopo[c][0]) vuota = 0;
            if (tag) {
                const char *v = L->vista[(tag - 1) * R->ncol + c];
                m->cambiata[c] = strcmp(v ? v : "", m->dopo[c] ? m->dopo[c] : "") != 0;
                if (m->cambiata[c]) cambi++;
            }
        }
        if (tag) visto[tag - 1] = 1;
        else if (vuota) { for (c = 0; c < R->ncol; c++) free(m->dopo[c]); free(m->dopo); free(m->cambiata); memset(m, 0, sizeof(*m)); continue; }
        else cambi++;
        n++;
    }
    for (r = 0; r < R->nrig; r++)
        if (!visto[r]) { mod[n].prima = r + 1; n++; cambi++; }
    if (!cambi) { esito = 0; goto fine; }
    if (!R->tabella || !L->db->p->salva) {
        snprintf(L->db->err, ERR_MAX, "sola lettura: la sorgente non e' una tabella con la chiave primaria intera");
        esito = -1;
        goto fine;
    }
    esito = L->db->p->salva(L->db->h, L->src, R, mod, n, L->db->err, ERR_MAX);
    if (esito > 0)
        snprintf(L->db->err, ERR_MAX, "%d righe cambiate da altri nel frattempo: niente scritto, ricarica (ex_grid_refresh)", esito);
fine:
    for (r = 0; r < n; r++) {
        if (mod[r].dopo) for (c = 0; c < R->ncol; c++) free(mod[r].dopo[c]);
        free(mod[r].dopo);
        free(mod[r].cambiata);
    }
    free(mod);
    free(visto);
    /* written: read again, so new rows get their keys and defaults */
    if (esito == 0 && cambi && legame_carica(L) != 0) return -1;
    return esito;
}

void ex_db_close(ExDb *db)
{
    unsigned int i;

    if (!db) return;
    for (i = 0; i < g_leg_n; )
        if (g_leg[i] && g_leg[i]->db == db) ex_grid_unbind(g_leg[i]->g);
        else i++;
    db->p->chiudi(db->h);
    if (db->lib) dlclose(db->lib);
    free(db);
}
