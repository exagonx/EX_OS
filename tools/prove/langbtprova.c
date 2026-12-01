/* =============================================================================
 * tools/prove/langbtprova.c - nl_langinfo and backtrace in EX-OS (voce 144)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Run by tools/prova_langinfo.sh in QEMU. Prints LB OK / LB NO lines, and
 * "LB FINE TUTTO" when every check passed.
 *   1. CODESET is ISO-8859-1 and mbrtowc agrees (byte 0xE8 -> U+00E8)
 *   2. nl_langinfo_l through newlocale(LC_CTYPE_MASK, "C") says the same
 *   3. day, month, formats, radix of POSIX's C locale; unknown item -> ""
 *   4. backtrace from three nested calls: at least 4 frames, and the first
 *      three are inside quarta, terza, seconda (addresses within them)
 *   5. backtrace_symbols: one string per frame, the program's name in it
 *   6. backtrace_symbols_fd writes as many lines
 *   (1/12/2026, real UTF-8 in the libc, the user's choice)
 *   7. setlocale(LC_ALL, "C.UTF-8"): MB_CUR_MAX 4, CODESET UTF-8
 *   8. mbrtowc of 2, 3, 4 byte characters, one cut in two calls
 *   9. overlong, surrogate, above U+10FFFF, lone continuation: EILSEQ
 *  10. wcrtomb, wcstombs, mbstowcs there and back
 *  11. setlocale "" from LANG; it_IT.UTF-8 refused and nothing changed;
 *      LC_ALL with mixed categories gives the composite and takes it back
 *  12. newlocale and uselocale
 *  13. back to "C": MB_CUR_MAX 1, byte 0xE8 is U+00E8 again
 * Built with unwind tables, as C++ code (LibreOffice) always is.
 * ============================================================================= */
#include <execinfo.h>
#include <langinfo.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wchar.h>
#include <errno.h>

static int errori;
static void esito(int ok, const char *cosa)
{
    printf("LB %s %s\n", ok ? "OK" : "NO", cosa);
    if (!ok) errori++;
}

static void *frame[64];
static int nframe;
static void *inizio[3];

__attribute__((noinline)) static void quarta(void)
{
    nframe = backtrace(frame, 64);
    __asm__ volatile("" ::: "memory");
}
__attribute__((noinline)) static void terza(void) { quarta(); __asm__ volatile("" ::: "memory"); }
__attribute__((noinline)) static void seconda(void) { terza(); __asm__ volatile("" ::: "memory"); }

/* a return address inside the function: after its start, within 512 bytes
 * (these functions are a few instructions long) */
static int dentro(void *ip, void *f) { return (char *)ip > (char *)f && (char *)ip < (char *)f + 512; }

