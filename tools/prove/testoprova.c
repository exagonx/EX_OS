/* =============================================================================
 * tools/prove/testoprova.c - characters, regex, fnmatch, dates and zones
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *     testoprova FOLDER     FOLDER/zi is the zoneinfo (tools/prova_testo.sh)
 *
 * Prints what the libc answers, one line a question; the same program runs on
 * Linux and the two outputs must be equal (listabug L7 L8 L10 L15 L17 L20).
 * ============================================================================= */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <locale.h>
#include <wchar.h>
#include <wctype.h>
#include <regex.h>
#include <fnmatch.h>
#include <glob.h>
#include <time.h>
#include <errno.h>
#include <unistd.h>
#include <sys/socket.h>

static unsigned int mescola(unsigned int h, unsigned int v) { return (h ^ v) * 16777619u + (v >> 7); }

static void caratteri(const char *come)
{
    static const unsigned int campioni[] = { 'a', 0xE8, 0xC8, 0xDF, 0x130, 0x3A9, 0x416, 0x5D0, 0x661, 0x3000, 0x20AC,
        0x4E2D, 0x1F600, 0x301, 0xAD, 0x200B, 0x378, 0xD800, 0x10FFFF, 0x2028, 0xA0 };
    unsigned int i, c, h = 2166136261u, w = 2166136261u, m = 2166136261u;

    for (i = 0; i < sizeof campioni / sizeof *campioni; i++) {
        c = campioni[i];
        printf("%s U+%04X %d%d%d%d%d%d%d%d%d%d su U+%04X giu U+%04X largo %d\n", come, c, !!iswalpha(c), !!iswdigit(c),
               !!iswalnum(c), !!iswupper(c), !!iswlower(c), !!iswpunct(c), !!iswspace(c), !!iswprint(c), !!iswgraph(c),
               !!iswcntrl(c), (unsigned)towupper(c), (unsigned)towlower(c), *come == 'C' ? 0 : wcwidth((wchar_t)c));      /* in C, EX-OS says it all the same */
    }
    /* every letter up to the Armenian ones: they do not change with Unicode's versions */
    for (c = 0; c < 0x530; c++) {
        if (c == 0x277 || c == 0x27C || c == 0x295) continue;       /* these three did, in Unicode 18 */
        h = mescola(h, !!iswalpha(c) | !!iswupper(c) << 1 | !!iswlower(c) << 2 | !!iswpunct(c) << 3 | !!iswprint(c) << 4 | !!iswspace(c) << 5);
        m = mescola(mescola(m, towupper(c)), towlower(c));
        if (*come != 'C') w = mescola(w, (unsigned)wcwidth((wchar_t)c));
    }
    printf("%s somme %08x %08x %08x\n", come, h, m, w);
}

static void regola(const char *e, int flag, const char *s, int come)
{
    regex_t    r;
    regmatch_t m[4];
    int        c = regcomp(&r, e, flag), i, x;

    printf("regex /%s/ %x: ", e, flag);
    if (c) { printf("non compila %d\n", c); return; }
    x = regexec(&r, s, 4, m, come);
    printf("[%s] gruppi %d esito %d", s, (int)r.re_nsub, x);
    for (i = 0; !x && i < 4; i++) printf(" %d-%d", (int)m[i].rm_so, (int)m[i].rm_eo);
    puts("");
    regfree(&r);
}

