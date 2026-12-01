/* tools/prove/ucharprova.c - <uchar.h>, <err.h>, ftime, fchmodat on EX-OS
 * (tools/prova_uchar.sh). One line per check: "UC OK n. ..." or "UC NO n. ...".
 *     ucharprova            the checks
 *     ucharprova errx       errx(3, ...): the shell sees exit code 3
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <uchar.h>
#include <err.h>
#include <sys/timeb.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <locale.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>

static int sbagli;
static void esito(int n, int ok, const char *cosa)
{
    printf("UC %s %d. %s\n", ok ? "OK" : "NO", n, cosa);
    if (!ok) sbagli++;
}

int main(int argc, char **argv)
{
    mbstate_t st;
    char16_t  c16, c16b;
    char32_t  c32;
    char      b[8];
    size_t    r, r1, r2, r3, r4;
    const char *faccina = "\xF0\x9F\x98\x80";        /* U+1F600 */

    if (argc > 1 && strcmp(argv[1], "errx") == 0) errx(3, "fine con %s", "errx");
    if (!setlocale(LC_ALL, "C.UTF-8")) { printf("UC NO 0. setlocale\n"); return 1; }

    memset(&st, 0, sizeof st);
    r = mbrtoc32(&c32, "\xE2\x82\xAC", 3, &st);
    esito(1, r == 3 && c32 == 0x20AC, "mbrtoc32 dell'euro: 3 byte, U+20AC");

    memset(&st, 0, sizeof st);
    r1 = mbrtoc16(&c16, faccina, 4, &st);
    r2 = mbrtoc16(&c16b, faccina + 4, 0, &st);
    esito(2, r1 == 4 && c16 == 0xD83D && r2 == (size_t)-3 && c16b == 0xDE00,
          "mbrtoc16 di U+1F600: D83D, poi (size_t)-3 con DE00");

    memset(&st, 0, sizeof st);
    r1 = mbrtoc16(&c16, faccina, 1, &st);
    r2 = mbrtoc16(&c16, faccina + 1, 1, &st);
    r3 = mbrtoc16(&c16, faccina + 2, 1, &st);
    r4 = mbrtoc16(&c16, faccina + 3, 1, &st);
    r = mbrtoc16(&c16b, "", 0, &st);
    esito(3, r1 == (size_t)-2 && r2 == (size_t)-2 && r3 == (size_t)-2 && r4 == 1 &&
          c16 == 0xD83D && r == (size_t)-3 && c16b == 0xDE00,
          "mbrtoc16 un byte alla volta: -2 -2 -2, 1 con D83D, -3 con DE00");

    memset(&st, 0, sizeof st);
    r1 = c16rtomb(b, 0xD83D, &st);
    r2 = c16rtomb(b, 0xDE00, &st);
    esito(4, r1 == 0 && r2 == 4 && memcmp(b, faccina, 4) == 0,
          "c16rtomb D83D DE00: 0 byte, poi i 4 di U+1F600");

    memset(&st, 0, sizeof st);
    r = c32rtomb(b, 0x20AC, &st);
    esito(5, r == 3 && memcmp(b, "\xE2\x82\xAC", 3) == 0, "c32rtomb dell'euro: 3 byte");

    memset(&st, 0, sizeof st);
    errno = 0;
    r = c16rtomb(b, 0xDC00, &st);
    esito(6, r == (size_t)-1 && errno == EILSEQ, "c16rtomb di un DC00 da solo: EILSEQ");

    memset(&st, 0, sizeof st);
    r = mbrtoc16(&c16, "A", 1, &st);
    esito(7, r == 1 && c16 == 'A', "mbrtoc16 di una A");

    {
        struct timeb tb;
        time_t       ora = time(NULL);
        int          f = ftime(&tb);
        esito(8, f == 0 && tb.millitm < 1000 && tb.time >= ora && tb.time <= ora + 2,
              "ftime: i secondi di time(), millitm sotto 1000");
    }

    {
        struct stat s;
        int fd = open("/disk/permessi", O_CREAT | O_WRONLY | O_TRUNC, 0644);
        int a, z;
        if (fd >= 0) close(fd);
        a = fchmodat(AT_FDCWD, "/disk/permessi", 0600, 0);
        z = stat("/disk/permessi", &s);
        esito(9, fd >= 0 && a == 0 && z == 0 && (s.st_mode & 0777) == 0600,
              "fchmodat(AT_FDCWD) mette 0600");
        errno = 0;
        a = fchmodat(5, "relativo", 0600, 0);
        esito(10, a == -1 && errno == ENOSYS, "fchmodat su un descrittore di directory: ENOSYS");
    }

    fflush(stdout);
    errno = ENOENT;
    warn("prova %d", 11);
    warnx("solo %s", "testo");
    fflush(stderr);
    printf("UC FINE %s\n", sbagli ? "CON ERRORI" : "TUTTO");
    return sbagli != 0;
}
