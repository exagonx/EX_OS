/*
 * tools/prove/devcasoprova.c - /dev/zero, /dev/random, /dev/urandom (kernel
 * 0.382: LibreOffice's rtl_random_getBytes opens /dev/urandom by name)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * One line "DC OK n. ..." or "DC NO n. ..." per check, "DC FINE TUTTO" if
 * all went well. Run by tools/prova_devcaso.sh.
 */
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

static int g_male;

static void esito(int n, int ok, const char *cosa)
{
    printf("DC %s %d. %s", ok ? "OK" : "NO", n, cosa);
    if (!ok) { printf(" (errno %d)", errno); g_male = 1; }
    printf("\n");
    fflush(stdout);
}

int main(void)
{
    unsigned char a[10000], b[10000];
    struct stat st;
    int fd, i, zeri, uguali;
    ssize_t r;

    fd = open("/dev/urandom", O_RDONLY);
    esito(1, fd >= 0, "open /dev/urandom");
    memset(a, 0, sizeof(a));
    r = read(fd, a, sizeof(a));
    esito(2, r == (ssize_t)sizeof(a), "read di 10000 byte, tutti");
    r = read(fd, b, sizeof(b));
    for (i = 0, uguali = 0; i < (int)sizeof(a); i++) if (a[i] == b[i]) uguali++;
    for (i = 0, zeri = 0; i < (int)sizeof(a); i++) if (a[i] == 0) zeri++;
    /* about 39 of 10000 by chance; 200 would be a broken generator */
    esito(3, r == (ssize_t)sizeof(b) && uguali < 200 && zeri < 200, "due letture diverse, non zeri");
    esito(4, fstat(fd, &st) == 0 && S_ISCHR(st.st_mode), "fstat: dispositivo a caratteri");
    esito(5, write(fd, "seme in piu'", 12) == 12, "scrivere su /dev/urandom");
    close(fd);

    fd = open("/dev/random", O_RDONLY | O_NONBLOCK);
    esito(6, fd >= 0 && read(fd, a, 32) == 32, "/dev/random (O_NONBLOCK) da' 32 byte");
    close(fd);

    esito(7, stat("/dev/urandom", &st) == 0 && S_ISCHR(st.st_mode) &&
             stat("/dev/random", &st) == 0 && stat("/dev/zero", &st) == 0,
          "stat dei tre nomi");
    esito(8, access("/dev/urandom", R_OK) == 0, "access /dev/urandom");

    fd = open("/dev/zero", O_RDWR);
    memset(a, 0x55, sizeof(a));
    r = fd >= 0 ? read(fd, a, sizeof(a)) : -1;
    for (i = 0, zeri = 0; i < (int)sizeof(a); i++) if (a[i] == 0) zeri++;
    esito(9, r == (ssize_t)sizeof(a) && zeri == (int)sizeof(a), "/dev/zero da' zeri");
    esito(10, write(fd, a, 100) == 100, "/dev/zero prende cio' che si scrive");
    close(fd);

    fd = open("/dev/null", O_RDONLY);
    esito(11, fd >= 0 && read(fd, a, 10) == 0, "/dev/null resta la fine del file");
    close(fd);

    if (!g_male) printf("DC FINE TUTTO\n");
    return g_male;
}