static void espressioni(void)
{
    static const char *const ere[][2] = {
        { "(a)\\1", "xaab" }, { "(a*)\\1b", "aaaab" }, { "a{,2}b", "aaab" }, { "\\bzz\\b", "fuzz zz" }, { "\\w+", "--ab_1--" },
        { "\\W+", "ab -- c" }, { "\\s\\S", "a b" }, { "\\<b", "ab b" }, { "a\\>", "ab a" }, { "^.$", "\xc3\xa8" }, { "^..$", "\xc3\xa8" },
        { "[\xc3\xa8\xc3\xb9]+", "ab\xc3\xa8\xc3\xb9z" }, { "[[:alpha:]]+", "1\xc3\xa8\xc3\x88z2" }, { "[^a]", "\xc3\xa8" },
        { "(a*)+$", "aaaaaaaaaaaaaaaaaaaaaaaab" }, { "(a|ab)(c|bcd)(d*)", "abcd" }, { "x*", "aaa" }, { "a{2,1}", "a" }, { "a{99999}", "a" },
        { "(", "a" }, { "[a", "a" }, { "[[:foo:]]", "a" }, { "\\", "a" }, { "(a)|b", "b" }, { "[]a]+", "b]a" }, { "[[.a.]-c]+", "xbz" },
        { "[^e]?(a|..)", "exaz" }, { "^(.*)-(.*)$", "a-b-c" }, { "(^|x)a", "ba xa" }, { "", "abc" }, { "a||b", "b" }
    };
    static const char *const bre[][2] = {
        { "\\(a*\\)\\1b", "aaaab" }, { "a\\{2\\}", "baa" }, { "a\\+", "baaa" }, { "a\\|b", "xb" }, { "*a", "x*a" }, { "\\(*a\\)", "*a" },
        { "^\\(.*\\)\n\\1$", "riga\nriga" }, { "a\\{1", "a" }, { "\\(", "a" }, { "x\\?y", "y" }
    };
    unsigned int i;

    for (i = 0; i < sizeof ere / sizeof *ere; i++) regola(ere[i][0], REG_EXTENDED, ere[i][1], 0);
    for (i = 0; i < sizeof bre / sizeof *bre; i++) regola(bre[i][0], 0, bre[i][1], 0);
    regola("\xc3\x88|\xc3\xa0", REG_EXTENDED | REG_ICASE, "x\xc3\xa8", 0);
    regola("^b.", REG_EXTENDED | REG_NEWLINE, "a\nbc\n", 0);
    regola("b.c", REG_EXTENDED | REG_NEWLINE, "b\nc", 0);
    regola("^a", REG_EXTENDED, "a", REG_NOTBOL);
    regola("a$", REG_EXTENDED, "a", REG_NOTEOL);
}

