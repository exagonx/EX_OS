/* =============================================================================
 * lib/libc_virgola.c - floating point numbers to text and back, exact
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Included by lib/libc.c: printf's f e g a, and strtod, strtof, strtold.
 * (listabug.txt L1 and L2, kernel 0.409.)
 *
 * Until 0.408 both ways went through floating point powers of ten, and every
 * step rounded: one number in two came back with another last digit, %.20f of
 * 0.1 ended in zeros, and %.600f shat all over the stack.
 *
 * ONE NUMBER, ONE SHAPE. A value is a row of limbs in base 10^9 around the
 * decimal point; two operations are enough, and neither ever rounds:
 *
 *     v_su   times 2^s     the carry becomes a new limb in front
 *     v_giu  divided by 2^s  the remainder becomes new limbs behind (a
 *                            division by 2 always ends in decimal)
 *
 * To print m * 2^e, put m down and move it by e: the row is the exact decimal
 * expansion, rounded once, where the format says. To read, put the digits
 * down and move them until the integer part is a 64-bit mantissa: what is
 * left of the point says exactly on which side of the half we are.
 *
 * THE ROW LIVES ON THE STACK, as long as this number needs: a few dozen bytes
 * for everyday ones, 1 KB for 1e300, 10 KB for the last long doubles.
 *
 * ! NO 64-BIT DIVISION WITH THE OPERATOR: on i386 it is a call to libgcc,
 * which EX-OS's programs do not link. v_div9 is one divl.
 * ============================================================================= */
#define V_BASE 1000000000u

typedef struct {
    uint32_t *a;
    int       i, f;         /* the limbs in use: a[i] ... a[f - 1] */
    int       p;            /* the point is before a[p]; it may be outside */
} Fila;

static const uint32_t v_pot[10] = { 1, 10, 100, 1000, 10000, 100000, 1000000, 10000000,
                                    100000000, 1000000000 };

/* n / 10^9 for n < 10^9 * 2^32 */
static inline uint32_t v_div9(uint64_t n, uint32_t *resto)
{
    uint32_t q;

    __asm__("divl %4" : "=a"(q), "=d"(*resto)
            : "0"((uint32_t)n), "1"((uint32_t)(n >> 32)), "rm"(V_BASE) : "cc");
    return q;
}

static uint32_t v_a(const Fila *x, int k) { return (k >= x->i && k < x->f) ? x->a[k] : 0; }

/* times 2^s, s <= 29 */
static void v_su(Fila *x, int s)
{
    uint32_t c = 0;
    int      k;

    for (k = x->f - 1; k >= x->i; k--) c = v_div9(((uint64_t)x->a[k] << s) + c, &x->a[k]);
    if (c) x->a[--x->i] = c;
    while (x->f > x->i && x->a[x->f - 1] == 0) x->f--;
}

/* divided by 2^s, s <= 29 */
static void v_giu(Fila *x, int s)
{
    uint64_t t;
    uint32_t r = 0, m = (1u << s) - 1;
    int      k;

    for (k = x->i; k < x->f || r; k++) {
        t = (uint64_t)r * V_BASE + (k < x->f ? x->a[k] : 0);
        x->a[k] = (uint32_t)(t >> s);
        r = (uint32_t)t & m;
    }
    x->f = k;
    while (x->i < x->f && x->a[x->i] == 0) x->i++;
}

typedef union {
    long double v;
    struct { uint64_t m; uint16_t se; } b;      /* the 80 bits of the x87 */
} V80;

/* =============================================================================
 * To text
 * ============================================================================= */

/* The exponent of the first digit; 0 for zero. */
static int v_primo(const Fila *x)
{
    int n = 1;

    if (x->i >= x->f) return 0;
    while (n < 9 && x->a[x->i] >= v_pot[n]) n++;
    return (x->p - 1 - x->i) * 9 + n - 1;
}

/* The limb and the place in it of the digit of weight 10^e. */
static int v_dove(const Fila *x, int e, int *posto)
{
    int q = e >= 0 ? e / 9 : -((8 - e) / 9);

    *posto = e - q * 9;
    return x->p - 1 - q;
}

static char v_cifra(const Fila *x, int e)
{
    int r, k = v_dove(x, e, &r);

    return (char)('0' + v_a(x, k) / v_pot[r] % 10);
}

