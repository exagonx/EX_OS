/* =============================================================================
 * tools/prove/scmpresaprova.c - TCP and UDP sockets sent with SCM_RIGHTS
 * (kernel 0.397, ip.drv 0.032, voce 189: vsftpd's data connection)
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The receiver is forked BEFORE the sockets exist: nothing comes from fork.
 * "SP FINE TUTTO" at the end. Runs on Linux too (the reference).
 * ========================================================================== */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

static int no;
static void esito(int ok, const char *cosa)
{
    printf("SP %s %s%s%s\n", ok ? "ok" : "NO", cosa, ok ? "" : ": ", ok ? "" : strerror(errno));
    if (!ok) no++;
    fflush(stdout);
}

static int manda(int s, char ordine, int fd)
{
    char          c[CMSG_SPACE(sizeof(int))];
    struct iovec  v = { &ordine, 1 };
    struct msghdr m;

    memset(&m, 0, sizeof(m));
    memset(c, 0, sizeof(c));
    m.msg_iov = &v; m.msg_iovlen = 1;
    if (fd >= 0) {
        struct cmsghdr *h;

        m.msg_control = c; m.msg_controllen = sizeof(c);
        h = CMSG_FIRSTHDR(&m);
        h->cmsg_level = SOL_SOCKET; h->cmsg_type = SCM_RIGHTS;
        h->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(h), &fd, sizeof(int));
    }
    return sendmsg(s, &m, 0) == 1;
}

static int prendi(int s, char *ordine)
{
    char          c[CMSG_SPACE(sizeof(int))];
    struct iovec  v = { ordine, 1 };
    struct msghdr m;
    struct cmsghdr *h;
    int           fd = -1;

    memset(&m, 0, sizeof(m));
    m.msg_iov = &v; m.msg_iovlen = 1;
    m.msg_control = c; m.msg_controllen = sizeof(c);
    if (recvmsg(s, &m, 0) != 1) { *ordine = 0; return -1; }
    h = CMSG_FIRSTHDR(&m);
    if (h && h->cmsg_type == SCM_RIGHTS) memcpy(&fd, CMSG_DATA(h), sizeof(int));
    return fd;
}

static int leggi_n(int fd, char *b, int n)
{
    int t = 0, r;

    while (t < n && (r = (int)read(fd, b + t, (size_t)(n - t))) > 0) t += r;
    return t;
}

/* the other process: does what it is told with what it receives */
static void servitore(int s)
{
    char o, b[64];
    int  fd;

    for (;;) {
        fd = prendi(s, &o);
        if (o == 'E') {                         /* echo 4 bytes, then close */
            int r = fd >= 0 && leggi_n(fd, b, 4) == 4 && write(fd, b, 4) == 4;

            close(fd);
            o = r ? '1' : '0';
        } else if (o == 'A') {                  /* accept on it, say "ciao" */
            int c = fd >= 0 ? accept(fd, NULL, NULL) : -1;

            o = c >= 0 && write(c, "ciao", 4) == 4 ? '1' : '0';
            close(c); close(fd);
        } else if (o == 'U') {                  /* a datagram on it, sent back */
            struct sockaddr_in da;
            socklen_t          l = sizeof(da);
            int r = fd >= 0 ? (int)recvfrom(fd, b, sizeof(b), 0, (struct sockaddr *)&da, &l) : -1;

            o = r == 4 && sendto(fd, b, 4, 0, (struct sockaddr *)&da, l) == 4 ? '1' : '0';
            close(fd);
        } else if (o == 'C') { close(fd); o = fd >= 0 ? '1' : '0'; }
        else _exit(0);
        if (write(s, &o, 1) != 1) _exit(1);
    }
}

static struct sockaddr_in qui(int porta)
{
    struct sockaddr_in a;

    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons((unsigned short)porta);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return a;
}
static int porta_di(int fd)
{
    struct sockaddr_in a;
    socklen_t          l = sizeof(a);

    return getsockname(fd, (struct sockaddr *)&a, &l) == 0 ? ntohs(a.sin_port) : -1;
}
static int g_asc, g_porta;
/* a connected pair: the client's end, *srv the accepted one */
static int coppia(int *srv)
{
    struct sockaddr_in a = qui(g_porta);
    int c = socket(AF_INET, SOCK_STREAM, 0);

    if (connect(c, (struct sockaddr *)&a, sizeof(a)) != 0) { close(c); return -1; }
    *srv = accept(g_asc, NULL, NULL);
    return c;
}
static int risposta(int s) { char o = 0; return read(s, &o, 1) == 1 && o == '1'; }