static void modelli(const char *cartella)
{
    static const struct { const char *p, *s; int f; } m[] = {
        { "[[:digit:]]*", "1a", 0 }, { "[[:upper:]]", "\xc3\x88", 0 }, { "?", "\xc3\xa8", 0 }, { "[\xc3\xa0-\xc3\xbc]", "\xc3\xa8", 0 },
        { "[[:foo:]]", "a", 0 }, { "a\\", "a\\", 0 }, { "a\\", "a\\", FNM_NOESCAPE }, { "\\*", "*", 0 }, { "\\*", "\\x", FNM_NOESCAPE },
        { "", "", 0 }, { "*", "", 0 }, { "", "a", 0 }, { "*/b", "a/x/b", 0 }, { "*/b", "a/x/b", FNM_PATHNAME }, { "*", ".a", FNM_PERIOD },
        { "a/*", "a/.b", FNM_PERIOD | FNM_PATHNAME }, { "[!a-c]", "d", 0 }, { "[a", "[a", 0 }, { "*A*", "xay", FNM_CASEFOLD },
        { "a*a*a*a*a*a*a*a*a*b", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", 0 }
    };
    char         p[300];
    glob_t       g;
    unsigned int i;

    for (i = 0; i < sizeof m / sizeof *m; i++) printf("fnmatch %s %s %d\n", m[i].p, m[i].s, !!fnmatch(m[i].p, m[i].s, m[i].f));
    snprintf(p, sizeof p, "%s/zi/Europe/[[:upper:]]o[[:lower:]]*[me]", cartella);
    i = (unsigned)glob(p, 0, 0, &g);
    printf("glob %u:", i);
    if (!i) for (i = 0; i < g.gl_pathc; i++) printf(" %s", strrchr(g.gl_pathv[i], '/') + 1);
    puts("");
}

static void ora(const char *tz, long long quando)
{
    time_t    t = (time_t)quando, u;
    struct tm a, b;
    char      s[200];

    if (!localtime_r(&t, &a)) { printf("TZ=%s %lld niente\n", tz, quando); return; }
    strftime(s, sizeof s, "%F %T %Z %z %s", &a);
    b = a; b.tm_wday = b.tm_yday = -1;
    u = mktime(&b);
    printf("TZ=%s %lld: %s torna %lld %d %d\n", tz, quando, s, (long long)u, b.tm_wday, b.tm_yday);
}

static void fusi(void)
{
    static const char *const zone[] = { "UTC0", "Europe/Rome", ":Europe/Rome", "America/New_York", "Asia/Kolkata", "Asia/Tehran",
        "Pacific/Apia", "Australia/Lord_Howe", "America/Sao_Paulo", "Europe/Dublin", "CET-1CEST,M3.5.0,M10.5.0/3",
        "EST5EDT4,M3.2.0/2,M11.1.0/2", "<+0330>-3:30", "NZST-12NZDT,M9.5.0,M4.1.0/3", "XXX3YYY,J60/0,J300/25" };
    static const long long quando[] = { -4000000000LL, -1500000000LL, 0, 315532800LL, 1325203200LL, 1774745999LL, 1774746000LL,
        1782000000LL, 1792889999LL, 1792890000LL, 1792893600LL, 2147483647LL, 2147483648LL, 4102444800LL, 253402300799LL };
    unsigned int i, j;
    struct tm    m;

    for (i = 0; i < sizeof zone / sizeof *zone; i++) {
        setenv("TZ", zone[i], 1);
        tzset();
        printf("tzset %s: %s %s %ld\n", zone[i], tzname[0], tzname[1], timezone);
        /* glibc has no summer before 1970 when TZ is a rule */
        for (j = strchr(zone[i], '/') && !strchr(zone[i], ',') ? 0 : 2; j < sizeof quando / sizeof *quando; j++) ora(zone[i], quando[j]);
    }
    setenv("TZ", "../../../../../etc/passwd", 1);       /* no zone in there: it must only not fall */
    { time_t t = 5; struct tm k; tzset(); printf("non un fuso: %d\n", localtime_r(&t, &k) != NULL); }
    setenv("TZ", "Europe/Rome", 1);             /* the hour that is there twice, and the one that is not */
    memset(&m, 0, sizeof m);
    m.tm_year = 126; m.tm_mon = 9; m.tm_mday = 25; m.tm_hour = 2; m.tm_min = 30;
    printf("ottobre 0: %lld\n", (long long)mktime(&m));
    m.tm_isdst = 1; printf("ottobre 1: %lld\n", (long long)mktime(&m));
    m.tm_mon = 2; m.tm_mday = 29; m.tm_hour = 2; m.tm_min = 30; m.tm_isdst = -1;
    printf("marzo: %lld %d\n", (long long)mktime(&m), m.tm_hour);
    m.tm_mon = 25; m.tm_mday = -40; m.tm_isdst = -1;
    printf("fuori misura: %lld\n", (long long)mktime(&m));
}

static void date(void)
{
    static const char *const forme[] = { "%a %A %b %B %h", "%c|%x|%X|%r|%R", "%C %d %D %e %F", "%g %G %V %u %w %U %W", "%H %I %j %k %l %m %M %S",
        "%n%t%%", "%p %P %s", "%y %Y %z %Z", "%-d %_m %05e %^a %#Z %12Y", "%Ey %Od", "%" };
    static const struct { const char *s, *f; } lette[] = {
        { "2026-12-23T13:05:07+0100", "%FT%T%z" }, { "2026-12-23 05:07:09 PM", "%Y-%m-%d %I:%M:%S %p" }, { "12:00:00 AM", "%r" },
        { "Wed, 23 Dec 2026 13:05:07 GMT", "%a, %d %b %Y %H:%M:%S GMT" }, { "2024 366", "%Y %j" }, { "2023 60", "%Y %j" },
        { "2026 51 3", "%Y %U %w" }, { "2026 51 3", "%Y %W %w" }, { "20 26", "%C %y" }, { "19", "%C" }, { "68 69", "%y %y" },
        { "1798027507", "%s" }, { "+05:30", "%z" }, { "Z", "%z" }, { "+0", "%z" }, { "13", "%I" }, { "2026-13-01", "%F" }, { "december", "%b" },
        { "Mercoledi", "%A" }, { "12/23/26", "%D" }, { "  7", "%e" }, { "100%", "%y%%" }, { "2024-02-29", "%F" } };
    static const int giorni[][3] = { { 2024, 12, 30 }, { 2027, 1, 1 }, { 2026, 12, 23 }, { 2021, 1, 3 }, { 2020, 12, 31 }, { 1187, 6, 5 } };
    unsigned int i, j;
    char         s[300];
    wchar_t      w[100];
    struct tm    m;

    for (i = 0; i < sizeof giorni / sizeof *giorni; i++) {
        memset(&m, 0, sizeof m);
        m.tm_year = giorni[i][0] - 1900; m.tm_mon = giorni[i][1] - 1; m.tm_mday = giorni[i][2]; m.tm_hour = i * 5; m.tm_min = 7; m.tm_sec = 9; m.tm_isdst = -1;
        mktime(&m);
        for (j = 0; j < sizeof forme / sizeof *forme; j++) { size_t n = strftime(s, sizeof s, forme[j], &m); printf("strftime %s = %d [%s]\n", forme[j], (int)n, s); }
    }
    printf("stretta %d\n", (int)strftime(s, 10, "%F", &m));
    printf("larga %d", (int)wcsftime(w, 100, L"\x00e8 %F \x20ac", &m)); printf(" %ls\n", w);
    printf("asctime %s", asctime(&m));
    for (i = 0; i < sizeof lette / sizeof *lette; i++) {
        char *f;

        memset(&m, 0, sizeof m);
        f = strptime(lette[i].s, lette[i].f, &m);
        printf("strptime %s %s: %d", lette[i].f, lette[i].s, f ? (int)(f - lette[i].s) : -1);
        if (f) printf(" %d-%d-%d %d:%d:%d w%d y%d %ld", m.tm_year, m.tm_mon, m.tm_mday, m.tm_hour, m.tm_min, m.tm_sec, m.tm_wday, m.tm_yday, (long)m.tm_gmtoff);
        puts("");
    }
}

static void prese(void)
{
    static const int casi[][3] = { { AF_UNIX, 99, 0 }, { AF_UNIX, 11, 0 }, { AF_INET, 99, 0 }, { AF_INET, 0, 0 }, { 200, SOCK_STREAM, 0 }, { 200, 77, 0 } };
    unsigned int i;
    int          p[2];

    for (i = 0; i < sizeof casi / sizeof *casi; i++) {
        int fd, e;

        errno = 0; fd = socket(casi[i][0], casi[i][1], casi[i][2]); e = errno;
        printf("socket %d %d %d: %d errno %d\n", casi[i][0], casi[i][1], casi[i][2], fd < 0 ? -1 : 0, fd < 0 ? e : 0);
        if (fd >= 0) close(fd);
    }
    errno = 0; i = (unsigned)socketpair(AF_UNIX, 99, 0, p);
    printf("socketpair 99: %d errno %d\n", (int)i, errno);
}

int main(int argc, char **argv)
{
    const char *cartella = argc > 1 ? argv[1] : ".";
    char        zi[300];
    time_t      t = 1782000000;
    struct tm   m;

    setvbuf(stdout, 0, _IOFBF, 65536);
    snprintf(zi, sizeof zi, "%s/zi", cartella);
    setenv("TZDIR", zi, 1);
    localtime_r(&t, &m);                        /* no TZ: the system's zone */
    printf("sistema: %02d:%02d %s\n", m.tm_hour, m.tm_min, m.tm_zone);
    caratteri("C");
    regola("^..$", REG_EXTENDED, "\xc3\xa8", 0);
    if (!setlocale(LC_ALL, "C.UTF-8")) { puts("niente C.UTF-8"); return 1; }
    caratteri("UTF-8");
    espressioni();
    modelli(cartella);
    fusi();
    date();
    prese();
    puts("FINE");
    return 0;
}
