/* =============================================================================
 * lib/libc_crypt.c — crypt(), <shadow.h>, getusershell (voce 189, vsftpd)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Included by lib/libc.c after <pwd.h>'s functions (it uses their
 * UTENTI_FILE neighbourhood and sha256_*).
 *
 * ! WHY: a server that checks a password (vsftpd, and every one after it)
 * asks getspnam() for the user's hash and compares crypt(password, hash)
 * with it, as on every Unix. EX-OS had neither: httpd's htpasswd carried a
 * patch around the missing crypt().
 *
 * THE HASHES crypt() KNOWS, picked by the prefix of the setting:
 *   $exos$salt$     EX-OS's own: SHA-256 in hex of "salt:password", the
 *                    /boot/ombra format login and lib/exuser write
 *   $6$[rounds=N$]salt$  SHA-512-crypt, Linux's default (Drepper's spec)
 *   $5$[rounds=N$]salt$  SHA-256-crypt
 *   $1$salt$        MD5-crypt (old, kept for old files)
 * Anything else (DES, bcrypt, yescrypt): "*0" and EINVAL, as libxcrypt
 * answers a method it does not know. "*0" never matches a stored hash.
 *
 * <shadow.h>: /boot/ombra is "nome:sale:impronta", root only. An entry
 * becomes sp_pwdp = "$exos$sale$impronta" and the ageing fields -1 (not
 * set), so crypt(password, sp_pwdp) == sp_pwdp is the check, as with Linux's
 * /etc/shadow. sgetspent also reads Linux's nine-field lines.
 * ============================================================================= */

#define OMBRA_FILE  "/boot/ombra"
#define SHELLS_FILE "/boot/shells"

/* ---------------------------------------------------------------------------
 * SHA-512 (FIPS 180-4), for $6$
 * --------------------------------------------------------------------------- */
typedef struct {
    uint64_t h[8];
    uint8_t  resto[128];
    unsigned n_resto;
    uint64_t bit;
} Sha512;

static const uint64_t K512[80] = {
0x428a2f98d728ae22ULL, 0x7137449123ef65cdULL, 0xb5c0fbcfec4d3b2fULL, 0xe9b5dba58189dbbcULL,
0x3956c25bf348b538ULL, 0x59f111f1b605d019ULL, 0x923f82a4af194f9bULL, 0xab1c5ed5da6d8118ULL,
0xd807aa98a3030242ULL, 0x12835b0145706fbeULL, 0x243185be4ee4b28cULL, 0x550c7dc3d5ffb4e2ULL,
0x72be5d74f27b896fULL, 0x80deb1fe3b1696b1ULL, 0x9bdc06a725c71235ULL, 0xc19bf174cf692694ULL,
0xe49b69c19ef14ad2ULL, 0xefbe4786384f25e3ULL, 0x0fc19dc68b8cd5b5ULL, 0x240ca1cc77ac9c65ULL,
0x2de92c6f592b0275ULL, 0x4a7484aa6ea6e483ULL, 0x5cb0a9dcbd41fbd4ULL, 0x76f988da831153b5ULL,
0x983e5152ee66dfabULL, 0xa831c66d2db43210ULL, 0xb00327c898fb213fULL, 0xbf597fc7beef0ee4ULL,
0xc6e00bf33da88fc2ULL, 0xd5a79147930aa725ULL, 0x06ca6351e003826fULL, 0x142929670a0e6e70ULL,
0x27b70a8546d22ffcULL, 0x2e1b21385c26c926ULL, 0x4d2c6dfc5ac42aedULL, 0x53380d139d95b3dfULL,
0x650a73548baf63deULL, 0x766a0abb3c77b2a8ULL, 0x81c2c92e47edaee6ULL, 0x92722c851482353bULL,
0xa2bfe8a14cf10364ULL, 0xa81a664bbc423001ULL, 0xc24b8b70d0f89791ULL, 0xc76c51a30654be30ULL,
0xd192e819d6ef5218ULL, 0xd69906245565a910ULL, 0xf40e35855771202aULL, 0x106aa07032bbd1b8ULL,
0x19a4c116b8d2d0c8ULL, 0x1e376c085141ab53ULL, 0x2748774cdf8eeb99ULL, 0x34b0bcb5e19b48a8ULL,
0x391c0cb3c5c95a63ULL, 0x4ed8aa4ae3418acbULL, 0x5b9cca4f7763e373ULL, 0x682e6ff3d6b2b8a3ULL,
0x748f82ee5defb2fcULL, 0x78a5636f43172f60ULL, 0x84c87814a1f0ab72ULL, 0x8cc702081a6439ecULL,
0x90befffa23631e28ULL, 0xa4506cebde82bde9ULL, 0xbef9a3f7b2c67915ULL, 0xc67178f2e372532bULL,
0xca273eceea26619cULL, 0xd186b8c721c0c207ULL, 0xeada7dd6cde0eb1eULL, 0xf57d4f7fee6ed178ULL,
0x06f067aa72176fbaULL, 0x0a637dc5a2c898a6ULL, 0x113f9804bef90daeULL, 0x1b710b35131c471bULL,
0x28db77f523047d84ULL, 0x32caab7b40c72493ULL, 0x3c9ebe0a15c9bebcULL, 0x431d67c49c100d4cULL,
0x4cc5d4becb3e42b6ULL, 0x597f299cfc657e2aULL, 0x5fcb6fab3ad6faecULL, 0x6c44198c4a475817ULL
};

