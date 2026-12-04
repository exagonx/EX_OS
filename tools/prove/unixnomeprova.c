/*
 * tools/prove/unixnomeprova.c - unix sockets with a name (kernel 0.382,
 * voce 144: LibreOffice's osl pipe, Qt's QLocalServer)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *     unixnomeprova <a writable directory>
 *
 * One line "UN OK n. ..." or "UN NO n. ..." per check, "UN FINE TUTTO" if
 * all went well. Run by tools/prova_unixnome.sh. The last part does what
 * sal/osl/unx/pipe.cxx does: a second office finds the first by its pipe,
 * and the first wakes its own accept by connecting to itself.
 */
#include <stddef.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <poll.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>

static int g_male;

static void esito(int n, int ok, const char *cosa)
{
    printf("UN %s %d. %s", ok ? "OK" : "NO", n, cosa);
    if (!ok) { printf(" (errno %d)", errno); g_male = 1; }
    printf("\n");
    fflush(stdout);
}

static socklen_t indirizzo(struct sockaddr_un *a, const char *p)
{
    memset(a, 0, sizeof(*a));
    a->sun_family = AF_UNIX;
    strncpy(a->sun_path, p, sizeof(a->sun_path) - 1);
    return (socklen_t)(offsetof(struct sockaddr_un, sun_path) + strlen(p) + 1);
}

static int ascolta(const char *p)
{
    struct sockaddr_un a;
    socklen_t l = indirizzo(&a, p);
    int s = socket(AF_UNIX, SOCK_STREAM, 0);

    if (s < 0) return -1;
    if (bind(s, (struct sockaddr *)&a, l) != 0 || listen(s, 5) != 0) { close(s); return -1; }
    return s;
}

static int collega(const char *p)
{
    struct sockaddr_un a;
    socklen_t l = indirizzo(&a, p);
    int s = socket(AF_UNIX, SOCK_STREAM, 0);

    if (s < 0) return -1;
    if (connect(s, (struct sockaddr *)&a, l) != 0) { int e = errno; close(s); errno = e; return -1; }
    return s;
}

/* sal's accept thread: waits, and stops when what arrives is its own wake-up */
static int g_srv;
static volatile int g_svegliato;
static void *filo_accetta(void *x)
{
    int c;

    (void)x;
    c = accept(g_srv, NULL, NULL);
    if (c >= 0) { g_svegliato = 1; close(c); }
    return NULL;
}