int main(void)
{
    int   sp[2], c, d, i, st;
    char  b[64];
    pid_t f;
    struct sockaddr_in a;

    signal(SIGPIPE, SIG_IGN);
    signal(SIGALRM, SIG_DFL);
    alarm(100);
    esito(socketpair(AF_UNIX, SOCK_STREAM, 0, sp) == 0, "socketpair");
    f = fork();
    if (f == 0) { alarm(100); close(sp[0]); servitore(sp[1]); }
    close(sp[1]);

    g_asc = socket(AF_INET, SOCK_STREAM, 0);
    a = qui(0);
    esito(bind(g_asc, (struct sockaddr *)&a, sizeof(a)) == 0 && listen(g_asc, 5) == 0, "un ascoltatore");
    g_porta = porta_di(g_asc);

    c = coppia(&d);
    esito(c >= 0 && d >= 0, "una connessione");
    esito(manda(sp[0], 'E', d), "sendmsg di un socket TCP connesso");
    close(d);
    esito(write(c, "uno!", 4) == 4 && leggi_n(c, b, 4) == 4 && !memcmp(b, "uno!", 4),
          "chi lo riceve ci parla, chiuso da chi l'ha mandato");
    esito(risposta(sp[0]), "chi riceve: a posto");
    esito(read(c, b, 1) == 0, "chiuso di la', il cliente legge la fine");
    close(c);

    c = coppia(&d);
    esito(write(c, "abcdef", 6) == 6 && leggi_n(d, b, 2) == 2, "sei byte, due letti prima di mandarlo");
    esito(manda(sp[0], 'E', d) && close(d) == 0 && leggi_n(c, b, 4) == 4 && !memcmp(b, "cdef", 4),
          "gli altri quattro arrivano a chi riceve");
    esito(risposta(sp[0]), "chi riceve: a posto");
    close(c);

    c = coppia(&d);
    esito(manda(sp[0], 'C', d) && risposta(sp[0]), "mandato e chiuso di la'");
    esito(write(d, "vivo", 4) == 4 && leggi_n(c, b, 4) == 4 && !memcmp(b, "vivo", 4),
          "chi l'ha mandato lo usa ancora");
    close(c); close(d);

    for (i = 0; i < 20; i++) {
        c = coppia(&d);
        if (!manda(sp[0], 'E', d) || close(d) != 0 || write(c, "giro", 4) != 4 ||
            leggi_n(c, b, 4) != 4 || !risposta(sp[0])) break;
        close(c);
    }
    esito(i == 20, "venti di fila");

    d = socket(AF_INET, SOCK_STREAM, 0);
    a = qui(0);
    bind(d, (struct sockaddr *)&a, sizeof(a)); listen(d, 2);
    a = qui(porta_di(d));
    esito(manda(sp[0], 'A', d) && close(d) == 0, "sendmsg di un ascoltatore");
    c = socket(AF_INET, SOCK_STREAM, 0);
    esito(connect(c, (struct sockaddr *)&a, sizeof(a)) == 0 && leggi_n(c, b, 4) == 4 && !memcmp(b, "ciao", 4),
          "accept di la'");
    esito(risposta(sp[0]), "chi riceve: a posto");
    close(c);

    d = socket(AF_INET, SOCK_DGRAM, 0);
    a = qui(0);
    bind(d, (struct sockaddr *)&a, sizeof(a));
    a = qui(porta_di(d));
    esito(manda(sp[0], 'U', d) && close(d) == 0, "sendmsg di un socket UDP");
    c = socket(AF_INET, SOCK_DGRAM, 0);
    esito(sendto(c, "dato", 4, 0, (struct sockaddr *)&a, sizeof(a)) == 4 &&
          recvfrom(c, b, sizeof(b), 0, NULL, NULL) == 4 && !memcmp(b, "dato", 4), "un datagramma e la risposta");
    esito(risposta(sp[0]), "chi riceve: a posto");
    close(c);

    {                                           /* to itself: as a dup */
        int  q[2], e;
        char o;

        socketpair(AF_UNIX, SOCK_STREAM, 0, q);
        c = coppia(&d);
        e = manda(q[0], 'x', d) ? prendi(q[1], &o) : -1;
        esito(e >= 0 && e != d, "mandato a se stesso: un altro numero");
        close(d);
        esito(write(e, "dup!", 4) == 4 && leggi_n(c, b, 4) == 4, "vale anche chiuso il primo");
        close(e);
        esito(read(c, b, 1) == 0, "chiusi tutti e due, la fine");
        close(c);

        c = coppia(&d);                         /* never received */
        esito(manda(q[0], 'x', d) && close(d) == 0, "mandato e mai ricevuto");
        esito(write(c, "a", 1) == 1, "in viaggio la connessione vive");
        close(q[0]); close(q[1]);
        esito(read(c, b, 1) <= 0, "buttato il messaggio, si chiude");
        close(c);

        socketpair(AF_UNIX, SOCK_STREAM, 0, q); /* the sender dies first */
        c = coppia(&d);
        if (fork() == 0) { alarm(20); _exit(manda(q[0], 'x', d) ? 0 : 1); }
        wait(&st);
        close(d);
        d = prendi(q[1], &o);
        esito(d >= 0 && write(d, "dopo", 4) == 4 && leggi_n(c, b, 4) == 4 && !memcmp(b, "dopo", 4),
              "ricevuto dopo la morte di chi l'ha mandato");
        close(c); close(d); close(q[0]); close(q[1]);
    }
    manda(sp[0], 'F', -1);
    esito(waitpid(f, &st, 0) == f && WIFEXITED(st) && WEXITSTATUS(st) == 0, "il servitore esce con 0");
    printf("SP FINE %s (%d no)\n", no ? "CON ERRORI" : "TUTTO", no);
    return no;
}