int main(int argc, char **argv)
{
    char buf[256];
    wchar_t w = 0;
    const char e8 = (char)0xE8;
    locale_t l;
    int i, ok;
    (void)argc;

    esito(strcmp(nl_langinfo(CODESET), "ISO-8859-1") == 0 &&
          mbrtowc(&w, &e8, 1, NULL) == 1 && w == 0xE8, "1. CODESET ISO-8859-1, 0xE8 -> U+00E8");
    l = newlocale(LC_CTYPE_MASK, "C", (locale_t)0);
    esito(l && strcmp(nl_langinfo_l(CODESET, l), "ISO-8859-1") == 0, "2. nl_langinfo_l con newlocale");
    if (l) freelocale(l);
    esito(strcmp(nl_langinfo(DAY_1), "Sunday") == 0 && strcmp(nl_langinfo(ABMON_12), "Dec") == 0 &&
          strcmp(nl_langinfo(D_T_FMT), "%a %b %e %H:%M:%S %Y") == 0 &&
          strcmp(nl_langinfo(RADIXCHAR), ".") == 0 && nl_langinfo(THOUSEP)[0] == 0 &&
          nl_langinfo(123456)[0] == 0, "3. giorni, mesi, formati, virgola della locale C");

    inizio[0] = (void *)quarta; inizio[1] = (void *)terza; inizio[2] = (void *)seconda;
    seconda();
    ok = nframe >= 4;
    for (i = 0; ok && i < 3; i++) ok = dentro(frame[i], inizio[i]);
    snprintf(buf, sizeof buf, "4. backtrace: %d frame, i primi in quarta, terza, seconda", nframe);
    for (i = 0; i < nframe && i < 6; i++) printf("    frame %d %p\n", i, frame[i]);
    esito(ok, buf);

    if (nframe > 0) {
        char **s = backtrace_symbols(frame, nframe);
        ok = s != NULL;
        for (i = 0; ok && i < nframe; i++) ok = s[i] && strstr(s[i], "langbtprova") != NULL;
        if (s) { for (i = 0; i < nframe && i < 4; i++) printf("    %s\n", s[i]); free(s); }
        esito(ok, "5. backtrace_symbols: il nome del programma in ogni riga");
        printf("LB-FD-INIZIO\n"); fflush(stdout);
        backtrace_symbols_fd(frame, nframe, 1);
        printf("LB-FD-FINE %d\n", nframe);
    }
    {
        mbstate_t st;
        char b[16];
        wchar_t ws[16];
        const char *e;
        size_t r1, r2;
        locale_t lu;

        e = setlocale(LC_ALL, "C.UTF-8");
        esito(e && strcmp(e, "C.UTF-8") == 0 && MB_CUR_MAX == 4 &&
              strcmp(nl_langinfo(CODESET), "UTF-8") == 0, "7. C.UTF-8: MB_CUR_MAX 4, CODESET UTF-8");

        memset(&st, 0, sizeof st);
        ok = mbrtowc(&w, "\xC3\xA8", 2, &st) == 2 && w == 0xE8;
        ok = ok && mbrtowc(&w, "\xE2\x82\xAC", 3, &st) == 3 && w == 0x20AC;
        ok = ok && mbrtowc(&w, "\xF0\x9F\x98\x80", 4, &st) == 4 && w == 0x1F600;
        r1 = mbrtowc(&w, "\xE2\x82", 2, &st);
        ok = ok && r1 == (size_t)-2 && !mbsinit(&st);   /* half a euro waits */
        r2 = mbrtowc(&w, "\xAC", 1, &st);
        ok = ok && r2 == 1 && w == 0x20AC && mbsinit(&st);
        esito(ok, "8. mbrtowc: e grave, euro, faccina, un euro in due pezzi");

        ok = 1;
        {
            static const char *const male[] = { "\xC0\xAF", "\xED\xA0\x80", "\xF4\x90\x80\x80", "\x80", "\xF8\x88\x80\x80\x80" };
            for (i = 0; i < 5; i++) {
                memset(&st, 0, sizeof st);
                errno = 0;
                if (mbrtowc(&w, male[i], strlen(male[i]), &st) != (size_t)-1 || errno != EILSEQ) {
                    printf("    sequenza %d accettata\n", i);
                    ok = 0;
                }
            }
        }
        esito(ok && mbstowcs(NULL, "perch\xC3", 0) == (size_t)-1, "9. overlong, surrogato, oltre U+10FFFF, continuazione sola: EILSEQ");

        memset(&st, 0, sizeof st);
        ok = wcrtomb(b, 0x20AC, &st) == 3 && memcmp(b, "\xE2\x82\xAC", 3) == 0;
        ok = ok && wcrtomb(b, 0xD800, &st) == (size_t)-1;
        ok = ok && wcstombs(b, L"perch\xE9", sizeof b) == 7 && strcmp(b, "perch\xC3\xA9") == 0;
        ok = ok && mbstowcs(ws, b, 16) == 6 && ws[5] == 0xE9 && ws[6] == 0;
        ok = ok && wcstombs(NULL, L"\x20AC\x1F600", 0) == 7;
        esito(ok, "10. wcrtomb, wcstombs, mbstowcs andata e ritorno");

        setenv("LANG", "C.UTF-8", 1);
        unsetenv("LC_ALL"); unsetenv("LC_CTYPE");
        setlocale(LC_ALL, "C");
        e = setlocale(LC_ALL, "");
        ok = e && strcmp(e, "C.UTF-8") == 0 && MB_CUR_MAX == 4;
        ok = ok && setlocale(LC_ALL, "it_IT.UTF-8") == NULL && MB_CUR_MAX == 4;
        setlocale(LC_NUMERIC, "C");
        e = setlocale(LC_ALL, NULL);
        {
            char salvato[200];
            snprintf(salvato, sizeof salvato, "%s", e ? e : "");
            printf("    composto: %s\n", salvato);
            ok = ok && strstr(salvato, "LC_CTYPE=C.UTF-8") && strstr(salvato, "LC_NUMERIC=C;");
            setlocale(LC_ALL, "C");
            e = setlocale(LC_ALL, salvato);
            ok = ok && e && strcmp(e, salvato) == 0 && MB_CUR_MAX == 4;
        }
        esito(ok, "11. setlocale da LANG, it_IT rifiutata, la forma composta");

        setlocale(LC_ALL, "C");
        lu = newlocale(LC_CTYPE_MASK, "C.UTF-8", (locale_t)0);
        ok = lu && strcmp(nl_langinfo_l(CODESET, lu), "UTF-8") == 0 && MB_CUR_MAX == 1;
        if (lu) {
            locale_t prima = uselocale(lu);
            ok = ok && MB_CUR_MAX == 4 && mbrtowc(&w, "\xC3\xA8", 2, NULL) == 2 && w == 0xE8;
            uselocale(prima);
            ok = ok && MB_CUR_MAX == 1;
            freelocale(lu);
        }
        esito(ok, "12. newlocale e uselocale");

        e = setlocale(LC_ALL, NULL);
        esito(e && strcmp(e, "C") == 0 && MB_CUR_MAX == 1 && mbrtowc(&w, &e8, 1, NULL) == 1 && w == 0xE8 &&
              strcmp(nl_langinfo(CODESET), "ISO-8859-1") == 0, "13. di nuovo C: un byte, un carattere");
    }
    if (!errori) printf("LB FINE TUTTO (%s)\n", argv[0]);
    return errori != 0;
}