/* Keeps the digits down to weight 10^e, half to even. */
static void v_arrotonda(Fila *x, int e)
{
    uint32_t resto, meta, unita;
    int      r, k = v_dove(x, e, &r), coda, su;

    if (k >= x->f || x->i >= x->f) return;
    unita = v_pot[r];
    if (r) { resto = v_a(x, k) % unita;  meta = unita / 2;    coda = x->f > k + 1; }
    else   { resto = v_a(x, k + 1);      meta = V_BASE / 2;   coda = x->f > k + 2; }
    su = resto > meta || (resto == meta && (coda || (v_a(x, k) / unita & 1)));

    if (k < x->i) { x->i = k; x->a[k] = 0; }
    else if (r)   x->a[k] -= resto;
    x->f = k + 1;
    if (su) {
        x->a[k] += unita;
        while (x->a[k] >= V_BASE) {
            x->a[k] -= V_BASE;
            if (--k < x->i) { x->i = k; x->a[k] = 0; }
            x->a[k]++;
        }
    }
    while (x->f > x->i && x->a[x->f - 1] == 0) x->f--;
    while (x->i < x->f && x->a[x->i] == 0) x->i++;
}

/* %a: `cifre` hexadecimal digits after the point in the low bits of m, the
 * leading one above them. */
static void u_esa(Uscita *u, uint64_t m, int e, int cifre, int prec, char segno,
                  int ampiezza, int sinistra, int zeri, int alt, int maiuscolo)
{
    const char *hex = maiuscolo ? "0123456789ABCDEF" : "0123456789abcdef";
    char        esp[8];
    int         n = 0, k, len, pad, ae;

    if (prec >= 0 && prec < cifre) {
        int      via = (cifre - prec) * 4;
        uint64_t sotto = m << (64 - via), meta = 1ull << 63;

        m >>= via;
        if (sotto > meta || (sotto == meta && (m & 1))) m++;
        cifre = prec;
        if (cifre < 15 && (m >> (cifre * 4 + 4))) { m >>= 4; e += 4; }
    } else if (prec < 0) {
        while (cifre > 0 && (m & 15) == 0) { m >>= 4; cifre--; }
    }
    if (prec < 0) prec = cifre;

    ae = e < 0 ? -e : e;
    do { esp[n++] = (char)('0' + ae % 10); ae /= 10; } while (ae);
    len = (segno != 0) + 3 + (prec > 0 || alt) + prec + 2 + n;
    pad = ampiezza - len;

    if (!sinistra && !zeri) u_ripeti(u, ' ', pad);
    if (segno) u_car(u, segno);
    u_car(u, '0'); u_car(u, maiuscolo ? 'X' : 'x');
    if (!sinistra && zeri) u_ripeti(u, '0', pad);
    u_car(u, hex[(m >> (cifre * 4)) & 15]);
    if (prec > 0 || alt) u_car(u, '.');
    for (k = cifre - 1; k >= 0; k--) u_car(u, hex[(m >> (k * 4)) & 15]);
    u_ripeti(u, '0', prec - cifre);
    u_car(u, maiuscolo ? 'P' : 'p');
    u_car(u, e < 0 ? '-' : '+');
    while (n) u_car(u, esp[--n]);
    if (sinistra) u_ripeti(u, ' ', pad);
}

/* f e g a. `lungo`: v was a long double (%a shows its own digits). `segno`:
 * what a positive number gets in front, '+', ' ' or 0. */
