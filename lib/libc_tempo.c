/* =============================================================================
 * lib/libc_tempo.c -- the zone of TZ, localtime, mktime, strftime, strptime
 * (listabug L8 and L15, 23 December 2026)
 * EX-OS -- Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Included by lib/libc.c. WHICH ZONE, as POSIX and Linux:
 *   TZ not set      the system's, asked to the kernel (/boot/fuso.cfg, fuso_*
 *                   in lib/libc.c), as it has been since 0.340;
 *   TZ=""           UTC;
 *   TZ=Europe/Rome  that file (":Europe/Rome" too, or a whole path) in $TZDIR,
 *                   /exos/share/zoneinfo (the package tzdata) or
 *                   /usr/share/zoneinfo: every change of the past, and the
 *                   rule at its end for the future;
 *   TZ=EST5EDT,M3.2.0,M11.1.0   the rule as POSIX writes it, no file needed;
 *                   without the dates, the United States' ones;
 *   anything else   UTC, with the name it was given.
 * TZ is looked at every time: a program that changes it sees it at once.
 *
 * ! THE CLOCK STAYS THE KERNEL'S. time() turns the CMOS, which keeps local
 * time, into UTC with the system's zone and never with TZ.
 *
 * ! A ZONE READ ONCE IS KEPT: tm_zone and tzname point into it, and a program
 * may look at them after TZ has changed.
 * ============================================================================= */

typedef struct { char tipo; short mese, sett, giorno; int ora; } TzRegola;

typedef struct TzZona {
    struct TzZona       *succ;
    const char          *nome[2];       /* of the rule: standard, summer */
    int                  scarto[2];     /* seconds east */
    TzRegola             regola[2];     /* when summer begins, when it ends */
    int                  estate;        /* the rule has a summer */
    int                  usa_regola;    /* 0: the file has none */
    const unsigned char *istanti, *quali, *tipi;    /* in the file, as they are */
    const char          *nomi;
    unsigned int         n, n_tipi;
    char                 chiave[1];     /* the value of TZ */
} TzZona;

static TzZona *g_tz_viste;              /* read so far; only grows */
static TzZona *g_tz;                    /* the last used; NULL = the system's */
static int     g_tz_lucchetto;

int open(const char *path, int flags, ...);
char *getenv(const char *nome);
time_t mktime(struct tm *tm);
static void dormi_ms(unsigned int ms);

/* Days from 1970 and the seconds left (0..86399). The libc has no 64-bit
 * division at 32 bit, hence u64_divmod: a date after 2038 is right there too. */
static long tz_giorni(long long t, long *resto)
{
    unsigned long long u = t < 0 ? (unsigned long long)-(t + 1) : (unsigned long long)t;
    unsigned long long r;
    long               g = (long)u64_divmod(u, 86400u, &r);

    if (t < 0) { g = -g - 1; r = 86399u - r; }
    *resto = (long)r;
    return g;
}

/* --- the rule of POSIX ------------------------------------------------------ */

