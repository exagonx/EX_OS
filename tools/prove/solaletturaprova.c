/* tools/prove/solaletturaprova.c - what a call fills, on a read-only page
 * (voce 179 B): EFAULT, the page as it was, the data still to be read.
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Lines "SL ok"/"SL MALE", then "SL FINE TUTTO" or "SL FINE CON ERRORI".
 * On Linux it passes too, without the two calls that are EX-OS's own. */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>

static int g_no;
static void esito(int ok, const char *cosa, long v)
{
    printf("SL %s %s (%ld)\n", ok ? "ok  " : "MALE", cosa, v);
    fflush(stdout);
    if (!ok) g_no++;
}

int main(void)
{
    char *p = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    char  b[32];
    int   s[2], t[2];
    long  r;

    if (p == MAP_FAILED || pipe(t) != 0 || socketpair(AF_UNIX, SOCK_STREAM, 0, s) != 0) return 2;
    memset(p, 'P', 4096);
    mprotect(p, 4096, PROT_READ);

    write(t[1], "abcd", 4);
    errno = 0; r = read(t[0], p, 4);
    esito(r == -1 && errno == EFAULT, "read da una pipe: EFAULT", errno);
    esito(p[0] == 'P', "read: la pagina e' intatta", p[0]);

    send(s[1], "efgh", 4, 0);
    errno = 0; r = recv(s[0], p, 4, 0);
    esito(r == -1 && errno == EFAULT, "recv da un socketpair: EFAULT", r);
    esito(p[0] == 'P', "recv: la pagina e' intatta", p[0]);
    r = recv(s[0], b, 4, MSG_DONTWAIT);
    esito(r == 4 && !memcmp(b, "efgh", 4), "recv: i dati ci sono ancora", r);

#if defined(__exos__) || defined(__EXOS__)
    /* the message's own struct on the read-only page: the kernel fills
     * `presi` in it (SYS_UNIX_RICEVI, kernel/include/syscall.h) */
    {
        struct { unsigned long long buf; unsigned int lung, flags;
                 unsigned long long fds; unsigned int nfds, presi; } m, *q = (void *)(p + 64);
        int e;

        memset(&m, 0, sizeof(m));
        m.buf = (unsigned long long)(unsigned long)b; m.lung = 4; m.flags = 1; m.presi = 77;
        mprotect(p, 4096, PROT_READ | PROT_WRITE);
        memcpy(q, &m, sizeof(m));
        mprotect(p, 4096, PROT_READ);
        send(s[1], "ilmn", 4, 0);
        __asm__ volatile ("int $0x80" : "=a"(e)
                          : "a"(278), "b"((long)s[0]), "c"(q), "d"(0L) : "memory");
        esito(e == -EFAULT, "UnixMsg in sola lettura: EFAULT", e);
        esito(q->presi == 77, "UnixMsg: intatta", q->presi);
        r = recv(s[0], b, 4, MSG_DONTWAIT);
        esito(r == 4 && !memcmp(b, "ilmn", 4), "UnixMsg: i dati ci sono ancora", r);

        /* seccomp(SECCOMP_GET_NOTIF_SIZES, 0, page) */
        __asm__ volatile ("int $0x80" : "=a"(e)
                          : "a"(309), "b"(3L), "c"(0L), "d"(p + 512) : "memory");
        esito(e == -EFAULT, "seccomp GET_NOTIF_SIZES: EFAULT", e);
        esito(!memcmp(p + 512, "PPPPPP", 6), "seccomp: la pagina e' intatta", p[513]);
    }
#endif

    errno = 0; r = send(s[1], p, 4, 0);
    esito(r == 4, "send da una pagina di sola lettura: va", r);
    printf(g_no ? "SL FINE CON ERRORI\n" : "SL FINE TUTTO\n");
    return g_no != 0;
}