static void u_virgola(Uscita *u, long double v, int lungo, char conv, int prec, char segno,
                      int ampiezza, int sinistra, int zeri, int alt, int maiuscolo)
{
    V80      w;
    Fila     x;
    uint64_t m;
    int      e, primo, len, pad, k, davanti, dietro;

    w.v = v;
    m   = w.b.m;
    e   = w.b.se & 0x7FFF;
    if (w.b.se & 0x8000) segno = '-';

    if (e == 0x7FFF) {                                  /* no zeros in front of a word */
        const char *s = (m << 1) ? (maiuscolo ? "NAN" : "nan") : (maiuscolo ? "INF" : "inf");

        pad = ampiezza - 3 - (segno != 0);
        if (!sinistra) u_ripeti(u, ' ', pad);
        if (segno) u_car(u, segno);
        while (*s) u_car(u, *s++);
        if (sinistra) u_ripeti(u, ' ', pad);
        return;
    }
    e = (e ? e : 1) - 16383 - 63;                       /* the value is m * 2^e */

    if (conv == 'a') {
        if (m == 0)     { e = 0; k = lungo ? 15 : 13; }
        else if (lungo) { e += 60; k = 15; }
        else {                                          /* a double's own shape */
            e += 63; m >>= 11; k = 13;
            if (e < -1022) { m >>= -1022 - e; e = -1022; }
        }
        u_esa(u, m, e, k, prec, segno, ampiezza, sinistra, zeri, alt, maiuscolo);
        return;
    }

    while (m && !(m & 1)) { m >>= 1; e++; }
    davanti = 2 + (e > 0 ? e / 29 + 1 : 0);             /* 2^29 < 10^9: a limb a step */
    dietro  = 5 + (e < 0 ? -e / 9 + 1 : 0);             /* a digit a bit, nine a limb */
    x.a = (uint32_t *)__builtin_alloca((size_t)(davanti + 3 + dietro) * sizeof(uint32_t));
    x.i = davanti; x.p = x.f = davanti + 3;
    {
        uint32_t r, alto = v_div9(m >> 32, &r);         /* two divl, high half first */

        r = v_div9(((uint64_t)r << 32) | (uint32_t)m, &x.a[x.i + 2]);
        x.a[x.i] = v_div9(((uint64_t)alto << 32) | r, &x.a[x.i + 1]);
    }
    while (x.i < x.f && x.a[x.i] == 0) x.i++;
    while (x.f > x.i && x.a[x.f - 1] == 0) x.f--;
    if (m) {
        while (e > 0) { k = e >  29 ? 29 : e;  v_su(&x, k);  e -= k; }
        while (e < 0) { k = e < -29 ? 29 : -e; v_giu(&x, k); e += k; }
    }

    if (prec < 0) prec = 6;
    if (conv == 'f') {
        v_arrotonda(&x, -prec);
        primo = v_primo(&x);
    } else {
        if (conv == 'g' && prec == 0) prec = 1;
        v_arrotonda(&x, v_primo(&x) - prec + (conv == 'g'));
        primo = v_primo(&x);
        if (conv == 'g') {
            int ultimo = primo, scient = primo < -4 || primo >= prec;

            if (x.i < x.f) {                            /* the last digit that is not 0 */
                uint32_t l = x.a[x.f - 1];

                for (ultimo = (x.p - x.f) * 9; l % 10 == 0; l /= 10) ultimo++;
            }
            prec = scient ? prec - 1 : prec - 1 - primo;
            conv = scient ? 'e' : 'f';
            if (!alt) {
                k = scient ? primo - ultimo : -ultimo;
                if (k < 0) k = 0;
                if (k < prec) prec = k;
            }
        }
    }

    len = (segno != 0) + 1 + (prec > 0 || alt) + prec;
    if (conv == 'f') { if (primo > 0) len += primo; }
    else             len += primo > 999 || primo < -999 ? 6 : primo > 99 || primo < -99 ? 5 : 4;
    pad = ampiezza - len;

    if (!sinistra && !zeri) u_ripeti(u, ' ', pad);
    if (segno) u_car(u, segno);
    if (!sinistra && zeri) u_ripeti(u, '0', pad);
    if (conv == 'f') {
        for (k = primo > 0 ? primo : 0; k >= 0; k--) u_car(u, v_cifra(&x, k));
        if (prec > 0 || alt) u_car(u, '.');
        for (k = 1; k <= prec; k++) {
            if (x.p + (k - 1) / 9 >= x.f) { u_ripeti(u, '0', prec - k + 1); break; }
            u_car(u, v_cifra(&x, -k));
        }
    } else {
        u_car(u, v_cifra(&x, primo));
        if (prec > 0 || alt) u_car(u, '.');
        for (k = 1; k <= prec; k++) u_car(u, v_cifra(&x, primo - k));
        u_car(u, maiuscolo ? 'E' : 'e');
        u_car(u, primo < 0 ? '-' : '+');
        if (primo < 0) primo = -primo;
        if (primo > 999) u_car(u, (char)('0' + primo / 1000));
        if (primo > 99)  u_car(u, (char)('0' + primo / 100 % 10));
        u_car(u, (char)('0' + primo / 10 % 10));
        u_car(u, (char)('0' + primo % 10));
    }
    if (sinistra) u_ripeti(u, ' ', pad);
}

/* =============================================================================
 * From text
 * ============================================================================= */
typedef struct {
    int bit;                /* of the mantissa */
    int emin, emax;         /* of the first bit, 2^emin the smallest normal */
    int dmin, dmax;         /* the first digit's exponent: below 0, above inf */
    int cifre;              /* past these only «something else» matters */
} Formato;

static const Formato v_float  = { 24,   -126,   127,   -47,   39,   160 };
static const Formato v_double = { 53,  -1022,  1023,  -326,  309,   800 };
static const Formato v_lungo  = { 64, -16382, 16383, -4953, 4933, 11600 };

/* m * 2^e, m with the top bit set, rounded to the format. `resto`: what m
 * leaves out, 0 nothing, 1 under half a unit of m, 2 half, 3 above. */