int main(int argc, char **argv)
{
    char p[300], p2[300], buf[64];
    struct sockaddr_un a;
    struct stat st;
    socklen_t l;
    int s, c, k, r, st_figlio;
    pid_t f;

    if (argc < 2) { printf("uso: unixnomeprova cartella\n"); return 2; }
    snprintf(p, sizeof(p), "%s/prova.sock", argv[1]);
    snprintf(p2, sizeof(p2), "%s/OSL_PIPE_0_prova", argv[1]);
    unlink(p); unlink(p2);

    /* 1-3: socket, bind (the file appears), listen */
    s = socket(AF_UNIX, SOCK_STREAM, 0);
    esito(1, s >= 0, "socket(AF_UNIX, SOCK_STREAM)");
    l = indirizzo(&a, p);
    esito(2, bind(s, (struct sockaddr *)&a, l) == 0 && stat(p, &st) == 0, "bind, e il file c'e'");
    esito(3, listen(s, 5) == 0, "listen");

    /* 4: a second bind on the same path */
    k = socket(AF_UNIX, SOCK_STREAM, 0);
    errno = 0;
    esito(4, bind(k, (struct sockaddr *)&a, l) != 0 && errno == EADDRINUSE, "secondo bind: EADDRINUSE");
    close(k);

    /* 5: getsockname */
    {
        struct sockaddr_un n;
        socklen_t nl = sizeof(n);

        memset(&n, 0, sizeof(n));
        r = getsockname(s, (struct sockaddr *)&n, &nl);
        esito(5, r == 0 && n.sun_family == AF_UNIX && strcmp(n.sun_path, p) == 0, "getsockname dice il percorso");
    }

    /* 6: non-blocking accept with nobody: EAGAIN */
    fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK);
    errno = 0;
    esito(6, accept(s, NULL, NULL) < 0 && errno == EAGAIN, "accept senza nessuno: EAGAIN");
    fcntl(s, F_SETFL, fcntl(s, F_GETFL) & ~O_NONBLOCK);

    /* 7-10: a child connects and talks; poll sees it; accept, read, answer */
    f = fork();
    if (f == 0) {
        int x = collega(p);

        if (x < 0) _exit(10);
        if (write(x, "ciao", 4) != 4) _exit(11);
        if (read(x, buf, sizeof(buf)) != 5 || memcmp(buf, "salve", 5) != 0) _exit(12);
        shutdown(x, SHUT_WR);
        if (read(x, buf, sizeof(buf)) != 0) _exit(13);      /* the server closes */
        _exit(0);
    }
    {
        struct pollfd v;

        v.fd = s; v.events = POLLIN; v.revents = 0;
        esito(7, poll(&v, 1, 5000) == 1 && (v.revents & POLLIN), "poll: una connessione aspetta");
    }
    c = accept(s, NULL, NULL);
    esito(8, c >= 0, "accept");
    memset(buf, 0, sizeof(buf));
    esito(9, read(c, buf, sizeof(buf)) == 4 && memcmp(buf, "ciao", 4) == 0, "il server legge cio' che il client scrive");
    esito(10, write(c, "salve", 5) == 5, "e risponde");
    /* 11: after the client's shutdown(SHUT_WR) the server reads the end */
    esito(11, read(c, buf, sizeof(buf)) == 0, "shutdown(SHUT_WR) del client: il server legge la fine");
    close(c);
    waitpid(f, &st_figlio, 0);
    esito(12, WIFEXITED(st_figlio) && WEXITSTATUS(st_figlio) == 0, "il client ha avuto la risposta e la fine");

    /* 13: getpeername of an end; fstat says a socket */
    k = collega(p);
    c = accept(s, NULL, NULL);
    {
        struct sockaddr_un n;
        socklen_t nl = sizeof(n);

        esito(13, k >= 0 && c >= 0 && getpeername(k, (struct sockaddr *)&n, &nl) == 0 &&
                  n.sun_family == AF_UNIX && fstat(k, &st) == 0 && S_ISSOCK(st.st_mode),
              "getpeername e fstat (S_ISSOCK) di un capo");
    }
    /* 14: SHUT_RD on the server end: the client's write is EPIPE */
    shutdown(c, SHUT_RD);
    errno = 0;
    signal(SIGPIPE, SIG_IGN);
    esito(14, write(k, "x", 1) < 0 && errno == EPIPE, "shutdown(SHUT_RD): chi scrive ha EPIPE");
    close(k); close(c);

    /* 15-16: the listener closed: ECONNREFUSED; the file gone: ENOENT */
    close(s);
    errno = 0;
    esito(15, collega(p) < 0 && errno == ECONNREFUSED, "chiuso chi ascoltava: ECONNREFUSED");
    unlink(p);
    errno = 0;
    esito(16, collega(p) < 0 && errno == ENOENT, "tolto il file: ENOENT");

    /* 17: the abstract namespace (no file) */
    {
        struct sockaddr_un x;
        socklen_t xl = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + 1 + 11);
        int a1 = socket(AF_UNIX, SOCK_STREAM, 0), a2 = socket(AF_UNIX, SOCK_STREAM, 0), a3;

        memset(&x, 0, sizeof(x));
        x.sun_family = AF_UNIX;
        memcpy(x.sun_path + 1, "exos-prova1", 11);
        r = bind(a1, (struct sockaddr *)&x, xl) == 0 && listen(a1, 1) == 0 &&
            connect(a2, (struct sockaddr *)&x, xl) == 0;
        a3 = accept(a1, NULL, NULL);
        esito(17, r && a3 >= 0 && write(a2, "z", 1) == 1 && read(a3, buf, 1) == 1 && buf[0] == 'z',
              "nome astratto (senza file)");
        close(a1); close(a2); close(a3);
    }

    /* 18-20: the osl pipe. A "first office" listens; a "second office" in
     * another process finds it, sends its arguments and leaves; the first
     * wakes its accept thread by connecting to itself, as pipe.cxx does at
     * osl_closePipe, then shuts the connection down. */
    g_srv = ascolta(p2);
    chmod(p2, 0777);
    esito(18, g_srv >= 0, "primo ufficio: la pipe ascolta");
    f = fork();
    if (f == 0) {
        int x = collega(p2);

        if (x < 0) _exit(20);
        if (write(x, "-o prova.odt", 12) != 12) _exit(21);
        close(x);
        _exit(0);
    }
    c = accept(g_srv, NULL, NULL);
    memset(buf, 0, sizeof(buf));
    r = c >= 0 ? (int)read(c, buf, sizeof(buf)) : -1;
    esito(19, r == 12 && memcmp(buf, "-o prova.odt", 12) == 0, "il secondo ufficio passa gli argomenti al primo");
    if (c >= 0) close(c);
    waitpid(f, &st_figlio, 0);
    {
        pthread_t t;
        int x;

        g_svegliato = 0;
        pthread_create(&t, NULL, filo_accetta, NULL);
        usleep(200 * 1000);
        x = collega(p2);
        if (x >= 0) { shutdown(x, SHUT_RDWR); close(x); }
        pthread_join(t, NULL);
        esito(20, g_svegliato, "chiudendo, il filo di accept si sveglia da se'");
    }
    close(g_srv);
    unlink(p2);

    /* 21: an end inherited by exec-less fork keeps working; dup too */
    s = ascolta(p);
    k = collega(p);
    c = accept(s, NULL, NULL);
    {
        int d = dup(k);

        close(k);
        esito(21, d >= 0 && write(d, "d", 1) == 1 && read(c, buf, 1) == 1 && buf[0] == 'd',
              "un capo duplicato con dup");
        close(d);
    }
    close(c); close(s); unlink(p);

    if (!g_male) printf("UN FINE TUTTO\n");
    return g_male;
}