/* "CET" or "<+0530>": its length and where it is, 0 = not a name */
static int tz_sigla(const char **pp, const char **da)
{
    const char *p = *pp;
    int         n;

    if (*p == '<') {
        for (*da = ++p; *p && *p != '>'; p++) ;
        if (*p != '>') return 0;
        n = (int)(p - *da);
        *pp = p + 1;
        return n;
    }
    for (*da = p; (*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z'); p++) ;
    n = (int)(p - *da);
    if (n < 3) return 0;
    *pp = p;
    return n;
}

static int tz_numero(const char **pp, int max, int *v)
{
    int n = 0;

    if (**pp < '0' || **pp > '9') return 0;
    while (**pp >= '0' && **pp <= '9' && n <= max) n = n * 10 + (*(*pp)++ - '0');
    *v = n;
    return n <= max;
}

/* [+-]h[h[h]][:mm[:ss]] in seconds */
static int tz_ore(const char **pp, int *sec)
{
    int segno = 1, h, m = 0, s = 0;

    if (**pp == '-' || **pp == '+') segno = *(*pp)++ == '-' ? -1 : 1;
    if (!tz_numero(pp, 167, &h)) return 0;
    if (**pp == ':') {
        (*pp)++;
        if (!tz_numero(pp, 59, &m)) return 0;
        if (**pp == ':') { (*pp)++; if (!tz_numero(pp, 59, &s)) return 0; }
    }
    *sec = segno * (h * 3600 + m * 60 + s);
    return 1;
}

static int tz_data(const char **pp, TzRegola *r)
{
    int a, b, c;

    if (**pp == 'M') {
        (*pp)++;
        if (!tz_numero(pp, 12, &a) || a < 1 || *(*pp)++ != '.' ||
            !tz_numero(pp, 5, &b) || b < 1 || *(*pp)++ != '.' || !tz_numero(pp, 6, &c)) return 0;
        r->tipo = 'M'; r->mese = (short)a; r->sett = (short)b; r->giorno = (short)c;
    } else {
        r->tipo = 'n';
        if (**pp == 'J') { r->tipo = 'J'; (*pp)++; }
        if (!tz_numero(pp, 365, &a) || (r->tipo == 'J' && a < 1)) return 0;
        r->giorno = (short)a;
    }
    r->ora = 7200;
    if (**pp == '/') { (*pp)++; return tz_ore(pp, &r->ora); }
    return 1;
}

/* The whole rule into z; the names in `posto` (at least strlen + 3 bytes).
 * What is not understood stays UTC, under the name that was there. */
static void tz_leggi_regola(TzZona *z, const char *p, char *posto)
{
    static const TzRegola usa[2] = { { 'M', 3, 2, 0, 7200 }, { 'M', 11, 1, 0, 7200 } };
    const char *da;
    int         n, v;

    z->nome[0] = z->nome[1] = "UTC";
    z->usa_regola = 1;
    if ((n = tz_sigla(&p, &da)) == 0) return;
    memcpy(posto, da, (size_t)n); posto[n] = '\0';
    z->nome[0] = z->nome[1] = posto;
    posto += n + 1;
    if (!tz_ore(&p, &v)) return;
    z->scarto[0] = z->scarto[1] = -v;           /* POSIX counts them west */
    if (*p == '\0' || (n = tz_sigla(&p, &da)) == 0) return;
    memcpy(posto, da, (size_t)n); posto[n] = '\0';
    z->nome[1]   = posto;
    z->scarto[1] = z->scarto[0] + 3600;
    if (*p && *p != ',') { if (!tz_ore(&p, &v)) return; z->scarto[1] = -v; }
    z->regola[0] = usa[0]; z->regola[1] = usa[1];
    if (*p == ',') {
        TzRegola r[2];

        p++;
        if (tz_data(&p, &r[0]) && *p++ == ',' && tz_data(&p, &r[1])) { z->regola[0] = r[0]; z->regola[1] = r[1]; }
    }
    z->estate = 1;
}

/* When that rule falls in that year, in UTC; `prima` is the offset until then */
static long long tz_istante(const TzRegola *r, long anno, int prima)
{
    long g = giorni_da_civile(anno, 1u, 1u);

    if (r->tipo == 'M') {
        long w, dopo;

        g    = giorni_da_civile(anno, (unsigned)r->mese, 1u);
        dopo = r->mese == 12 ? giorni_da_civile(anno + 1, 1u, 1u)
                             : giorni_da_civile(anno, (unsigned)r->mese + 1u, 1u);
        w = (g + 4) % 7;
        if (w < 0) w += 7;
        g += (r->giorno - w + 7) % 7 + (r->sett - 1) * 7;
        if (g >= dopo) g -= 7;
    } else if (r->tipo == 'J') {                /* the 29th of February is not counted */
        g += r->giorno - 1;
        if (r->giorno >= 60 && giorni_da_civile(anno, 3u, 1u) - giorni_da_civile(anno, 2u, 1u) == 29) g++;
    } else g += r->giorno;
    return (long long)g * 86400 + r->ora - prima;
}

/* --- the files of zoneinfo (RFC 8536) --------------------------------------- */

static unsigned int tz_be4(const unsigned char *p)
{
    return (unsigned int)p[0] << 24 | (unsigned int)p[1] << 16 | (unsigned int)p[2] << 8 | p[3];
}

static long long tz_be8(const unsigned char *p)
{
    return (long long)((unsigned long long)tz_be4(p) << 32 | tz_be4(p + 4));
}

/* The file whole in memory, or NULL */
static unsigned char *tz_file(const char *cartella, const char *nome, size_t *quanto)
{
    char           percorso[512];
    unsigned char *b = NULL, *nb;
    size_t         n = 0, posti = 0;
    int            fd, r;

    if (snprintf(percorso, sizeof percorso, "%s%s%s", cartella, *cartella ? "/" : "", nome) >= (int)sizeof percorso) return NULL;
    fd = open(percorso, 02000000 /* O_RDONLY | O_CLOEXEC */);
    if (fd < 0) return NULL;
    for (;;) {
        if (n == posti) {
            posti = posti ? posti * 2 : 4096;
            nb = posti > (1u << 24) ? NULL : (unsigned char *)realloc(b, posti);    /* not a zone */
            if (!nb) { free(b); close(fd); return NULL; }
            b = nb;
        }
        r = (int)read(fd, b + n, posti - n);
        if (r <= 0) break;
        n += (size_t)r;
    }
    close(fd);
    if (r < 0 || n < 44 || memcmp(b, "TZif", 4) != 0) { free(b); return NULL; }
    *quanto = n;
    return b;
}

/* ! EVERY NUMBER OF THE FILE IS CHECKED before it is used: TZ comes from
 * whoever runs the program, and may name any file. */
static int tz_prendi_file(TzZona *z, const unsigned char *b, size_t n, char *posto)
{
    const unsigned char *p = b, *fine = b + n;
    unsigned int         c[6], i, largo = 4;
    unsigned long long   corpo;

    for (;;) {
        for (i = 0; i < 6; i++) c[i] = tz_be4(p + 20 + 4 * i);  /* isut isstd leap time type char */
        p += 44;
        corpo = (unsigned long long)c[3] * (largo + 1) + (unsigned long long)c[4] * 6 + c[5] +
                (unsigned long long)c[2] * (largo + 4) + c[1] + c[0];
        if (corpo > (unsigned long long)(fine - p)) return 0;
        if (largo == 8 || b[4] < '2') break;
        p += corpo;                             /* the 32-bit half: the other says it all */
        if (fine - p < 44 || memcmp(p, "TZif", 4) != 0) return 0;
        largo = 8;
    }
    if (c[4] == 0 || c[5] == 0 || largo != 8) return 0;     /* version 1: nobody writes it */
    z->n = c[3]; z->n_tipi = c[4];
    z->istanti = p;
    z->quali   = p + (size_t)c[3] * 8;
    z->tipi    = z->quali + c[3];
    z->nomi    = (const char *)z->tipi + (size_t)c[4] * 6;
    for (i = 0; i < c[3]; i++) if (z->quali[i] >= c[4]) return 0;
    for (i = 0; i < c[4]; i++) if (z->tipi[i * 6 + 5] >= c[5]) return 0;
    if (z->nomi[c[5] - 1] != '\0') return 0;
    p += corpo;
    if (p < fine && *p == '\n') {               /* the rule for what comes after */
        const unsigned char *q = ++p;

        while (q < fine && *q != '\n') q++;
        if (q < fine && q > p && q - p < 200) {
            memcpy(posto, p, (size_t)(q - p)); posto[q - p] = '\0';
            tz_leggi_regola(z, posto, posto + 200);
        }
    }
    return 1;
}

static TzZona *tz_apri(const char *tz)
{
    static const char *const cartelle[] = { "/exos/share/zoneinfo", "/usr/share/zoneinfo" };
    size_t         l = strlen(tz), n;
    TzZona        *z = (TzZona *)calloc(1, sizeof(TzZona) + l + 420);
    const char    *nome = *tz == ':' ? tz + 1 : tz, *d;
    unsigned char *b = NULL;
    char          *posto;
    unsigned int   i;

    if (!z) return NULL;
    memcpy(z->chiave, tz, l + 1);
    posto = z->chiave + l + 1;
    z->nome[0] = z->nome[1] = "UTC";
    z->usa_regola = 1;
    if (!*nome) return z;
    if (!strchr(nome, ',') && *nome != '<') {   /* those can only be rules */
        if (*nome == '/') b = tz_file("", nome, &n);
        else {
            if ((d = getenv("TZDIR")) != NULL && *d) b = tz_file(d, nome, &n);
            for (i = 0; !b && i < 2; i++) b = tz_file(cartelle[i], nome, &n);
        }
    }
    if (b) {
        z->usa_regola = 0;
        if (tz_prendi_file(z, b, n, posto)) return z;
        free(b);
        z->n = z->n_tipi = 0;
        z->usa_regola = 1;
        return z;
    }
    if (l > 200) return z;
    tz_leggi_regola(z, nome, posto);
    return z;
}

/* --- from an instant to its offset ------------------------------------------ */

static void tz_scarto(const TzZona *z, long long t, int *scarto, int *legale, const char **nome)
{
    int e = 0;

    if (!z) {                                   /* the system's */
        *scarto = (int)fuso_scarto(t, legale);
        *nome   = fuso_nome(*legale);
        return;
    }
    if (z->n_tipi && (!z->usa_regola || (z->n && t < tz_be8(z->istanti + 8 * (size_t)(z->n - 1))))) {
        unsigned int a = 0, b = z->n, k;        /* how many changes are not after t */
        const unsigned char *q;

        while (a < b) {
            k = a + (b - a) / 2;
            if (tz_be8(z->istanti + 8 * (size_t)k) <= t) a = k + 1; else b = k;
        }
        q = z->tipi + 6 * (size_t)(a ? z->quali[a - 1] : 0);
        *scarto = (int)tz_be4(q);
        *legale = q[4] != 0;
        *nome   = z->nomi + q[5];
        return;
    }
    if (z->estate) {
        long      resto, anno;
        unsigned  m, g;
        long long da, a;

        civile_da_giorni(tz_giorni(t + z->scarto[0], &resto), &anno, &m, &g);
        da = tz_istante(&z->regola[0], anno, z->scarto[0]);
        a  = tz_istante(&z->regola[1], anno, z->scarto[1]);
        e  = da < a ? (t >= da && t < a) : !(t >= a && t < da);
    }
    *scarto = z->scarto[e];
    *legale = e;
    *nome   = z->nome[e];
}

#ifndef EXOS_LIBC_SO
/* tzname, timezone and daylight as POSIX wants them after tzset */
static void tz_globali(const TzZona *z)
{
    if (!z) {
        fuso_aggiorna();
        fuso_globali();
        return;
    }
    if (!z->n_tipi) {
        timezone = -(long)z->scarto[0]; daylight = z->estate;
        tzname[0] = (char *)z->nome[0]; tzname[1] = (char *)z->nome[1];
    } else {                                    /* the last of each kind in the file */
        unsigned int i, k;

        timezone = 0; daylight = 0;
        tzname[0] = tzname[1] = NULL;
        for (i = 0; i <= z->n; i++) {
            const unsigned char *q;

            k = i ? z->quali[i - 1] : 0;
            q = z->tipi + 6 * (size_t)k;
            tzname[q[4] != 0] = (char *)z->nomi + q[5];
            if (q[4]) daylight = 1; else timezone = -(long)(int)tz_be4(q);
        }
        if (!tzname[0]) tzname[0] = tzname[1];
        if (!tzname[1]) tzname[1] = tzname[0];
    }
}
#endif

/* The zone of TZ as it is now. A zone once in the list never moves and never
 * changes, so whoever only looks needs no lock. */
static const TzZona *tz_adesso(int globali)
{
    const char *tz = getenv("TZ");
    TzZona     *z  = __atomic_load_n(&g_tz, __ATOMIC_ACQUIRE);

    if (!globali && (tz ? z != NULL && strcmp(z->chiave, tz) == 0 : z == NULL)) return z;
    while (__atomic_exchange_n(&g_tz_lucchetto, 1, __ATOMIC_ACQUIRE)) dormi_ms(1);
    z = NULL;
    if (tz) {
        int e = errno;

        for (z = g_tz_viste; z && strcmp(z->chiave, tz) != 0; z = z->succ) ;
        if (!z && (z = tz_apri(tz)) != NULL) { z->succ = g_tz_viste; g_tz_viste = z; }
        errno = e;
    }
#ifndef EXOS_LIBC_SO
    tz_globali(z);
#endif
    __atomic_store_n(&g_tz, z, __ATOMIC_RELEASE);
    __atomic_store_n(&g_tz_lucchetto, 0, __ATOMIC_RELEASE);
    return z;
}

/* Il risultato sta in una struttura statica, come vuole l'interfaccia del
 * C standard: due chiamate di seguito e la prima e' persa. */
static struct tm tm_statica;

static void tm_riempi(struct tm *out, long long t, int scarto, int legale, const char *nome)
{
    long     resto, giorni = tz_giorni(t + scarto, &resto), anno;
    unsigned mese, giorno;

    civile_da_giorni(giorni, &anno, &mese, &giorno);
    out->tm_sec  = (int)(resto % 60);
    out->tm_min  = (int)((resto / 60) % 60);
    out->tm_hour = (int)(resto / 3600);
    out->tm_mday = (int)giorno;
    out->tm_mon  = (int)mese - 1;
    out->tm_year = (int)(anno - 1900);
    /* Il 1970-01-01 era un giovedi', il giorno 4 di una settimana che
     * comincia di domenica. */
    out->tm_wday = (int)((giorni + 4) % 7);
    if (out->tm_wday < 0) out->tm_wday += 7;
    out->tm_yday   = (int)(giorni - giorni_da_civile(anno, 1u, 1u));
    out->tm_isdst  = legale;
    out->tm_gmtoff = scarto;
    out->tm_zone   = nome;
}

/* The year must fit tm_year, and the days a long (5.8 million years at 32
 * bit): past that NULL and EOVERFLOW, as on Linux. */
#define TM_ESTREMO (sizeof(long) == 4 ? 180000000000000LL : 67768036191676799LL)

struct tm *gmtime_r(const time_t *t, struct tm *out)
{
    if (t == NULL || out == NULL) return NULL;
    if (*t > TM_ESTREMO || *t < -TM_ESTREMO) { errno = EOVERFLOW; return NULL; }
    tm_riempi(out, *t, 0, 0, "UTC");
    return out;
}

struct tm *localtime_r(const time_t *t, struct tm *out)
{
    int         scarto, legale;
    const char *nome;

    if (t == NULL || out == NULL) return NULL;
    if (*t > TM_ESTREMO || *t < -TM_ESTREMO) { errno = EOVERFLOW; return NULL; }
    tz_scarto(tz_adesso(0), *t, &scarto, &legale, &nome);
    tm_riempi(out, *t, scarto, legale, nome);
    return out;
}

struct tm *gmtime(const time_t *t)    { return gmtime_r(t, &tm_statica); }
struct tm *localtime(const time_t *t) { return localtime_r(t, &tm_statica); }

/* =============================================================================
 * timegm and mktime: from the fields to the seconds
 *
 * The fields may be out of range as much as one likes (tm_mon += 1 on a
 * December is January of the next year) and come back in order, tm_wday and
 * tm_yday included. timegm reads them as UTC, mktime as the time of TZ.
 *
 * ! tm_isdst COUNTS ONLY FOR THE HOUR THAT IS THERE TWICE, in October: 0 is
 * the second one, 1 or -1 the first. Elsewhere the rule decides (0.340), so a
 * struct zeroed by memset gives the hour it says, in summer too; glibc moves
 * it by one. The March hour that does not exist comes out an hour later.
 *
 * ! tm_gmtoff AND tm_zone TOO, as glibc: strftime("%z %Z") after a mktime
 * said "+0000" and nothing. Not in the floppy's libc.so: a program built
 * before they came, in August 2026, has a shorter struct, and past its end
 * there is somebody else's memory.
 * ============================================================================= */
static void tm_ordina(struct tm *tm, const struct tm *r)
{
    tm->tm_sec  = r->tm_sec;  tm->tm_min  = r->tm_min;  tm->tm_hour  = r->tm_hour;
    tm->tm_mday = r->tm_mday; tm->tm_mon  = r->tm_mon;  tm->tm_year  = r->tm_year;
    tm->tm_wday = r->tm_wday; tm->tm_yday = r->tm_yday; tm->tm_isdst = r->tm_isdst;
#ifndef EXOS_LIBC_SO
    tm->tm_gmtoff = r->tm_gmtoff; tm->tm_zone = r->tm_zone;
#endif
}

static long long tm_secondi(const struct tm *tm)
{
    long anno = (long)tm->tm_year + 1900L + tm->tm_mon / 12, mese = tm->tm_mon % 12;

    if (mese < 0) { mese += 12; anno--; }
    return (long long)(giorni_da_civile(anno, (unsigned)mese + 1u, 1u) - 1L) * 86400
           + (long long)tm->tm_mday * 86400 + (long long)tm->tm_hour * 3600
           + (long long)tm->tm_min * 60 + tm->tm_sec;
}

static int tm_troppo(const struct tm *tm)
{
    return sizeof(long) == 4 && (tm->tm_year > 5000000 || tm->tm_year < -5000000);
}

time_t timegm(struct tm *tm)
{
    struct tm r;
    long long s;

    if (tm == NULL) return (time_t)-1;
    s = tm_troppo(tm) ? TM_ESTREMO + 1 : tm_secondi(tm);
    if (s > TM_ESTREMO || s < -TM_ESTREMO) { errno = EOVERFLOW; return (time_t)-1; }
    tm_riempi(&r, s, 0, 0, "UTC");
    tm_ordina(tm, &r);
    return (time_t)s;
}

time_t mktime(struct tm *tm)
{
    const TzZona *z;
    const char   *n;
    struct tm     r;
    long long     l, u, u2;
    int           prima, dopo, s1, s2, e1, e2, x;

    if (tm == NULL) return (time_t)-1;
    z = tz_adesso(0);
    l = tm_troppo(tm) ? TM_ESTREMO + 1 : tm_secondi(tm);
    if (l > TM_ESTREMO - 200000 || l < 200000 - TM_ESTREMO) { errno = EOVERFLOW; return (time_t)-1; }
    tz_scarto(z, l - 86400, &prima, &x, &n);    /* the offsets on either side */
    tz_scarto(z, l + 86400, &dopo, &x, &n);
    u = l - prima; u2 = l - dopo;
    tz_scarto(z, u, &s1, &e1, &n);
    tz_scarto(z, u2, &s2, &e2, &n);
    if (s2 == dopo) {
        if (s1 != prima) u = u2;                /* only the second one is there */
        else if (tm->tm_isdst >= 0 && !e1 != !tm->tm_isdst && !e2 == !tm->tm_isdst) u = u2;
    }
    tz_scarto(z, u, &s1, &e1, &n);
    tm_riempi(&r, u, s1, e1, n);
    tm_ordina(tm, &r);
    return (time_t)u;
}

/* asctime and ctime: "Sun Aug  2 17:04:05 2026\n", always that shape. The
 * plain ones keep it in a static buffer that the next call writes over. */
size_t strftime(char *buf, size_t max, const char *fmt, const struct tm *tm);

char *asctime(const struct tm *tm)
{
    static char buf[64];

    if (tm == NULL) return NULL;
    strftime(buf, sizeof(buf), "%c\n", tm);
    return buf;
}

char *ctime(const time_t *t)
{
    struct tm *tm = localtime(t);
    return (tm == NULL) ? NULL : asctime(tm);
}

/* asctime_r, ctime_r (POSIX, 5 November 2026, Valkey's sentinel): the same
 * 26 characters in the caller's buffer, which must hold 26 as POSIX says. */
char *asctime_r(const struct tm *tm, char *buf)
{
    if (tm == NULL || buf == NULL) return NULL;
    strftime(buf, 26, "%c\n", tm);
    return buf;
}

char *ctime_r(const time_t *t, char *buf)
{
    struct tm tm;

    if (localtime_r(t, &tm) == NULL) return NULL;
    return asctime_r(&tm, buf);
}

/* =============================================================================
 * strftime: every conversion of POSIX and glibc's %k %l %s %P, the flags
 * _ - 0 ^ # and the width. The names are the C locale's, English. What is no
 * conversion is copied as it is written.
 * ============================================================================= */
static const char *const g_giorni[7] = {
    "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"
};
static const char *const g_mesi[12] = {
    "January", "February", "March", "April", "May", "June",
    "July", "August", "September", "October", "November", "December"
};

typedef struct {
    char  *buf;
    size_t max, n;                      /* n goes on past max: that is how one knows */
    char   segno;                       /* the flag for the filling, or 0 */
    int    alto, cambia, largo;         /* ^, #, the width or -1 */
} Sf;

static void sf_car(Sf *f, char c)
{
    if (f->n + 1 < f->max) f->buf[f->n] = c;
    f->n++;
}

static void sf_riempi(Sf *f, int quanti, char c)
{
    if (quanti > 0 && f->n >= f->max) { f->n += (size_t)quanti; return; }
    while (quanti-- > 0) sf_car(f, c);
}

/* n letters of s; verso 1 = capitals, -1 = small */
static void sf_str(Sf *f, const char *s, int n, int verso)
{
    sf_riempi(f, f->largo - n, f->segno == '0' || f->segno == '+' ? '0' : ' ');
    while (n-- > 0) {
        char c = *s++;
        if (verso > 0 && c >= 'a' && c <= 'z') c = (char)(c - 32);
        if (verso < 0 && c >= 'A' && c <= 'Z') c = (char)(c + 32);
        sf_car(f, c);
    }
}

static void sf_num(Sf *f, long long v, int cifre, char riempi)
{
    char               t[24];
    unsigned long long r, u = v < 0 ? 0ull - (unsigned long long)v : (unsigned long long)v;
    int                i = 0, manca;

    do { u = u64_divmod(u, 10u, &r); t[i++] = (char)('0' + r); } while (u);
    if (f->segno) riempi = f->segno == '+' ? '0' : f->segno;
    if (f->largo > cifre) cifre = f->largo;
    manca = (riempi == '-' ? f->largo : cifre) - i - (v < 0);     /* '-': only a width asked for */
    if (riempi == '-') riempi = '_';
    if (riempi == '_') sf_riempi(f, manca, ' ');
    if (v < 0) sf_car(f, '-');
    if (riempi != '_') sf_riempi(f, manca, '0');
    while (i > 0) sf_car(f, t[--i]);
}

/* The ISO week (from Monday, the first is the one with the 4th of January)
 * and the year it belongs to */
static int sf_iso(const struct tm *tm, long *anno)
{
    int  w = (tm->tm_wday + 6) % 7, s = (tm->tm_yday - w + 10) / 7;
    long a = (long)tm->tm_year + 1900;

#define SF_BISESTILE(y) ((y) % 4 == 0 && ((y) % 100 != 0 || (y) % 400 == 0))
    if (s < 1) {
        int gg = tm->tm_yday + (SF_BISESTILE(a - 1) ? 366 : 365);

        a--;
        s = (gg - w + 10) / 7;
    } else if (s == 53 && tm->tm_yday - w + 3 >= (SF_BISESTILE(a) ? 366 : 365)) { a++; s = 1; }
    *anno = a;
    return s;
}

static void sf_tutto(Sf *f, const char *fmt, const struct tm *tm);

/* a composed one, with the width around the whole */
static void sf_dentro(Sf *f, const char *fmt, const struct tm *tm)
{
    char testo[128];
    Sf   g = { testo, sizeof testo, 0, 0, f->alto, 0, -1 };

    sf_tutto(&g, fmt, tm);
    sf_str(f, testo, (int)(g.n < sizeof testo ? g.n : sizeof testo - 1), 0);
}

static void sf_tutto(Sf *f, const char *fmt, const struct tm *tm)
{
    int alto = f->alto;

    for (; *fmt; fmt++) {
        const char *da = fmt, *s;
        long        anno = (long)tm->tm_year + 1900, a;
        int         h12 = tm->tm_hour % 12, v;

        if (*fmt != '%') { sf_car(f, *fmt); continue; }
        f->segno = 0; f->alto = alto; f->cambia = 0; f->largo = -1;
        for (;; ) {
            fmt++;
            if (*fmt == '_' || *fmt == '-' || *fmt == '0' || *fmt == '+') f->segno = *fmt;
            else if (*fmt == '^') f->alto = 1;
            else if (*fmt == '#') f->cambia = 1;
            else break;
        }
        if (*fmt >= '0' && *fmt <= '9')
            for (f->largo = 0; *fmt >= '0' && *fmt <= '9'; fmt++)
                f->largo = f->largo > 100000000 ? f->largo : f->largo * 10 + (*fmt - '0');
        if (*fmt == 'E' || *fmt == 'O') fmt++;          /* C has no other digits nor eras */
        if (h12 == 0) h12 = 12;
        v = f->alto;
        switch (*fmt) {
        case 'a': case 'A':
            s = tm->tm_wday >= 0 && tm->tm_wday < 7 ? g_giorni[tm->tm_wday] : "?";
            sf_str(f, s, *fmt == 'a' && s[1] ? 3 : (int)strlen(s), v || f->cambia);
            break;
        case 'b': case 'h': case 'B':
            s = tm->tm_mon >= 0 && tm->tm_mon < 12 ? g_mesi[tm->tm_mon] : "?";
            sf_str(f, s, *fmt != 'B' && s[1] ? 3 : (int)strlen(s), v || f->cambia);
            break;
        case 'p': sf_str(f, tm->tm_hour > 11 ? "PM" : "AM", 2, f->cambia ? -1 : 0); break;
        case 'P': sf_str(f, tm->tm_hour > 11 ? "pm" : "am", 2, 0); break;
        case 'c': sf_dentro(f, "%a %b %e %H:%M:%S %Y", tm); break;
        case 'D': case 'x': sf_dentro(f, "%m/%d/%y", tm); break;
        case 'r': sf_dentro(f, "%I:%M:%S %p", tm); break;
        case 'R': sf_dentro(f, "%H:%M", tm); break;
        case 'T': case 'X': sf_dentro(f, "%H:%M:%S", tm); break;
        case 'F': sf_dentro(f, "%Y-%m-%d", tm); break;
        case 'C': a = anno / 100 - (anno % 100 < 0); sf_num(f, a, 2, '0'); break;
        case 'y': sf_num(f, (anno % 100 + 100) % 100, 2, '0'); break;
        case 'Y': sf_num(f, anno, 1, '0'); break;
        case 'd': sf_num(f, tm->tm_mday, 2, '0'); break;
        case 'e': sf_num(f, tm->tm_mday, 2, '_'); break;
        case 'H': sf_num(f, tm->tm_hour, 2, '0'); break;
        case 'I': sf_num(f, h12, 2, '0'); break;
        case 'k': sf_num(f, tm->tm_hour, 2, '_'); break;
        case 'l': sf_num(f, h12, 2, '_'); break;
        case 'j': sf_num(f, tm->tm_yday + 1, 3, '0'); break;
        case 'M': sf_num(f, tm->tm_min, 2, '0'); break;
        case 'm': sf_num(f, tm->tm_mon + 1, 2, '0'); break;
        case 'S': sf_num(f, tm->tm_sec, 2, '0'); break;
        case 's': { struct tm c = *tm; sf_num(f, mktime(&c), 1, '0'); break; }
        case 'u': sf_num(f, (tm->tm_wday + 6) % 7 + 1, 1, '0'); break;
        case 'w': sf_num(f, tm->tm_wday, 1, '0'); break;
        case 'U': sf_num(f, (tm->tm_yday - tm->tm_wday + 7) / 7, 2, '0'); break;
        case 'W': sf_num(f, (tm->tm_yday - (tm->tm_wday + 6) % 7 + 7) / 7, 2, '0'); break;
        case 'V': sf_num(f, sf_iso(tm, &a), 2, '0'); break;
        case 'G': sf_iso(tm, &a); sf_num(f, a, 1, '0'); break;
        case 'g': sf_iso(tm, &a); sf_num(f, (a % 100 + 100) % 100, 2, '0'); break;
        case 'z':
            if (tm->tm_isdst >= 0) {
                long z = tm->tm_gmtoff, m = (z < 0 ? -z : z) / 60;

                sf_car(f, z < 0 ? '-' : '+');
                sf_num(f, m / 60 * 100 + m % 60, 4, '0');
            }
            break;
        case 'Z':
            s = tm->tm_zone ? tm->tm_zone : "";
            sf_str(f, s, (int)strlen(s), f->cambia ? -1 : v);
            break;
        case 'n': sf_str(f, "\n", 1, 0); break;
        case 't': sf_str(f, "\t", 1, 0); break;
        case '%': sf_str(f, "%", 1, 0); break;
        case '\0': fmt--;                       /* the string ends inside */
            /* fall through */
        default:
            sf_str(f, da, (int)(fmt - da) + 1, 0);
        }
    }
    f->alto = alto;
}

size_t strftime(char *buf, size_t max, const char *fmt, const struct tm *tm)
{
    Sf f = { buf, max, 0, 0, 0, 0, -1 };

    if (buf == NULL || fmt == NULL || tm == NULL || max == 0) return 0;
    sf_tutto(&f, fmt, tm);
    if (f.n >= max) { buf[max - 1] = '\0'; return 0; }
    buf[f.n] = '\0';
    return f.n;
}

/* =============================================================================
 * strptime: the other way. The fields that are not in the text stay as they
 * were, and those that follow from it are worked out as glibc does: the day
 * of the week and of the year from the date, the date from the day of the
 * year (%Y %j) or from the week and its day (%Y %U %w).
 * ============================================================================= */
typedef struct { int secolo, due, meta, h12, anno, mese, giorno, wday, yday, sett, tipo_sett; } Sp;

static const char *sp_numero(const char *s, int cifre, int min, int max, int *v)
{
    int n = 0, letti = 0;

    while (*s == ' ') s++;
    while (letti < cifre && *s >= '0' && *s <= '9') {
        n = n * 10 + (*s++ - '0'); letti++;
        if (n * 10 > max) break;
    }
    if (letti == 0 || n < min || n > max) return NULL;
    *v = n;
    return s;
}

/* A name of the list, whole or its first three letters. */
static const char *sp_nome(const char *s, const char *const *nomi, int quanti, int *v)
{
    int i;

    for (i = 0; i < quanti; i++) {
        size_t l = strlen(nomi[i]);

        if (strncasecmp(s, nomi[i], l) == 0) { *v = i; return s + l; }
        if (strncasecmp(s, nomi[i], 3) == 0) { *v = i; return s + 3; }
    }
    return NULL;
}

static const char *sp_tutto(const char *s, const char *fmt, struct tm *tm, Sp *p)
{
    int v;

    for (; *fmt; fmt++) {
        if (*fmt == ' ' || (*fmt >= '\t' && *fmt <= '\r')) {
            while (*s == ' ' || (*s >= '\t' && *s <= '\r')) s++;
            continue;
        }
        if (*fmt != '%') { if (*s++ != *fmt) return NULL; continue; }
        fmt++;
        while (*fmt == '-' || *fmt == '_' || *fmt == '0' || *fmt == '^' || *fmt == '#') fmt++;
        if (*fmt == 'E' || *fmt == 'O') fmt++;
        switch (*fmt) {
        case '%': if (*s++ != '%') return NULL; break;
        case 'a': case 'A':
            if (!(s = sp_nome(s, g_giorni, 7, &v))) return NULL;
            tm->tm_wday = v; p->wday = 1;
            break;
        case 'b': case 'B': case 'h':
            if (!(s = sp_nome(s, g_mesi, 12, &v))) return NULL;
            tm->tm_mon = v; p->mese = 1;
            break;
        case 'c': if (!(s = sp_tutto(s, "%a %b %e %H:%M:%S %Y", tm, p))) return NULL; break;
        case 'C': if (!(s = sp_numero(s, 2, 0, 99, &v))) return NULL; p->secolo = v; p->anno = 1; break;
        case 'e': case 'd':
            if (!(s = sp_numero(s, 2, 1, 31, &v))) return NULL;
            tm->tm_mday = v; p->giorno = 1;
            break;
        case 'x': case 'D': if (!(s = sp_tutto(s, "%m/%d/%y", tm, p))) return NULL; break;
        case 'F': if (!(s = sp_tutto(s, "%Y-%m-%d", tm, p))) return NULL; break;
        case 'k': case 'H':
            if (!(s = sp_numero(s, 2, 0, 23, &v))) return NULL;
            tm->tm_hour = v; p->h12 = 0;
            break;
        case 'l': case 'I':
            if (!(s = sp_numero(s, 2, 1, 12, &v))) return NULL;
            tm->tm_hour = v % 12; p->h12 = 1;
            break;
        case 'j':
            if (!(s = sp_numero(s, 3, 1, 366, &v))) return NULL;
            tm->tm_yday = v - 1; p->yday = 1;
            break;
        case 'm':
            if (!(s = sp_numero(s, 2, 1, 12, &v))) return NULL;
            tm->tm_mon = v - 1; p->mese = 1;
            break;
        case 'M': if (!(s = sp_numero(s, 2, 0, 59, &v))) return NULL; tm->tm_min = v; break;
        case 'S': if (!(s = sp_numero(s, 2, 0, 61, &v))) return NULL; tm->tm_sec = v; break;
        case 'n': case 't': while (*s == ' ' || (*s >= '\t' && *s <= '\r')) s++; break;
        case 'p': case 'P':
            if (strncasecmp(s, "am", 2) == 0) p->meta = 0;
            else if (strncasecmp(s, "pm", 2) == 0) p->meta = 1;
            else return NULL;
            s += 2;
            break;
        case 'r': if (!(s = sp_tutto(s, "%I:%M:%S %p", tm, p))) return NULL; break;
        case 'R': if (!(s = sp_tutto(s, "%H:%M", tm, p))) return NULL; break;
        case 'X': case 'T': if (!(s = sp_tutto(s, "%H:%M:%S", tm, p))) return NULL; break;
        case 's': {
            long long t = 0;
            time_t    x;

            if (*s < '0' || *s > '9') return NULL;
            while (*s >= '0' && *s <= '9') { if (t > TM_ESTREMO) return NULL; t = t * 10 + (*s++ - '0'); }
            x = (time_t)t;
            if (!localtime_r(&x, tm)) return NULL;
            break;
        }
        case 'u':
            if (!(s = sp_numero(s, 1, 1, 7, &v))) return NULL;
            tm->tm_wday = v % 7; p->wday = 1;
            break;
        case 'w':
            if (!(s = sp_numero(s, 1, 0, 6, &v))) return NULL;
            tm->tm_wday = v; p->wday = 1;
            break;
        case 'g': if (!(s = sp_numero(s, 2, 0, 99, &v))) return NULL; break;        /* read, not used: as glibc */
        case 'G':
            if (*s < '0' || *s > '9') return NULL;
            while (*s >= '0' && *s <= '9') s++;
            break;
        case 'U': case 'W':
            if (!(s = sp_numero(s, 2, 0, 53, &v))) return NULL;
            p->sett = v; p->tipo_sett = *fmt;
            break;
        case 'V': if (!(s = sp_numero(s, 2, 0, 53, &v))) return NULL; break;
        case 'y':
            if (!(s = sp_numero(s, 2, 0, 99, &v))) return NULL;
            tm->tm_year = v >= 69 ? v : v + 100;
            p->anno = 1; p->due = 1;                    /* %C, if there is one, comes at the end */
            break;
        case 'Y':
            if (!(s = sp_numero(s, 4, 0, 9999, &v))) return NULL;
            tm->tm_year = v - 1900; p->secolo = -1; p->anno = 1;
            break;
        case 'Z':                               /* a name says nothing sure: skipped */
            while (*s == ' ' || (*s >= '\t' && *s <= '\r')) s++;
            while (*s && *s != ' ' && !(*s >= '\t' && *s <= '\r')) s++;
            break;
        case 'z': {                             /* Z, +hh, +hhmm, +hh:mm */
            int segno, n = 0;

            while (*s == ' ') s++;
            if (*s == 'Z') { s++; tm->tm_gmtoff = 0; break; }
            if (*s != '+' && *s != '-') return NULL;
            segno = *s++ == '-' ? -1 : 1;
            for (v = 0; n < 4 && *s >= '0' && *s <= '9'; ) {
                v = v * 10 + (*s++ - '0');
                if (++n == 2 && *s == ':') s++;
            }
            if (n == 2) v *= 100; else if (n != 4) return NULL;
            if (v % 100 >= 60) return NULL;
            tm->tm_gmtoff = segno * (v / 100 * 3600L + v % 100 * 60L);
            break;
        }
        default: return NULL;
        }
    }
    return s;
}

static const unsigned short g_yday_mesi[2][13] = {
    { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334, 365 },
    { 0, 31, 60, 91, 121, 152, 182, 213, 244, 274, 305, 335, 366 }
};

char *strptime(const char *s, const char *fmt, struct tm *tm)
{
    Sp   p = { -1, 0, -1, 0, 0, 0, 0, 0, 0, 0, 0 };
    long a, g;
    int  b, m;

    s = sp_tutto(s, fmt, tm, &p);
    if (!s) return NULL;
    if (p.h12 && p.meta == 1) tm->tm_hour += 12;
    if (p.secolo >= 0) tm->tm_year = (p.secolo - 19) * 100 + (p.due ? tm->tm_year % 100 : 0);
    a = (long)tm->tm_year + 1900;
    b = SF_BISESTILE(a);
    if (p.yday && !(p.mese && p.giorno)) {      /* the date from the day of the year */
        for (m = 0; m < 11 && tm->tm_yday >= g_yday_mesi[b][m + 1]; m++) ;
        if (!p.mese) tm->tm_mon = m;
        if (!p.giorno) tm->tm_mday = tm->tm_yday - g_yday_mesi[b][m] + 1;
        p.mese = p.giorno = 1;
    }
    if (p.tipo_sett && p.wday && !(p.mese && p.giorno)) {   /* from the week and its day */
        int primo = tm->tm_wday, lun = p.tipo_sett == 'W', w1;

        w1 = (int)(((giorni_da_civile(a, 1u, 1u) + 4) % 7 + 7) % 7);
        tm->tm_yday = (7 - (w1 - lun)) % 7 + (p.sett - 1) * 7 + (primo - lun + 7) % 7;
        g = tm->tm_yday;
        if (g < 0) { tm->tm_year--; a--; b = SF_BISESTILE(a); g += b ? 366 : 365; tm->tm_yday = (int)g; }
        for (m = 0; m < 11 && tm->tm_yday >= g_yday_mesi[b][m + 1]; m++) ;
        if (!p.mese) tm->tm_mon = m;
        if (!p.giorno) tm->tm_mday = tm->tm_yday - g_yday_mesi[b][m] + 1;
        p.mese = p.giorno = p.yday = 1;
    }
    if (p.anno || p.mese || p.giorno) {
        m = tm->tm_mon < 0 || tm->tm_mon > 11 ? 0 : tm->tm_mon;
        g = giorni_da_civile(a, (unsigned)m + 1u, 1u) + (tm->tm_mday - 1);
        if (!p.wday) { tm->tm_wday = (int)((g + 4) % 7); if (tm->tm_wday < 0) tm->tm_wday += 7; }
        if (!p.yday) tm->tm_yday = g_yday_mesi[b][m] + tm->tm_mday - 1;
    }
    return (char *)s;
}
#undef SF_BISESTILE