static long double v_monta(uint64_t m, int e, int resto, const Formato *f)
{
    V80 w;
    int via = 64 - f->bit, su, perso, z;

    e += 63;
    if (e < f->emin) via += f->emin - e;
    if (via == 0) {
        su    = resto == 3 || (resto == 2 && (m & 1));
        perso = resto;
    } else if (via > 64) {
        su = 0; perso = 1; m = 0;
    } else {
        uint64_t sotto = m << (64 - via), meta = 1ull << 63;

        m     = via == 64 ? 0 : m >> via;
        su    = sotto > meta || (sotto == meta && (resto || (m & 1)));
        perso = sotto != 0 || resto;
    }
    if (perso && e < f->emin) errno = ERANGE;
    e += via;                                           /* the weight of bit 63 now */
    m += (uint64_t)su;
    if (su && m == 0) { m = 1ull << 63; e++; }          /* all ones: it grew a bit */
    if (m == 0) return 0.0L;
    for (z = 0; !(m >> 63); z++) m <<= 1;
    e -= z;
    if (e > f->emax) { errno = ERANGE; return __builtin_infl(); }
    if (e < -16382) { m >>= -16382 - e; e = -16383; }   /* the x87's denormals */
    w.b.se = (uint16_t)(e + 16383);
    w.b.m  = m;
    return w.v;
}

/* An exponent, or nothing if no digit follows. */
static const char *v_esponente(const char *p, long *e)
{
    const char *q = p + 1;
    long        v = 0;
    int         neg = 0;

    if (*q == '+' || *q == '-') neg = *q++ == '-';
    if (!isdigit((unsigned char)*q)) return p;
    for (; isdigit((unsigned char)*q); q++) if (v < 100000000L) v = v * 10 + (*q - '0');
    *e = neg ? -v : v;
    return q;
}

/* p at the first digit or point after "0x". */
static long double v_da_esa(const char *p, const char **fine, const Formato *f)
{
    uint64_t m = 0;
    uint32_t oltre = 0;
    long     e = 0, esp = 0;
    int      n = 0, punto = 0, coda = 0, z = 0;

    for (;; p++) {
        int c = (unsigned char)*p, d;

        if (c == '.' && !punto) { punto = 1; continue; }
        if (!isxdigit(c)) break;
        d = isdigit(c) ? c - '0' : tolower(c) - 'a' + 10;
        if (n == 0 && d == 0) { if (punto) e -= 4; continue; }
        if (n < 16)      m = m << 4 | (unsigned)d;
        else if (n < 24) oltre = oltre << 4 | (unsigned)d;
        else             coda |= d;
        if (n >= 16) e += 4;
        if (punto)   e -= 4;
        n++;
    }
    if (*p == 'p' || *p == 'P') p = v_esponente(p, &esp);
    *fine = p;
    if (n == 0) return 0.0L;
    if (n < 16) { m <<= (16 - n) * 4; e -= (16 - n) * 4; }
    if (n > 16 && n < 24) oltre <<= (24 - n) * 4;
    while (!(m >> 63)) { m = m << 1 | oltre >> 31; oltre <<= 1; z++; }
    e += esp - z;
    if (e >  40000) e =  40000;
    if (e < -40000) e = -40000;
    return v_monta(m, (int)e, oltre > 0x80000000u ? 3 : oltre == 0x80000000u ? (coda ? 3 : 2)
                              : (oltre || coda) ? 1 : 0, f);
}

