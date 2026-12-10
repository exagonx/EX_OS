/* tools/prove/syscallprova.c - syscall() with Linux's numbers (D45).
 * Prints "SC BENE/MALE what" and "SC FINE TUTTO". Passes on Linux too (the
 * reference: the same names, glibc's numbers).
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <sys/syscall.h>

#define FUTEX_WAIT          0
#define FUTEX_WAKE          1
#define FUTEX_WAKE_OP       5
#define FUTEX_WAIT_BITSET   9
#define FUTEX_PRIVATE       128

static int male;
static volatile int parola, parola2, svegliato;

static void controlla(const char *cosa, int ok, long v)
{
    printf("SC %s %s (%ld)\n", ok ? "BENE" : "MALE", cosa, v);
    if (!ok) male++;
}

static long ms_da(const struct timespec *a)
{
    struct timespec b;

    clock_gettime(CLOCK_MONOTONIC, &b);
    return (b.tv_sec - a->tv_sec) * 1000L + (b.tv_nsec - a->tv_nsec) / 1000000L;
}

static void *dormiente(void *x)
{
    (void)x;
    while (parola == 0)
        syscall(SYS_futex, &parola, FUTEX_WAIT | FUTEX_PRIVATE, 0, NULL, NULL, 0);
    svegliato = 1;
    return NULL;
}

static void *dormiente2(void *x)
{
    (void)x;
    while (parola2 == 0)
        syscall(SYS_futex, &parola2, FUTEX_WAIT | FUTEX_PRIVATE, 0, NULL, NULL, 0);
    svegliato++;
    return NULL;
}

int main(void)
{
    long r;
    int  i;

    r = syscall(SYS_gettid);
    controlla("SYS_gettid nel filo principale = getpid", r == getpid(), r);
    r = syscall(SYS_getpid);
    controlla("SYS_getpid", r == getpid(), r);

    {   /* FUTEX: EAGAIN, timeout, wake from another thread */
        struct timespec t0, tt = { 0, 200 * 1000000L };
        pthread_t f;

        parola = 5;
        errno = 0;
        r = syscall(SYS_futex, &parola, FUTEX_WAIT | FUTEX_PRIVATE, 4, NULL, NULL, 0);
        controlla("futex WAIT con un valore diverso: EAGAIN", r == -1 && errno == EAGAIN, errno);
        clock_gettime(CLOCK_MONOTONIC, &t0);
        errno = 0;
        r = syscall(SYS_futex, &parola, FUTEX_WAIT | FUTEX_PRIVATE, 5, &tt, NULL, 0);
        controlla("futex WAIT 200 ms: ETIMEDOUT", r == -1 && errno == ETIMEDOUT, errno);
        controlla("futex WAIT 200 ms: fra 180 e 1000 ms", ms_da(&t0) >= 180 && ms_da(&t0) < 1000, ms_da(&t0));
        {   /* WAIT_BITSET: absolute MONOTONIC deadline, 150 ms ahead */
            struct timespec fine;

            clock_gettime(CLOCK_MONOTONIC, &fine);
            fine.tv_nsec += 150 * 1000000L;
            if (fine.tv_nsec >= 1000000000L) { fine.tv_sec++; fine.tv_nsec -= 1000000000L; }
            clock_gettime(CLOCK_MONOTONIC, &t0);
            errno = 0;
            r = syscall(SYS_futex, &parola, FUTEX_WAIT_BITSET | FUTEX_PRIVATE, 5, &fine, NULL, -1);
            controlla("futex WAIT_BITSET assoluto: ETIMEDOUT dopo ~150 ms",
                      r == -1 && errno == ETIMEDOUT && ms_da(&t0) >= 130 && ms_da(&t0) < 1000, ms_da(&t0));
        }
        parola = 0; svegliato = 0;
        pthread_create(&f, NULL, dormiente, NULL);
        usleep(200000);
        controlla("il filo dorme sul futex", svegliato == 0, svegliato);
        parola = 1;
        r = 0;
        for (i = 0; i < 50 && r == 0; i++) { r = syscall(SYS_futex, &parola, FUTEX_WAKE | FUTEX_PRIVATE, 1, NULL, NULL, 0); if (!r) usleep(10000); }
        pthread_join(f, NULL);
        controlla("futex WAKE ne sveglia 1, e il filo finisce", r == 1 && svegliato == 1, r);
        {   /* WAKE_OP: parola2 += 1, wake parola2's sleeper if it was 0 */
            pthread_t g;

            parola2 = 0; svegliato = 0;
            pthread_create(&g, NULL, dormiente2, NULL);
            usleep(200000);
            /* op ADD 1, cmp EQ 0: (1<<28)|(0<<24)|(1<<12)|0 */
            r = syscall(SYS_futex, &parola, FUTEX_WAKE_OP | FUTEX_PRIVATE, 0, (void *)1L, &parola2, (1 << 28) | (1 << 12));
            pthread_join(g, NULL);
            controlla("futex WAKE_OP: parola2 = 1 e il suo filo sveglio", parola2 == 1 && svegliato == 1, r);
        }
    }
    {
        unsigned char b[64];
        int nz = 0;

        memset(b, 0, sizeof b);
        r = syscall(SYS_getrandom, b, sizeof b, 0);
        for (i = 0; i < 64; i++) nz += b[i] != 0;
        controlla("getrandom 64 byte", r == 64 && nz > 40, r);
    }
    {
        int fd = (int)syscall(SYS_memfd_create, "prova", 0);
        struct stat st;

        r = fd >= 0 ? syscall(SYS_write, fd, "ciao mondo", 10) : -1;
        controlla("memfd_create e write", fd >= 0 && r == 10, r);
#if defined(SYS_fstat)
        r = syscall(SYS_fstat, fd, &st);
#else
        r = syscall(SYS_fstat64, fd, &st);
#endif
        controlla("fstat dice 10 byte", r == 0 && st.st_size == 10, (long)st.st_size);
        {   /* as a file: lseek, read, pread, a write past the end, and a mapping */
            char b[16] = "";
            char *m;

            r = lseek(fd, 0, SEEK_SET);
            r = r == 0 ? read(fd, b, sizeof b) : -1;
            controlla("memfd: lseek 0 e read rende i 10 byte", r == 10 && memcmp(b, "ciao mondo", 10) == 0, r);
            r = read(fd, b, sizeof b);
            controlla("memfd: read alla fine rende 0", r == 0, r);
            memset(b, 0, sizeof b);
            r = pread(fd, b, 5, 5);
            controlla("memfd: pread 5 da 5 = mondo", r == 5 && memcmp(b, "mondo", 5) == 0, r);
            r = pwrite(fd, "XY", 2, 8190);
            controlla("memfd: pwrite oltre la fine lo allunga a 8192", r == 2 && lseek(fd, 0, SEEK_END) == 8192, (long)lseek(fd, 0, SEEK_END));
            m = mmap(NULL, 8192, PROT_READ, MAP_SHARED, fd, 0);
            controlla("memfd: la mappa vede quello che write ha scritto",
                      m != MAP_FAILED && memcmp(m, "ciao mondo", 10) == 0 && m[8190] == 'X' && m[8191] == 'Y' && m[100] == 0, 0);
            if (m != MAP_FAILED) munmap(m, 8192);
        }
        close(fd);
    }
    {
        char b[16] = "";
        int fd = (int)syscall(SYS_openat, AT_FDCWD, "/proc/self/stat", O_RDONLY, 0);

        r = fd >= 0 ? syscall(SYS_read, fd, b, 5) : -1;
        controlla("openat e read di /proc/self/stat", r == 5 && b[0] >= '1' && b[0] <= '9', r);
        syscall(SYS_close, fd);
    }
    {
        struct timespec t;

        r = syscall(SYS_clock_gettime, CLOCK_MONOTONIC, &t);
        controlla("clock_gettime", r == 0 && (t.tv_sec > 0 || t.tv_nsec > 0), (long)t.tv_sec);
    }
    {
        unsigned char m[128];

        memset(m, 0, sizeof m);
        r = syscall(SYS_sched_getaffinity, 0, sizeof m, m);
        controlla("sched_getaffinity: i byte scritti, multiplo di long, e la CPU 0", r > 0 && r % (long)sizeof(long) == 0 && (m[0] & 1), r);
    }
    r = syscall(SYS_getpriority, 0, 0);
    controlla("getpriority grezza: 20 - nice = 20", r == 20, r);
    errno = 0;
    r = syscall(99999);
    controlla("un numero che non c'e': ENOSYS", r == -1 && errno == ENOSYS, errno);
    r = syscall(SYS_membarrier, 0, 0, 0);
    controlla("membarrier QUERY: una maschera, non un errore", r >= 0, r);
    printf("SC FINE %s\n", male ? "MALE" : "TUTTO");
    return male != 0;
}