#define ROR64(x, n) (((x) >> (n)) | ((x) << (64 - (n))))

static void sha512_blocco(Sha512 *s, const uint8_t *p)
{
    uint64_t w[80], a, b, c, d, e, f, g, h, t1, t2;
    int i;

    for (i = 0; i < 16; i++, p += 8)
        w[i] = ((uint64_t)p[0] << 56) | ((uint64_t)p[1] << 48) | ((uint64_t)p[2] << 40) |
               ((uint64_t)p[3] << 32) | ((uint64_t)p[4] << 24) | ((uint64_t)p[5] << 16) |
               ((uint64_t)p[6] << 8) | (uint64_t)p[7];
    for (; i < 80; i++) {
        uint64_t s0 = ROR64(w[i - 15], 1) ^ ROR64(w[i - 15], 8) ^ (w[i - 15] >> 7);
        uint64_t s1 = ROR64(w[i - 2], 19) ^ ROR64(w[i - 2], 61) ^ (w[i - 2] >> 6);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = s->h[0]; b = s->h[1]; c = s->h[2]; d = s->h[3];
    e = s->h[4]; f = s->h[5]; g = s->h[6]; h = s->h[7];
    for (i = 0; i < 80; i++) {
        t1 = h + (ROR64(e, 14) ^ ROR64(e, 18) ^ ROR64(e, 41)) + ((e & f) ^ (~e & g)) + K512[i] + w[i];
        t2 = (ROR64(a, 28) ^ ROR64(a, 34) ^ ROR64(a, 39)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d;
    s->h[4] += e; s->h[5] += f; s->h[6] += g; s->h[7] += h;
}

static void sha512_avvia(Sha512 *s)
{
    static const uint64_t H0[8] = {
        0x6a09e667f3bcc908ULL, 0xbb67ae8584caa73bULL, 0x3c6ef372fe94f82bULL, 0xa54ff53a5f1d36f1ULL,
        0x510e527fade682d1ULL, 0x9b05688c2b3e6c1fULL, 0x1f83d9abfb41bd6bULL, 0x5be0cd19137e2179ULL
    };
    memcpy(s->h, H0, sizeof H0);
    s->n_resto = 0;
    s->bit = 0;
}

static void sha512_dai(Sha512 *s, const void *dati, size_t len)
{
    const uint8_t *p = (const uint8_t *)dati;

    s->bit += (uint64_t)len * 8u;
    while (len) {
        size_t n = 128u - s->n_resto;
        if (n > len) n = len;
        memcpy(s->resto + s->n_resto, p, n);
        s->n_resto += (unsigned)n; p += n; len -= n;
        if (s->n_resto == 128) { sha512_blocco(s, s->resto); s->n_resto = 0; }
    }
}

static void sha512_fine(Sha512 *s, uint8_t out[64])
{
    uint64_t bit = s->bit;
    int i;

    s->resto[s->n_resto++] = 0x80;
    if (s->n_resto > 112) {
        memset(s->resto + s->n_resto, 0, 128 - s->n_resto);
        sha512_blocco(s, s->resto);
        s->n_resto = 0;
    }
    memset(s->resto + s->n_resto, 0, 120 - s->n_resto);   /* the high 64 bits of the length are 0 */
    for (i = 0; i < 8; i++) s->resto[120 + i] = (uint8_t)(bit >> (56 - 8 * i));
    sha512_blocco(s, s->resto);
    for (i = 0; i < 64; i++) out[i] = (uint8_t)(s->h[i / 8] >> (56 - 8 * (i % 8)));
}

/* ---------------------------------------------------------------------------
 * MD5 (RFC 1321), for $1$
 * --------------------------------------------------------------------------- */
typedef struct {
    uint32_t h[4];
    uint8_t  resto[64];
    unsigned n_resto;
    uint64_t bit;
} Md5;

static const uint32_t K_MD5[64] = {
0xd76aa478u, 0xe8c7b756u, 0x242070dbu, 0xc1bdceeeu, 0xf57c0fafu, 0x4787c62au, 0xa8304613u, 0xfd469501u,
0x698098d8u, 0x8b44f7afu, 0xffff5bb1u, 0x895cd7beu, 0x6b901122u, 0xfd987193u, 0xa679438eu, 0x49b40821u,
0xf61e2562u, 0xc040b340u, 0x265e5a51u, 0xe9b6c7aau, 0xd62f105du, 0x02441453u, 0xd8a1e681u, 0xe7d3fbc8u,
0x21e1cde6u, 0xc33707d6u, 0xf4d50d87u, 0x455a14edu, 0xa9e3e905u, 0xfcefa3f8u, 0x676f02d9u, 0x8d2a4c8au,
0xfffa3942u, 0x8771f681u, 0x6d9d6122u, 0xfde5380cu, 0xa4beea44u, 0x4bdecfa9u, 0xf6bb4b60u, 0xbebfbc70u,
0x289b7ec6u, 0xeaa127fau, 0xd4ef3085u, 0x04881d05u, 0xd9d4d039u, 0xe6db99e5u, 0x1fa27cf8u, 0xc4ac5665u,
0xf4292244u, 0x432aff97u, 0xab9423a7u, 0xfc93a039u, 0x655b59c3u, 0x8f0ccc92u, 0xffeff47du, 0x85845dd1u,
0x6fa87e4fu, 0xfe2ce6e0u, 0xa3014314u, 0x4e0811a1u, 0xf7537e82u, 0xbd3af235u, 0x2ad7d2bbu, 0xeb86d391u
};
static const uint8_t R_MD5[64] = {
    7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
    5,  9, 14, 20, 5,  9, 14, 20, 5,  9, 14, 20, 5,  9, 14, 20,
    4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
    6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21
};

static void md5_blocco(Md5 *s, const uint8_t *p)
{
    uint32_t w[16], a = s->h[0], b = s->h[1], c = s->h[2], d = s->h[3], f, t;
    int i, g;

    for (i = 0; i < 16; i++)
        w[i] = (uint32_t)p[4 * i] | ((uint32_t)p[4 * i + 1] << 8) |
               ((uint32_t)p[4 * i + 2] << 16) | ((uint32_t)p[4 * i + 3] << 24);
    for (i = 0; i < 64; i++) {
        if (i < 16)      { f = (b & c) | (~b & d); g = i; }
        else if (i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) & 15; }
        else if (i < 48) { f = b ^ c ^ d;          g = (3 * i + 5) & 15; }
        else             { f = c ^ (b | ~d);       g = (7 * i) & 15; }
        t = d; d = c; c = b;
        f = a + f + K_MD5[i] + w[g];
        b = b + ((f << R_MD5[i]) | (f >> (32 - R_MD5[i])));
        a = t;
    }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d;
}

static void md5_avvia(Md5 *s)
{
    s->h[0] = 0x67452301u; s->h[1] = 0xefcdab89u; s->h[2] = 0x98badcfeu; s->h[3] = 0x10325476u;
    s->n_resto = 0;
    s->bit = 0;
}

static void md5_dai(Md5 *s, const void *dati, size_t len)
{
    const uint8_t *p = (const uint8_t *)dati;

    s->bit += (uint64_t)len * 8u;
    while (len) {
        size_t n = 64u - s->n_resto;
        if (n > len) n = len;
        memcpy(s->resto + s->n_resto, p, n);
        s->n_resto += (unsigned)n; p += n; len -= n;
        if (s->n_resto == 64) { md5_blocco(s, s->resto); s->n_resto = 0; }
    }
}

static void md5_fine(Md5 *s, uint8_t out[16])
{
    uint64_t bit = s->bit;
    int i;

    s->resto[s->n_resto++] = 0x80;
    if (s->n_resto > 56) {
        memset(s->resto + s->n_resto, 0, 64 - s->n_resto);
        md5_blocco(s, s->resto);
        s->n_resto = 0;
    }
    memset(s->resto + s->n_resto, 0, 56 - s->n_resto);
    for (i = 0; i < 8; i++) s->resto[56 + i] = (uint8_t)(bit >> (8 * i));
    md5_blocco(s, s->resto);
    for (i = 0; i < 16; i++) out[i] = (uint8_t)(s->h[i / 4] >> (8 * (i % 4)));
}

/* ---------------------------------------------------------------------------
 * crypt()
 * --------------------------------------------------------------------------- */
struct crypt_data {                 /* libxcrypt's layout: 32768 bytes */
    char output[384];
    char setting[384];
    char input[512];
    char reserved[767];
    char initialized;
    char internal[30720];
};

static const char ITOA64[] = "./0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";

static char *b64_24(char *o, unsigned b2, unsigned b1, unsigned b0, int n)
{
    unsigned w = (b2 << 16) | (b1 << 8) | b0;

    while (n-- > 0) { *o++ = ITOA64[w & 0x3f]; w >>= 6; }
    return o;
}

/* the hash of $5$ and $6$ behind one face: Sha256 of the libc, or Sha512 */
typedef struct {
    int lungo;                      /* 32 or 64 */
    union { Sha256 c; Sha512 l; } u;
} Hsc;

static void hsc_avvia(Hsc *h) { if (h->lungo == 32) sha256_avvia(&h->u.c); else sha512_avvia(&h->u.l); }
static void hsc_dai(Hsc *h, const void *p, size_t n) { if (h->lungo == 32) sha256_dai(&h->u.c, p, n); else sha512_dai(&h->u.l, p, n); }
static void hsc_fine(Hsc *h, uint8_t *o) { if (h->lungo == 32) sha256_fine(&h->u.c, o); else sha512_fine(&h->u.l, o); }

/* ! THE ROUNDS ARE THE COST: 5000 by default, an attacker pays them for
 * every guess. Clamped as glibc does (1000..999999999); "rounds=" goes in
 * the answer only when the setting had it. */
static char *crypt_sha(const char *chiave, const char *imp, char *out, size_t dim, int lungo)
{
    static const uint8_t P256[30] = { 0,10,20, 21,1,11, 12,22,2, 3,13,23, 24,4,14,
                                      15,25,5, 6,16,26, 27,7,17, 18,28,8, 9,19,29 };
    static const uint8_t P512[63] = { 0,21,42, 22,43,1, 44,2,23, 3,24,45, 25,46,4,
                                      47,5,26, 6,27,48, 28,49,7, 50,8,29, 9,30,51,
                                      31,52,10, 53,11,32, 12,33,54, 34,55,13, 56,14,35,
                                      15,36,57, 37,58,16, 59,17,38, 18,39,60, 40,61,19,
                                      62,20,41 };
    const char *sale = imp + 3;
    unsigned long giri = 5000;
    int     dichiarati = 0, i;
    size_t  kl = strlen(chiave), sl, n;
    uint8_t a[64], b[64], dp[64], ds[64], *p = NULL, *s = NULL;
    Hsc     h, h2;
    char   *o;

    if (strncmp(sale, "rounds=", 7) == 0) {
        char *fine;
        unsigned long r = strtoul(sale + 7, &fine, 10);
        if (fine == sale + 7 || *fine != '$') return NULL;
        giri = r < 1000 ? 1000 : r > 999999999UL ? 999999999UL : r;
        dichiarati = 1;
        sale = fine + 1;
    }
    for (sl = 0; sl < 16 && sale[sl] && sale[sl] != '$'; sl++) ;
    h.lungo = h2.lungo = lungo;

    /* B = H(key salt key) */
    hsc_avvia(&h2); hsc_dai(&h2, chiave, kl); hsc_dai(&h2, sale, sl); hsc_dai(&h2, chiave, kl);
    hsc_fine(&h2, b);
    /* A = H(key salt B-for-each-key-byte, then key or B by the bits of kl) */
    hsc_avvia(&h); hsc_dai(&h, chiave, kl); hsc_dai(&h, sale, sl);
    for (n = kl; n > (size_t)lungo; n -= (size_t)lungo) hsc_dai(&h, b, (size_t)lungo);
    hsc_dai(&h, b, n);
    for (n = kl; n > 0; n >>= 1) {
        if (n & 1) hsc_dai(&h, b, (size_t)lungo);
        else       hsc_dai(&h, chiave, kl);
    }
    hsc_fine(&h, a);
    /* P: H(key kl times), stretched to kl bytes */
    hsc_avvia(&h2);
    for (n = 0; n < kl; n++) hsc_dai(&h2, chiave, kl);
    hsc_fine(&h2, dp);
    p = (uint8_t *)malloc(kl + 1);
    /* S: H(salt 16+A[0] times), stretched to sl bytes */
    hsc_avvia(&h2);
    for (n = 0; n < 16u + a[0]; n++) hsc_dai(&h2, sale, sl);
    hsc_fine(&h2, ds);
    s = (uint8_t *)malloc(sl + 1);
    if (!p || !s) { free(p); free(s); errno = ENOMEM; return NULL; }
    for (n = 0; n < kl; n++) p[n] = dp[n % (size_t)lungo];
    for (n = 0; n < sl; n++) s[n] = ds[n % (size_t)lungo];

    for (n = 0; n < giri; n++) {
        hsc_avvia(&h);
        if (n & 1) hsc_dai(&h, p, kl); else hsc_dai(&h, a, (size_t)lungo);
        if (n % 3) hsc_dai(&h, s, sl);
        if (n % 7) hsc_dai(&h, p, kl);
        if (n & 1) hsc_dai(&h, a, (size_t)lungo); else hsc_dai(&h, p, kl);
        hsc_fine(&h, a);
    }
    memset(p, 0, kl); free(p);
    memset(s, 0, sl); free(s);
    memset(dp, 0, sizeof dp); memset(ds, 0, sizeof ds); memset(b, 0, sizeof b);

    /* "$5$" rounds=N$ salt $ 43 or 86 characters */
    if (dim < 3 + 20 + sl + 1 + 86 + 1) { errno = ERANGE; return NULL; }
    o = out + snprintf(out, dim, "$%c$", lungo == 32 ? '5' : '6');
    if (dichiarati) o += snprintf(o, dim - (size_t)(o - out), "rounds=%lu$", giri);
    memcpy(o, sale, sl); o += sl; *o++ = '$';
    if (lungo == 32) {
        for (i = 0; i < 30; i += 3) o = b64_24(o, a[P256[i]], a[P256[i + 1]], a[P256[i + 2]], 4);
        o = b64_24(o, 0, a[31], a[30], 3);
    } else {
        for (i = 0; i < 63; i += 3) o = b64_24(o, a[P512[i]], a[P512[i + 1]], a[P512[i + 2]], 4);
        o = b64_24(o, 0, 0, a[63], 2);
    }
    *o = 0;
    memset(a, 0, sizeof a);
    return out;
}

static char *crypt_md5(const char *chiave, const char *imp, char *out, size_t dim)
{
    const char *sale = imp + 3;
    size_t  kl = strlen(chiave), sl, n;
    uint8_t f[16];
    Md5     c, c1;
    int     i;
    char   *o;

    for (sl = 0; sl < 8 && sale[sl] && sale[sl] != '$'; sl++) ;
    md5_avvia(&c); md5_dai(&c, chiave, kl); md5_dai(&c, "$1$", 3); md5_dai(&c, sale, sl);
    md5_avvia(&c1); md5_dai(&c1, chiave, kl); md5_dai(&c1, sale, sl); md5_dai(&c1, chiave, kl);
    md5_fine(&c1, f);
    for (n = kl; n > 0; n -= n > 16 ? 16 : n) md5_dai(&c, f, n > 16 ? 16 : n);
    memset(f, 0, sizeof f);
    /* ! a zero byte for a 1 bit, the key's FIRST byte for a 0 bit: the
     * original's mistake, every MD5-crypt since has to repeat it */
    for (n = kl; n; n >>= 1) md5_dai(&c, (n & 1) ? (const void *)f : (const void *)chiave, 1);
    md5_fine(&c, f);
    for (i = 0; i < 1000; i++) {
        md5_avvia(&c1);
        if (i & 1) md5_dai(&c1, chiave, kl); else md5_dai(&c1, f, 16);
        if (i % 3) md5_dai(&c1, sale, sl);
        if (i % 7) md5_dai(&c1, chiave, kl);
        if (i & 1) md5_dai(&c1, f, 16); else md5_dai(&c1, chiave, kl);
        md5_fine(&c1, f);
    }
    if (dim < 3 + sl + 1 + 22 + 1) { errno = ERANGE; return NULL; }
    o = out;
    memcpy(o, "$1$", 3); o += 3;
    memcpy(o, sale, sl); o += sl; *o++ = '$';
    o = b64_24(o, f[0], f[6], f[12], 4);
    o = b64_24(o, f[1], f[7], f[13], 4);
    o = b64_24(o, f[2], f[8], f[14], 4);
    o = b64_24(o, f[3], f[9], f[15], 4);
    o = b64_24(o, f[4], f[10], f[5], 4);
    o = b64_24(o, 0, 0, f[11], 2);
    *o = 0;
    memset(f, 0, sizeof f);
    return out;
}

/* ! THE SAME BYTES AS lib/exuser's impronta_di: a buffer of NOME_MAX (32) +
 * PASS_MAX (64) + 2, the salt up to two from the end, ':', the password up
 * to one from the end. A longer password is cut where login cuts it, or the
 * two would disagree on the same password. */
static char *crypt_exos(const char *chiave, const char *imp, char *out, size_t dim)
{
    const char *sale = imp + 6;
    char   misto[32 + 64 + 2], esa[65];
    size_t sl;
    int    i = 0, j;

    for (sl = 0; sale[sl] && sale[sl] != '$'; sl++) ;
    if (sl == 0 || sl > 64) return NULL;
    for (j = 0; (size_t)j < sl && i < (int)sizeof(misto) - 2; j++) misto[i++] = sale[j];
    misto[i++] = ':';
    for (j = 0; chiave[j] && i < (int)sizeof(misto) - 1; j++) misto[i++] = chiave[j];
    misto[i] = 0;
    sha256_esa(misto, (size_t)i, esa);
    memset(misto, 0, sizeof misto);
    if (dim < 6 + sl + 1 + 64 + 1) { errno = ERANGE; return NULL; }
    memcpy(out, "$exos$", 6);
    memcpy(out + 6, sale, sl);
    out[6 + sl] = '$';
    memcpy(out + 7 + sl, esa, 65);
    return out;
}

static char *crypt_in(const char *chiave, const char *imp, char *out, size_t dim)
{
    char *r = NULL;

    if (chiave && imp) {
        if (strncmp(imp, "$6$", 3) == 0)        r = crypt_sha(chiave, imp, out, dim, 64);
        else if (strncmp(imp, "$5$", 3) == 0)   r = crypt_sha(chiave, imp, out, dim, 32);
        else if (strncmp(imp, "$1$", 3) == 0)   r = crypt_md5(chiave, imp, out, dim);
        else if (strncmp(imp, "$exos$", 6) == 0) r = crypt_exos(chiave, imp, out, dim);
    }
    if (!r) {
        /* "*0", or "*1" when the setting itself was "*0": never equal to it */
        if (errno != ENOMEM && errno != ERANGE) errno = EINVAL;
        strcpy(out, imp && imp[0] == '*' && imp[1] == '0' ? "*1" : "*0");
    }
    return out;
}

char *crypt_r(const char *chiave, const char *imp, struct crypt_data *d)
{
    return crypt_in(chiave, imp, d->output, sizeof d->output);
}

char *crypt(const char *chiave, const char *imp)
{
    static char out[384];

    return crypt_in(chiave, imp, out, sizeof out);
}

/* ---------------------------------------------------------------------------
 * <shadow.h>
 * --------------------------------------------------------------------------- */
struct spwd {
    char *sp_namp;
    char *sp_pwdp;
    long  sp_lstchg, sp_min, sp_max, sp_warn, sp_inact, sp_expire;
    unsigned long sp_flag;
};

static long sp_campo(const char *s, const char *fine)
{
    return s == fine ? -1 : strtol(s, NULL, 10);
}

/* One line into sp, its strings in buf: EX-OS's "nome:sale:impronta" or
 * Linux's nine fields. 0 ok, -1 not a valid line, -ERANGE buf too small. */
static int sp_leggi(const char *riga, struct spwd *sp, char *buf, size_t dim)
{
    const char *c[9];
    size_t      l[9], n = strcspn(riga, "\n");
    int         k = 0, i;
    const char *p = riga, *fine = riga + n;

    while (k < 9) {
        const char *d = memchr(p, ':', (size_t)(fine - p));
        c[k] = p;
        l[k] = d ? (size_t)(d - p) : (size_t)(fine - p);
        k++;
        if (!d) break;
        p = d + 1;
    }
    if (riga[0] == '#' || l[0] == 0 || (k != 3 && k != 9)) return -1;
    sp->sp_namp = buf;
    if (k == 3) {
        size_t need = l[0] + 1 + 6 + l[1] + 1 + l[2] + 1;
        if (l[1] == 0 || l[2] == 0 || memchr(c[1], '$', l[1])) return -1;
        if (need > dim) return -ERANGE;
        memcpy(buf, c[0], l[0]); buf[l[0]] = 0;
        sp->sp_pwdp = buf + l[0] + 1;
        snprintf(sp->sp_pwdp, dim - l[0] - 1, "$exos$%.*s$%.*s", (int)l[1], c[1], (int)l[2], c[2]);
        sp->sp_lstchg = sp->sp_min = sp->sp_max = sp->sp_warn = sp->sp_inact = sp->sp_expire = -1;
        sp->sp_flag = ~0UL;
        return 0;
    }
    if (l[0] + 1 + l[1] + 1 > dim) return -ERANGE;
    memcpy(buf, c[0], l[0]); buf[l[0]] = 0;
    sp->sp_pwdp = buf + l[0] + 1;
    memcpy(sp->sp_pwdp, c[1], l[1]); sp->sp_pwdp[l[1]] = 0;
    for (i = 2; i < 8; i++) {
        long v = sp_campo(c[i], c[i] + l[i]);
        switch (i) {
        case 2: sp->sp_lstchg = v; break;
        case 3: sp->sp_min = v; break;
        case 4: sp->sp_max = v; break;
        case 5: sp->sp_warn = v; break;
        case 6: sp->sp_inact = v; break;
        case 7: sp->sp_expire = v; break;
        }
    }
    sp->sp_flag = l[8] ? strtoul(c[8], NULL, 10) : ~0UL;
    return 0;
}

int sgetspent_r(const char *riga, struct spwd *sp, char *buf, size_t dim, struct spwd **ris)
{
    int r = sp_leggi(riga, sp, buf, dim);

    *ris = r == 0 ? sp : NULL;
    return r == 0 ? 0 : r == -ERANGE ? ERANGE : EINVAL;
}

static struct spwd g_sp;
static char        g_sp_buf[512];

struct spwd *sgetspent(const char *riga)
{
    struct spwd *r;

    return sgetspent_r(riga, &g_sp, g_sp_buf, sizeof g_sp_buf, &r) == 0 ? r : NULL;
}

int fgetspent_r(FILE *f, struct spwd *sp, char *buf, size_t dim, struct spwd **ris)
{
    char riga[512];
    int  r;

    *ris = NULL;
    while (fgets(riga, sizeof riga, f)) {
        r = sp_leggi(riga, sp, buf, dim);
        if (r == -ERANGE) return ERANGE;
        if (r == 0) { *ris = sp; return 0; }
    }
    return ENOENT;
}

struct spwd *fgetspent(FILE *f)
{
    struct spwd *r;

    return fgetspent_r(f, &g_sp, g_sp_buf, sizeof g_sp_buf, &r) == 0 ? r : NULL;
}

static FILE *g_sp_file;

void setspent(void)
{
    if (g_sp_file) rewind(g_sp_file);
}

void endspent(void)
{
    if (g_sp_file) { fclose(g_sp_file); g_sp_file = NULL; }
}

int getspent_r(struct spwd *sp, char *buf, size_t dim, struct spwd **ris)
{
    *ris = NULL;
    if (!g_sp_file && !(g_sp_file = fopen(OMBRA_FILE, "r"))) return errno;
    return fgetspent_r(g_sp_file, sp, buf, dim, ris);
}

struct spwd *getspent(void)
{
    struct spwd *r;

    return getspent_r(&g_sp, g_sp_buf, sizeof g_sp_buf, &r) == 0 ? r : NULL;
}

/* ! A FILE OF ITS OWN, NOT getspent's: a lookup in the middle of a
 * getspent loop must not move the loop. 0 and *ris NULL = not there. */
int getspnam_r(const char *nome, struct spwd *sp, char *buf, size_t dim, struct spwd **ris)
{
    FILE *f;
    int   r;

    *ris = NULL;
    if (!nome || !*nome) return 0;
    if (!(f = fopen(OMBRA_FILE, "r"))) return errno == ENOENT ? 0 : errno;
    while ((r = fgetspent_r(f, sp, buf, dim, ris)) == 0)
        if (strcmp(sp->sp_namp, nome) == 0) break;
    fclose(f);
    if (r == ERANGE) return ERANGE;
    if (r != 0) *ris = NULL;
    return 0;
}

struct spwd *getspnam(const char *nome)
{
    struct spwd *r;
    int e = getspnam_r(nome, &g_sp, g_sp_buf, sizeof g_sp_buf, &r);

    if (e) errno = e;
    return r;
}

/* EX-OS's entries go back as EX-OS's lines, the rest as Linux's. */
int putspent(const struct spwd *sp, FILE *f)
{
    const char *p = sp->sp_pwdp ? sp->sp_pwdp : "";
    int r;

    if (strncmp(p, "$exos$", 6) == 0 && strchr(p + 6, '$')) {
        const char *d = strchr(p + 6, '$');
        r = fprintf(f, "%s:%.*s:%s\n", sp->sp_namp, (int)(d - p - 6), p + 6, d + 1);
    } else {
        char v[6][24];
        const long *c[6] = { &sp->sp_lstchg, &sp->sp_min, &sp->sp_max, &sp->sp_warn, &sp->sp_inact, &sp->sp_expire };
        int i;
        for (i = 0; i < 6; i++) {
            if (*c[i] < 0) v[i][0] = 0;
            else snprintf(v[i], sizeof v[i], "%ld", *c[i]);
        }
        r = fprintf(f, "%s:%s:%s:%s:%s:%s:%s:%s:", sp->sp_namp, p, v[0], v[1], v[2], v[3], v[4], v[5]);
        if (r >= 0) r = sp->sp_flag == ~0UL ? fprintf(f, "\n") : fprintf(f, "%lu\n", sp->sp_flag);
    }
    return r < 0 ? -1 : 0;
}

/* ---------------------------------------------------------------------------
 * getusershell: the shells a user may have, /boot/shells (Linux's
 * /etc/shells), one path per line, '#' comments. Without the file the list
 * is the shell every user gets (pw_shell above): /bin/sh.
 * --------------------------------------------------------------------------- */
static char **g_shell;
static int    g_shell_i;

static void shell_carica(void)
{
    FILE *f = fopen(SHELLS_FILE, "r");
    char  riga[256];
    int   n = 0, cap = 0;

    if (f) {
        while (fgets(riga, sizeof riga, f)) {
            char *s = riga + strspn(riga, " \t"), **nuovo;
            s[strcspn(s, " \t\r\n#")] = 0;
            if (*s != '/') continue;
            if (n + 2 > cap) {
                cap = cap ? cap * 2 : 8;
                if (!(nuovo = (char **)realloc(g_shell, (size_t)cap * sizeof *nuovo))) break;
                g_shell = nuovo;
            }
            if (!(g_shell[n] = strdup(s))) break;
            g_shell[++n] = NULL;
        }
        fclose(f);
    }
    if (n == 0) {
        free(g_shell);
        if ((g_shell = (char **)malloc(2 * sizeof *g_shell))) {
            g_shell[0] = strdup("/bin/sh");
            g_shell[1] = NULL;
        }
    }
    g_shell_i = 0;
}

void endusershell(void)
{
    int i;

    for (i = 0; g_shell && g_shell[i]; i++) free(g_shell[i]);
    free(g_shell);
    g_shell = NULL;
    g_shell_i = 0;
}

void setusershell(void)
{
    endusershell();
    shell_carica();
}

char *getusershell(void)
{
    if (!g_shell) shell_carica();
    return g_shell && g_shell[g_shell_i] ? g_shell[g_shell_i++] : NULL;
}
