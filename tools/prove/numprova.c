/* numprova.c DIR - numbers, scanf, stdio and the rest of listabug.txt's L
 * items. It judges nothing: tools/prova_numeri.sh runs it on Linux and inside
 * EX-OS, and the two outputs must be the same, byte for byte. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <errno.h>
#include <math.h>
#include <locale.h>
#include <wchar.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <arpa/inet.h>

static uint64_t S = 88172645463325252ull;
static uint32_t caso(void) { S ^= S << 13; S ^= S >> 7; S ^= S << 17; return (uint32_t)(S >> 9); }
static uint32_t h;
static void somma(const void *p, size_t n) { const unsigned char *c = p; while (n--) h = (h ^ *c++) * 16777619u; }
static volatile int scattati;
static void sveglia(int s) { (void)s; scattati++; }
static const char *perche(void) { return errno == 0 ? "0" : errno == ERANGE ? "ERANGE" : errno == EINVAL ? "EINVAL"
                               : errno == ENOMEM ? "ENOMEM" : errno == EBADF ? "EBADF" : "?"; }

int main(int argc, char **argv)
{
    static char b[20000], c[20000];
    const char *dir = argc > 1 ? argv[1] : "/tmp";
    int i, k, n, p[2], st;
    char *f;
    FILE *g;

    if (argc > 1 && strcmp(argv[1], "--figlio") == 0) {
        printf("figlio %s %d\n", getenv("LISTA") ? getenv("LISTA") : "-", argc);
        return 7;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);

    /* text and back, by the thousand: one hash a line */
    for (k = 0; k < 20; k++) {
        h = 2166136261u;
        for (i = 0; i < 400; i++) {
            union { double d; uint64_t u; } x, y;
            char fm[20];
            float s;

            x.u = ((uint64_t)caso() << 33) ^ ((uint64_t)caso() << 11) ^ caso();
            if (k % 4 == 0) x.d = (double)(int)(caso() % 2000001 - 1000000) / (1 << caso() % 12);
            if (k % 4 == 1) x.u = (x.u & 0x800FFFFFFFFFFFFFull) | (uint64_t)(1023 - 30 + caso() % 90) << 52;
            if (x.d != x.d) x.d = 1;
            sprintf(fm, "%%.%d%c", (int)(caso() % 30), "fega"[caso() % 4]);
            n = snprintf(b, sizeof b, fm, x.d); somma(b, (size_t)n);
            y.d = strtod(b, NULL); somma(&y, 8);
            s = strtof(b, NULL); somma(&s, 4);
            snprintf(b, sizeof b, "%.17g", x.d); y.d = strtod(b, NULL);
            if (y.u != x.u) printf("%s torna diverso\n", b);
        }
        printf("numeri %d: %08x\n", k, (unsigned)h);
    }
    printf("%.20f %.30e %.25g %g %e %.0f %.0f %f %g\n", 0.1, 1e23, 1e300, 15000.75, -5916.0625, 0.5, 1.5, -0.0, -0.0);
    printf("%a %A %.3a %La %Lf %.0Le %010.2f %-10.1f| %+g % g %#g\n", 1.0, 0.1, 3.999999, 1.0L, 1e30L, 9.5e4000L, -3.14159, 2.25, 1.0, 2.0, 3.0);
    printf("%f %F %5f %-6f| %05f\n", INFINITY, -INFINITY, NAN, INFINITY, INFINITY);
    n = snprintf(b, sizeof b, "%.1200f", 1.0 / 3); h = 2166136261u; somma(b, strlen(b)); printf("lungo %d %08x\n", n, (unsigned)h);
    { static const char *T[] = { "1.7976931348623157e308", "1.8e308", "4.9e-324", "1e-400", "inf", "-Infinity", "nan(x)", "0x1.8p3",
          "0x", "0x.8p1x", ".", "e1", "1e", "1e+5z", " +7.5 ", "9007199254740993", "", "1..2" };
      for (i = 0; i < (int)(sizeof T / sizeof *T); i++) {
          double d; long double l;
          errno = 0; d = strtod(T[i], &f); printf("[%s] %a %d %s", T[i], d, (int)(f - T[i]), perche());
          errno = 0; l = strtold(T[i], &f); printf(" %La %s\n", l, perche()); } }

    { static const char *T[] = { "9223372036854775807", "9223372036854775808", "-9223372036854775809", "18446744073709551616", "-1", "0x1G",
          "0x", "077", "z", "+12", "\t\n 5", "99999999999999999999999" };
      static const int B[] = { 10, 0, 16, 36, 1, 37 };
      for (i = 0; i < 12; i++) for (k = 0; k < 6; k++) {
          long long a; unsigned long long u;
          f = (char *)T[i]; errno = 0; a = strtoll(T[i], &f, B[k]); printf("%lld %d %s ", a, B[k] == 1 || B[k] == 37 ? 0 : (int)(f - T[i]), perche());
          errno = 0; u = strtoull(T[i], NULL, B[k]); printf("%llu %s%s", u, perche(), k == 5 ? "\n" : "; "); }
      errno = 0; printf("strtol %d", strtol("99999999999999999999", NULL, 10) == __LONG_MAX__); printf(" %s", perche());
      errno = 0; printf(" %d", strtoul("99999999999999999999", NULL, 10) == 2ul * __LONG_MAX__ + 1); printf(" %s", perche());
      errno = 0; printf(" %d", strtol("-99999999999999999999", NULL, 10) == -__LONG_MAX__ - 1); printf(" %s\n", perche());
      printf("atoi %d %d %d\n", atoi("+7"), atoi("\t\n-8x"), atoi("x")); }

    printf("%hhd %hd %hhx %hx %hhu %hu %#ho\n", 300, 70000, 0x1234, 0x12345, 511, 65537, 65544);
    setlocale(LC_ALL, "C.UTF-8");
    printf("%ls|%6ls|%-6ls|%.3ls|%lc|%5s\n", L"citt\u00e0", L"\u00e8", L"ab", L"\u65e5\u672c", (wint_t)L'\u00e8', "x");
    n = -1; printf("ab%ncd\n", &n); printf("%d\n", n);
    { wchar_t w[50]; n = swprintf(w, 50, L"\u00e8 %6s|%ls|%.2f", "\u00e0b", L"\u65e5", 2.5); printf("%d %ls\n", n, n < 0 ? L"-" : w);
      printf("%d\n", swprintf(w, 3, L"%d", 12345)); }

    { char a[20] = "", z[20] = ""; int x = -5, y = -5; long double l = 0; double d = 0; float s = 0;
      printf("%d", sscanf("nome=va lore,3", "%[^=]=%[^,],%d", a, z, &x)); printf(" [%s][%s] %d\n", a, z, x);
      printf("%d %d %d", sscanf("4", "%*d%d", &x), sscanf("", "%n%d", &y, &x), sscanf("x", "%d", &x)); printf(" %d\n", y);
      printf("%d", sscanf("abc", "%5c", a)); printf(" %.3s\n", a);
      printf("%d", sscanf("1.5 0x1.8p1 inf", "%f%lf%Lf", &s, &d, &l)); printf(" %g %g %Lg\n", s, d, l);
      printf("%d %d %d\n", sscanf("E5", "%lf", &d), sscanf("-b", "%lf", &d), sscanf(".x", "%lf", &d));
      printf("%d", sscanf("99999999999 12]3", "%d %[]0-9]", &x, a)); printf(" [%s]\n", a); }

    /* streams: a file longer than the window, a pipe, "a+" */
    snprintf(c, sizeof c, "%s/numprova.txt", dir); unlink(c);
    g = fopen(c, "w"); for (i = 0; i < 3000; i++) fputc('a' + i % 26, g); fputs(" 42 fine\n", g); fclose(g);
    g = fopen(c, "r"); n = fscanf(g, "%s %d", b, &k); printf("fscanf %d %d %d", n, (int)strlen(b), k);
    n = fgetc(g); printf(" %c", fgetc(g)); errno = 0; n = fputc('x', g); printf(" %d %s\n", n, perche()); fclose(g);
    g = fopen(c, "a+"); printf("a+ %c", fgetc(g)); fputs("coda", g); printf(" %ld", ftell(g)); fseek(g, -4, SEEK_END);
    printf(" %s\n", fgets(b, 99, g)); fclose(g);
    pipe(p); write(p[1], "42 -17;xyz\n", 11); close(p[1]); g = fdopen(p[0], "r"); i = k = 0;
    n = fscanf(g, "%d", &i); n += fscanf(g, "%d;", &k); n += fscanf(g, "%[xy]", b); printf("pipe %d %d %d %s %c\n", n, i, k, b, fgetc(g)); fclose(g);
    unlink(c);

    { struct timespec t = { -1, 0 }; struct timeval v = { -1, 0 };
      errno = 0; n = nanosleep(&t, NULL); printf("nanosleep %d %s", n, perche()); errno = 0; n = select(0, NULL, NULL, NULL, &v); printf(" select %d %s\n", n, perche()); }
    { volatile size_t tanto = (size_t)-4096; void *q;
      errno = 0; q = malloc(tanto); printf("malloc %d %s", q != NULL, perche()); errno = 0; q = calloc(tanto, 16); printf(" calloc %d %s", q != NULL, perche());
      errno = 0; q = realloc(NULL, tanto); printf(" realloc %d %s", q != NULL, perche());
      q = malloc(100); memset(q, 5, 100); errno = 0; f = realloc(q, (size_t)-1); printf(" piena %d %s", f != NULL, perche());
      /* every size near a power of two: refused or whole, and the heap still stands */
      for (i = 28; i < (int)sizeof(size_t) * 8; i++) for (k = -1; k < 2; k++) {
          size_t t = ((size_t)1 << i) + (size_t)(long)(k * 5000); char *z = malloc(t);
          if (z) { z[0] = 1; z[t / 2] = 2; z[t - 1] = 3; if (z[0] != 1 || z[t - 1] != 3) printf(" ROTTA %d", i); free(z); } }
      for (i = 0; i < 100; i++) { char *z = malloc((size_t)(i * 997 + 1)); memset(z, i, (size_t)(i * 997 + 1)); free(z); }
      printf(" regge %d\n", ((char *)q)[99]); free(q); }
    { static const char *T[] = { "127.1", "1", "0x7f.1", "010.0.0.1", "1.2.3.4 x", "1.2.3.4x", "256.1", "1.2.3.", "1.2.3.4.5", "4294967296", "" };
      for (i = 0; i < 11; i++) { struct in_addr a; a.s_addr = 0; n = inet_aton(T[i], &a); printf("%d:%s ", n != 0, n ? inet_ntoa(a) : "-"); }
      printf("%08x\n", (unsigned)ntohl(inet_addr("10.1"))); }
    { char *amb[] = { "LISTA=si", NULL }; fflush(stdout);
      if (fork() == 0) { execle(argv[0], "numprova", "--figlio", (char *)NULL, amb); _exit(99); }
      wait(&st); printf("execle %d\n", WEXITSTATUS(st)); }
    signal(SIGALRM, sveglia); ualarm(50000, 50000); while (scattati < 3) pause(); printf("ualarm %d\n", ualarm(0, 0) <= 50000);
    printf("FINE\n");
    return 0;
}