/* p at the first digit or point. */
static long double v_da_dieci(const char *p, const char **fine, const Formato *f)
{
    const char *q, *prima = NULL;           /* the first digit that is not 0 */
    long        primo = 0, esp = 0;         /* its weight */
    int         n = 0, punto = 0, coda = 0, e = 0, q9, posto, davanti, k, r;
    Fila        x;
    uint64_t    m;

    for (q = p; ; q++) {
        if (*q == '.' && !punto) { punto = 1; continue; }
        if (!isdigit((unsigned char)*q)) break;
        if (prima == NULL) {
            if (*q == '0') { if (punto) primo--; continue; }
            prima = q;
            if (punto) primo--;
        } else if (!punto) {
            primo++;
        }
        if (n < f->cifre) n++;
        else if (*q != '0') coda = 1;
    }
    if (*q == 'e' || *q == 'E') q = v_esponente(q, &esp);
    *fine = q;
    if (prima == NULL) return 0.0L;
    primo += esp;
    if (primo > f->dmax) { errno = ERANGE; return __builtin_infl(); }
    if (primo < f->dmin) { errno = ERANGE; return 0.0L; }

#ifdef __x86_64__
    /* The everyday number: digits and power both exact in a double, one
     * operation, one rounding. Not on the x87, which would round twice. */
    if (f == &v_double && n <= 15 && primo - n + 1 >= -22 && primo - n + 1 <= 22) {
        static const double p10[] = {
            1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
            1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22 };
        long long   i = 0;
        const char *c = prima;

        for (k = 0; k < n; c++) if (*c != '.') { i = i * 10 + (*c - '0'); k++; }
        k = (int)primo - n + 1;
        return k < 0 ? (double)i / p10[-k] : (double)i * p10[k];
    }
#endif

    /* The digits in limbs aligned to the point. In front, room to grow up to
     * three limbs of integer; behind, for the bits that go down there. */
    q9      = primo >= 0 ? (int)primo / 9 : -(int)((8 - primo) / 9);
    posto   = (int)primo - q9 * 9;
    davanti = 3 + (q9 < 2 ? 2 - q9 : 0);
    k       = davanti + (n + 9) / 9 + 2 + (primo > 0 ? q9 + 2 + (int)primo * 10 / 27 : 0) + 8;
    x.a = (uint32_t *)__builtin_alloca((size_t)k * sizeof(uint32_t));
    x.i = davanti; x.p = davanti + q9 + 1; x.f = davanti + 1;
    x.a[x.i] = 0;
    for (k = 0; k < n + coda; prima++) {
        if (*prima == '.') continue;
        if (posto < 0) { x.a[x.f++] = 0; posto = 8; }
        /* past the last useful digit, a 1 stands for all the others */
        x.a[x.f - 1] += (k < n ? (uint32_t)(*prima - '0') : 1u) * v_pot[posto--];
        k++;
    }
    while (x.a[x.f - 1] == 0) x.f--;

    for (;;) {
        k = x.p - x.i;
        if (k > 3) { v_giu(&x, 29); e += 29; continue; }
        if (k < 3) { v_su(&x, 29);  e -= 29; continue; }
        r = 32 - __builtin_clz(x.a[x.i]);
        if (x.a[x.i] >= 19) { r = r > 6 ? r - 5 : 1; v_giu(&x, r); e += r; continue; }
        m = ((uint64_t)x.a[x.i] * V_BASE + v_a(&x, x.i + 1)) * V_BASE + v_a(&x, x.i + 2);
        if (x.a[x.i] == 18 && !(m >> 63)) { v_giu(&x, 1); e++; continue; }   /* 2^64 passed */
        if (m >> 63) break;
        for (r = 0; !(m >> 63); r++) m <<= 1;
        v_su(&x, r); e -= r;
    }
    k = x.i + 3;
    r = v_a(&x, k) > V_BASE / 2 ? 3 : v_a(&x, k) == V_BASE / 2 ? (x.f > k + 1 ? 3 : 2)
      : x.f > k ? 1 : 0;
    return v_monta(m, e, r, f);
}

static int v_parola(const char *p, const char *parola)
{
    int n = 0;

    while (parola[n] && tolower((unsigned char)p[n]) == parola[n]) n++;
    return parola[n] ? 0 : n;
}

static long double v_leggi(const char *s, char **fine, const Formato *f)
{
    const char *p = s, *q;
    long double v;
    int         neg = 0, n;

    while (isspace((unsigned char)*p)) p++;
    if (*p == '+' || *p == '-') neg = *p++ == '-';

    if (isdigit((unsigned char)*p) || (*p == '.' && isdigit((unsigned char)p[1]))) {
        if (*p == '0' && (p[1] == 'x' || p[1] == 'X') &&
            (isxdigit((unsigned char)p[2]) || (p[2] == '.' && isxdigit((unsigned char)p[3]))))
            v = v_da_esa(p + 2, &q, f);
        else
            v = v_da_dieci(p, &q, f);
    } else if ((n = v_parola(p, "infinity")) != 0 || (n = v_parola(p, "inf")) != 0) {
        v = __builtin_infl(); q = p + n;
    } else if ((n = v_parola(p, "nan")) != 0) {
        q = p + n;
        v = __builtin_nanl("");
        if (*q == '(') {                                /* nan(letters and digits) */
            const char *c = q + 1;

            while (isalnum((unsigned char)*c) || *c == '_') c++;
            if (*c == ')') q = c + 1;
        }
    } else {                                            /* not a number: back to the start */
        v = 0.0L; q = s; neg = 0;
    }
    if (fine) *fine = (char *)q;
    return neg ? -v : v;
}
