/* =============================================================================
 * tools/prove/chiamateprova.c - calls that answered differently from Linux
 *                               (listabug.txt K3-K7, K9, K12, K13, L4, L12)
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 *     chiamateprova DIRECTORY [udp]
 *
 * One line per check, "CH ok ..." or "CH MALE ...", then "CH FINE TUTTO" or
 * "CH FINE CON ERRORI". It passes on Linux too, which is the reference.
 * ============================================================================= */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int  g_male;
static char g_b[70000], g_c[70000];

#define C(cond, ...) do { int c_ = (cond); int e_ = errno; printf(c_ ? "CH ok   " : "CH MALE "); \
                          printf(__VA_ARGS__); if (!c_) { g_male++; printf("  [errno %d]", e_); } \
                          printf("\n"); fflush(stdout); } while (0)
/* the call fails with that errno */
#define E(chiamata, err, nome) do { errno = 0; long r_ = (long)(chiamata); C(r_ == -1 && errno == (err), "%s", nome); } while (0)

static sigjmp_buf g_salto;
static volatile int g_sig, g_codice;
static void *volatile g_dove;
static void preso(int s, siginfo_t *i, void *u)
{
    (void)u; g_sig = s; g_codice = i->si_code; g_dove = i->si_addr;
    if (s == SIGBUS || s == SIGSEGV) siglongjmp(g_salto, 1);
}
static void prendi(int s)
{
    struct sigaction a;
    memset(&a, 0, sizeof(a)); a.sa_sigaction = preso; a.sa_flags = SA_SIGINFO;
    sigaction(s, &a, NULL);
}
static void pausa(int ms) { struct timespec t = { ms / 1000, (ms % 1000) * 1000000L }; nanosleep(&t, 0); }

/* a child runs it; its exit code */
static int figlio(int (*f)(void *), void *a)
{
    int   st = 0;
    pid_t p;

    fflush(stdout);
    p = fork();
    if (p == 0) _exit(f(a));
    waitpid(p, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 100 + WTERMSIG(st);
}

/* ------------------------------------------------------------------ K3 flock */
static int altro_prova(void *a)      /* 0 = took it, 1 = busy */
{
    int fd = open((char *)a, O_RDWR), r = flock(fd, LOCK_EX | LOCK_NB);
    return r == 0 ? 0 : errno == EWOULDBLOCK ? 1 : 2;
}
static int ereditato(void *a) { return flock(*(int *)a, LOCK_EX | LOCK_NB) == 0 ? 0 : 1; }
static int aspetta(void *a)
{
    int fd = open((char *)a, O_RDWR);
    return flock(fd, LOCK_EX) == 0 ? 0 : 1;
}

static void k3(void)
{
    int a = open("luc", O_RDWR | O_CREAT, 0644), b = open("luc", O_RDWR), c = open("luc", O_RDWR), d, st = -1;
    struct flock l;
    pid_t p;

    C(flock(a, LOCK_EX) == 0, "K3 LOCK_EX");
    E(flock(b, LOCK_EX | LOCK_NB), EWOULDBLOCK, "K3 a second open() of the same process is another");
    E(flock(b, LOCK_SH | LOCK_NB), EWOULDBLOCK, "K3 LOCK_SH against LOCK_EX");
    close(c);
    C(figlio(altro_prova, "luc") == 1, "K3 closing another descriptor leaves the lock");
    C(figlio(ereditato, &a) == 0, "K3 the child owns it on the inherited descriptor");
    d = dup(a); close(d);
    C(figlio(altro_prova, "luc") == 1, "K3 dup and close: still locked");
    memset(&l, 0, sizeof(l)); l.l_type = F_WRLCK;
    C(fcntl(b, F_SETLK, &l) == 0, "K3 fcntl's locks do not see flock's");
    l.l_type = F_UNLCK; fcntl(b, F_SETLK, &l);
    C(flock(a, LOCK_SH) == 0 && flock(b, LOCK_SH | LOCK_NB) == 0, "K3 down to shared, two readers");
    flock(b, LOCK_UN);
    flock(a, LOCK_EX);
    fflush(stdout);
    if ((p = fork()) == 0) { close(a); _exit(aspetta("luc")); }
    pausa(150);
    C(waitpid(p, &st, WNOHANG) == 0, "K3 without LOCK_NB it waits");
    close(a);
    C(waitpid(p, &st, 0) == p && WIFEXITED(st) && WEXITSTATUS(st) == 0, "K3 the last close wakes who waits");
    E(flock(b, 0), EINVAL, "K3 flock(fd, 0)");
    E(flock(999, LOCK_EX), EBADF, "K3 flock on a closed fd");
    close(b);
}

/* ------------------------------------------------------------------ K4 pipes */
static void k4(void)
{
    int    p[2], i, tot, r, male = 0, giro;
    struct pollfd v;

    for (i = 0; i < (int)sizeof(g_b); i++) g_b[i] = (char)(i * 7 + i / 251);
    pipe2(p, O_NONBLOCK);
    for (tot = 0; (r = write(p[1], g_b + tot, 1000)) > 0; tot += r) ;
    C(r == -1 && errno == EAGAIN && tot > 60000 && tot <= 65536, "K4 a pipe holds 64 KB (%d in pieces of 1000)", tot);
    v.fd = p[1]; v.events = POLLOUT;
    C(poll(&v, 1, 0) == 0, "K4 full: poll says not writable");
    for (i = 0; i < tot; i += r) if ((r = read(p[0], g_c + i, 3333)) <= 0) break;
    C(i == tot && memcmp(g_b, g_c, tot) == 0, "K4 the same bytes come out");
    E(read(p[0], g_c, 1), EAGAIN, "K4 empty again");
    C(write(p[1], g_b, 65536) == 65536, "K4 64 KB in one write");
    E(write(p[1], g_b, 1), EAGAIN, "K4 and not one more");
    C(read(p[0], g_c, 100) == 100 && poll(&v, 1, 0) == 0, "K4 100 bytes free: not writable for poll");
    C(read(p[0], g_c + 100, 65536) == 65436 && memcmp(g_b, g_c, 65536) == 0, "K4 64 KB in one read");
    for (giro = 0; giro < 400; giro++) {        /* round the ring at odd places */
        int n = (giro * 977) % 20000 + 1;
        if (write(p[1], g_b + giro, n) != n) male++;
        memset(g_c, 0, n);
        if (read(p[0], g_c, n) != n || memcmp(g_b + giro, g_c, n)) male++;
    }
    C(male == 0, "K4 400 turns of odd sizes");
    C(fcntl(p[0], F_GETPIPE_SZ) == 65536, "K4 F_GETPIPE_SZ");
    close(p[0]); close(p[1]);
    /* a big transfer between two processes */
    pipe(p); fflush(stdout);
    if (fork() == 0) {
        close(p[0]);
        for (i = 0; i < 300; i++) if (write(p[1], g_b, 50000) != 50000) _exit(1);
        _exit(0);
    }
    close(p[1]);
    {
        long long visti = 0; male = 0;
        while ((r = read(p[0], g_c, 47111)) > 0) {
            for (i = 0; i < r; i += 97) if (g_c[i] != g_b[(visti + i) % 50000]) male++;
            visti += r;
        }
        C(visti == 15000000 && male == 0 && r == 0, "K4 15 MB through a pipe");
    }
    close(p[0]); wait(NULL);
    /* writes up to PIPE_BUF never mix */
    pipe(p); fflush(stdout);
    for (i = 0; i < 4; i++) if (fork() == 0) {
        char riga[3000]; int k;
        memset(riga, 'a' + i, sizeof(riga)); close(p[0]);
        for (k = 0; k < 200; k++) if (write(p[1], riga, sizeof(riga)) != sizeof(riga)) _exit(1);
        _exit(0);
    }
    close(p[1]); male = 0; tot = 0;
    for (;;) {
        int k = 0;
        while (k < 3000 && (r = read(p[0], g_c + k, 3000 - k)) > 0) k += r;
        if (k == 0) break;
        for (i = 1; i < k; i++) if (g_c[i] != g_c[0]) { male++; break; }
        tot++;
    }
    C(tot == 800 && male == 0, "K4 four writers of 3000 bytes never mix (%d, %d)", tot, male);
    close(p[0]); while (wait(NULL) > 0) ;
}

/* ------------------------------------------------------- K5 K6 K13 the names */
static void nomi(void)
{
    char lungo[400], b[4];
    int  fd = open("file", O_RDWR | O_CREAT, 0644), st;

    close(fd); mkdir("cart", 0755);
    E(open("", O_RDONLY), ENOENT, "K5 open(\"\")");
    E(open("", O_RDWR | O_CREAT, 0644), ENOENT, "K5 open(\"\", O_CREAT)");
    C(fopen("", "r") == NULL && errno == ENOENT, "K5 fopen(\"\")");
    E(chdir(""), ENOENT, "K5 chdir(\"\")");
    E(mkdir("", 0755), ENOENT, "K5 mkdir(\"\")");
    E(unlink(""), ENOENT, "K5 unlink(\"\")");
    { struct stat s; E(stat("", &s), ENOENT, "K5 stat(\"\")"); E(stat("file/", &s), ENOTDIR, "K5 stat(\"file/\")");
      C(stat("cart/", &s) == 0 && S_ISDIR(s.st_mode), "K5 stat(\"folder/\")"); }
    E(open("file/", O_RDONLY), ENOTDIR, "K5 open(\"file/\")");
    E(open("file/.", O_RDONLY), ENOTDIR, "K5 open(\"file/.\")");
    E(open("nuovo/", O_RDWR | O_CREAT, 0644), EISDIR, "K5 open(\"new/\", O_CREAT)");
    E(access("nuovo", F_OK), ENOENT, "K5 and nothing was made");
    E(open("nuovo/", O_RDONLY), ENOENT, "K5 open(\"new/\")");
    C((fd = open("cart/", O_RDONLY)) >= 0, "K5 open(\"folder/\")"); close(fd);
    C(mkdir("altra/", 0755) == 0 && rmdir("altra/") == 0, "K5 mkdir and rmdir with the slash");
    E(rmdir("cart/."), EINVAL, "K6 rmdir(\"folder/.\")");
    E(rmdir("cart/./"), EINVAL, "K6 rmdir(\"folder/./\")");
    E(rmdir("cart/.."), ENOTEMPTY, "K6 rmdir(\"folder/..\")");
    E(rmdir("."), EINVAL, "K6 rmdir(\".\")");
    C(rmdir("cart") == 0, "K6 the folder was still there");
    memset(lungo, 'n', 300); lungo[300] = 0;
    E(open(lungo, O_RDWR | O_CREAT, 0644), ENAMETOOLONG, "K13 a name of 300");
    lungo[255] = 0;
    E(open(lungo, O_RDONLY), ENOENT, "K13 a name of 255 is a name");
    C(getcwd(b, 2) == NULL && errno == ERANGE, "K13 getcwd in 2 bytes");
    E(chdir("file"), ENOTDIR, "K13 chdir to a file");
    E(waitpid(-1, &st, 0x40), EINVAL, "K13 waitpid with a bad option");
    E(waitpid(-1, &st, WNOHANG), ECHILD, "K13 waitpid with no children");
}

/* ------------------------------------------------------------------ K7 mmap */
static void k7(void)
{
    char *m, t;
    int   fd = open("mappa", O_RDWR | O_CREAT | O_TRUNC, 0644), k;

    memset(g_c, 'x', 5000); write(fd, g_c, 5000);
    prendi(SIGBUS); prendi(SIGSEGV);
    for (k = 0; k < 2; k++) {
        const char *che = k ? "MAP_SHARED to write" : "read only";
        m = mmap(NULL, 4 * 4096, k ? PROT_READ | PROT_WRITE : PROT_READ, k ? MAP_SHARED : MAP_PRIVATE, fd, 0);
        C(m != MAP_FAILED && m[0] == 'x' && m[4999] == 'x' && m[5000] == 0 && m[8191] == 0, "K7 %s: the last page and its zeros", che);
        g_sig = 0;
        if (sigsetjmp(g_salto, 1) == 0) { t = *(volatile char *)(m + 2 * 4096 + 5); (void)t; }
        C(g_sig == SIGBUS && g_codice == 2 && g_dove == m + 2 * 4096 + 5, "K7 %s: past the end SIGBUS (%d, %d)", che, g_sig, g_codice);
        C(mprotect(m + 2 * 4096, 4096, PROT_NONE) == 0, "K7 %s: mprotect past the end", che);
        munmap(m, 4 * 4096);
    }
    ftruncate(fd, 3 * 4096 + 1);
    m = mmap(NULL, 4 * 4096, PROT_READ, MAP_SHARED, fd, 0);
    g_sig = 0;
    if (sigsetjmp(g_salto, 1) == 0) { t = *(volatile char *)(m + 3 * 4096); (void)t; }
    C(g_sig == 0, "K7 the page the file grew into is there");
    munmap(m, 4 * 4096);
    m = mmap(NULL, 4 * 4096, PROT_READ, MAP_SHARED, fd, 0);
    ftruncate(fd, 0);
    g_sig = 0;
    if (sigsetjmp(g_salto, 1) == 0) { t = *(volatile char *)(m + 2 * 4096); (void)t; }
    C(g_sig == SIGBUS || g_sig == 0, "K7 cut after the mapping: %s", g_sig ? "SIGBUS" : "the cache's page");
    munmap(m, 4 * 4096);
    C(mmap(NULL, 4096, PROT_READ, 0, fd, 0) == MAP_FAILED && errno == EINVAL, "K7 neither SHARED nor PRIVATE");
    C(mmap(NULL, 4096, PROT_READ, MAP_ANONYMOUS, -1, 0) == MAP_FAILED && errno == EINVAL, "K7 anonymous neither");
    C(mmap(NULL, 4096, PROT_READ, MAP_PRIVATE, -1, 0) == MAP_FAILED && errno == EBADF, "K7 fd -1");
    C(mmap(NULL, 4096, PROT_READ, MAP_PRIVATE, 777, 0) == MAP_FAILED && errno == EBADF, "K7 fd closed");
    m = mmap(NULL, 3 * 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    C(msync(m, 3 * 4096, MS_SYNC) == 0, "K7 msync of memory never touched");
    munmap(m + 4096, 4096);
    E(msync(m, 3 * 4096, MS_SYNC), ENOMEM, "K7 msync over a hole");
    E(msync(m + 1, 4096, MS_SYNC), EINVAL, "K7 msync not on a page");
    E(msync(m, 4096, MS_SYNC | MS_ASYNC), EINVAL, "K7 MS_SYNC and MS_ASYNC");
    signal(SIGBUS, SIG_DFL); signal(SIGSEGV, SIG_DFL);
    close(fd);
}

/* ------------------------------------------------------------ K9 ulimit -f */
static int k9_morto(void *a)
{
    struct rlimit r = { 1000, 1000 };
    int fd = open("lim2", O_RDWR | O_CREAT | O_TRUNC, 0644);
    (void)a; setrlimit(RLIMIT_FSIZE, &r);
    write(fd, g_b, 1000); write(fd, g_b, 1);
    return 0;
}
static int k9_dentro(void *a)
{
    struct rlimit r = { 10000, 20000 }, v;
    int fd = open("lim", O_RDWR | O_CREAT | O_TRUNC, 0644), fa;

    (void)a; g_male = 0;
    C(setrlimit(RLIMIT_FSIZE, &r) == 0 && getrlimit(RLIMIT_FSIZE, &v) == 0 && v.rlim_cur == 10000 && v.rlim_max == 20000, "K9 setrlimit and getrlimit");
    prendi(SIGXFSZ); g_sig = 0;
    C(write(fd, g_b, 15000) == 10000, "K9 a write across the limit is cut");
    E(write(fd, g_b, 1), EFBIG, "K9 past it: EFBIG");
    C(g_sig == SIGXFSZ, "K9 and SIGXFSZ");
    signal(SIGXFSZ, SIG_IGN);
    C(pwrite(fd, g_b, 100, 9950) == 50, "K9 pwrite is cut");
    E(pwrite(fd, g_b, 100, 10000), EFBIG, "K9 pwrite past it");
    { struct iovec q[2] = { { g_b, 40 }, { g_b, 40 } };
      lseek(fd, 9950, SEEK_SET); C(writev(fd, q, 2) == 50, "K9 writev is cut"); }
    E(ftruncate(fd, 10001), EFBIG, "K9 ftruncate past it");
    C(ftruncate(fd, 9990) == 0, "K9 ftruncate below");
    fa = open("lim", O_WRONLY | O_APPEND);
    C(write(fa, g_b, 100) == 10, "K9 O_APPEND is cut");
    E(write(fa, g_b, 1), EFBIG, "K9 O_APPEND past it");
    { int p[2]; pipe(p); C(write(p[1], g_b, 20000) == 20000, "K9 a pipe has no limit"); }
    return g_male;
}

/* ------------------------------------------------------------------ K12 int3 */
static void k12(void)
{
    prendi(SIGTRAP); g_sig = 0;
    __asm__ volatile ("int3");
    C(g_sig == SIGTRAP, "K12 int3 is SIGTRAP (%d)", g_sig);
    signal(SIGTRAP, SIG_DFL);
}
static int k12_morto(void *a) { (void)a; __asm__ volatile ("int3"); return 0; }

/* ------------------------------------------------------------------ L4 writev */
static void l4(int udp)
{
    struct iovec v[3] = { { "ab", 2 }, { "", 0 }, { "cde", 3 } }, w[2];
    char  x[3], y[8];
    int   fd = open("vett", O_RDWR | O_CREAT | O_TRUNC, 0644), p[2], i, k, male = 0, righe = 0;
    FILE *f;
    char  riga[200];

    C(writev(fd, v, 3) == 5 && lseek(fd, 0, SEEK_CUR) == 5, "L4 writev on a file");
    w[0].iov_base = x; w[0].iov_len = 3; w[1].iov_base = y; w[1].iov_len = 8;
    C(pwritev(fd, v, 3, 10) == 5 && lseek(fd, 0, SEEK_CUR) == 5, "L4 pwritev leaves the position");
    memset(x, 0, 3); memset(y, 0, 8); lseek(fd, 0, SEEK_SET);
    C(readv(fd, w, 2) == 11 && !memcmp(x, "abc", 3) && !memcmp(y, "de\0\0\0\0\0a", 8), "L4 readv");
    C(preadv(fd, w, 2, 10) == 5 && !memcmp(x, "abc", 3) && !memcmp(y, "de", 2), "L4 preadv");
    E(writev(fd, v, -1), EINVAL, "L4 -1 pieces");
    E(writev(fd, v, 5000), EINVAL, "L4 5000 pieces");
    C(writev(fd, v, 0) == 0, "L4 no pieces");
    w[1].iov_len = (size_t)-1;
    E(readv(fd, w, 2), EINVAL, "L4 a negative length"); w[1].iov_len = 8;
    E(preadv(fd, w, 2, -1), EINVAL, "L4 position -1");
    { struct iovec q = { (void *)16, 4 }; E(writev(fd, &q, 1), EFAULT, "L4 a bad pointer"); }
    E(writev(999, v, 3), EBADF, "L4 a closed fd");
    pipe(p);
    E(preadv(p[0], w, 2, 0), ESPIPE, "L4 preadv on a pipe");
    C(writev(p[1], v, 3) == 5 && readv(p[0], w, 2) == 5 && !memcmp(x, "abc", 3) && !memcmp(y, "de", 2), "L4 on a pipe");
    { struct iovec q[2] = { { g_b, 30000 }, { g_b + 30000, 30000 } }, z[2] = { { g_c, 7 }, { g_c + 7, 59993 } };
      memset(g_c, 0, 60000);
      C(writev(p[1], q, 2) == 60000, "L4 60 KB in two pieces on a pipe");
      for (i = 0; i < 60000; i += k) if ((k = i ? (int)read(p[0], g_c + i, 60000 - i) : (int)readv(p[0], z, 2)) <= 0) break;
      C(i == 60000 && !memcmp(g_b, g_c, 60000), "L4 and back"); }
    close(p[0]); close(p[1]); close(fd);
    /* four processes, one log */
    unlink("log"); fflush(stdout);
    for (i = 0; i < 4; i++) if (fork() == 0) {
        char a[40], b[60]; struct iovec q[3] = { { a, 40 }, { b, 60 }, { "\n", 1 } };
        int  l = open("log", O_WRONLY | O_CREAT | O_APPEND, 0644);
        memset(a, 'A' + i, 40); memset(b, 'A' + i, 60);
        for (k = 0; k < 150; k++) if (writev(l, q, 3) != 101) _exit(1);
        _exit(0);
    }
    while (wait(&k) > 0) if (k) male++;
    if ((f = fopen("log", "r")) != NULL) {
        while (fgets(riga, sizeof(riga), f)) {
            righe++;
            if (strlen(riga) != 101) male++;
            else for (i = 1; i < 100; i++) if (riga[i] != riga[0]) { male++; break; }
        }
        fclose(f);
    }
    C(righe == 600 && male == 0, "L4 O_APPEND: 600 whole lines (%d, %d broken)", righe, male);
    if (udp) {
        int a = socket(AF_INET, SOCK_DGRAM, 0), b = socket(AF_INET, SOCK_DGRAM, 0);
        struct sockaddr_in s; struct timeval t = { 3, 0 };
        memset(&s, 0, sizeof(s)); s.sin_family = AF_INET; s.sin_port = htons(5599);
        s.sin_addr.s_addr = inet_addr("127.0.0.1");
        C(bind(a, (struct sockaddr *)&s, sizeof(s)) == 0 && connect(b, (struct sockaddr *)&s, sizeof(s)) == 0, "L4 udp: bind and connect");
        setsockopt(a, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof(t));
        C(writev(b, v, 3) == 5, "L4 udp: writev");
        C(recv(a, riga, sizeof(riga), 0) == 5 && !memcmp(riga, "abcde", 5), "L4 udp: ONE datagram of 5 bytes");
        close(a); close(b);
    }
}

/* ------------------------------------------------------------------ L12 PEEK */
static int manda_fd(int s, const char *t, int fd)
{
    char b[CMSG_SPACE(sizeof(int))]; struct iovec v = { (void *)t, strlen(t) }; struct msghdr m; struct cmsghdr *c;
    memset(&m, 0, sizeof(m)); memset(b, 0, sizeof(b));
    m.msg_iov = &v; m.msg_iovlen = 1; m.msg_control = b; m.msg_controllen = sizeof(b);
    c = CMSG_FIRSTHDR(&m); c->cmsg_level = SOL_SOCKET; c->cmsg_type = SCM_RIGHTS; c->cmsg_len = CMSG_LEN(sizeof(int));
    memcpy(CMSG_DATA(c), &fd, sizeof(int));
    return sendmsg(s, &m, 0);
}
static int prendi_fd(int s, char *t, int n, int fl, int *fd)
{
    char b[CMSG_SPACE(sizeof(int))]; struct iovec v = { t, n }; struct msghdr m; struct cmsghdr *c; int r;
    memset(&m, 0, sizeof(m)); m.msg_iov = &v; m.msg_iovlen = 1; m.msg_control = b; m.msg_controllen = sizeof(b);
    *fd = -1; r = recvmsg(s, &m, fl);
    if (r >= 0 && (c = CMSG_FIRSTHDR(&m)) != NULL && c->cmsg_type == SCM_RIGHTS) memcpy(fd, CMSG_DATA(c), sizeof(int));
    return r;
}
static void l12(void)
{
    int  s[2], p[2], a, b;
    char t[16];

    socketpair(AF_UNIX, SOCK_STREAM, 0, s);
    E(recv(s[0], t, 4, MSG_PEEK | MSG_DONTWAIT), EAGAIN, "L12 PEEK with nothing there");
    write(s[1], "ciao", 4);
    C(recv(s[0], t, 1, MSG_PEEK) == 1 && t[0] == 'c', "L12 PEEK of the first byte");
    C(recv(s[0], t, 16, MSG_PEEK) == 4 && !memcmp(t, "ciao", 4), "L12 PEEK again, all of it");
    C(read(s[0], t, 16) == 4 && !memcmp(t, "ciao", 4), "L12 read finds it whole");
    pipe(p);
    C(manda_fd(s[1], "fd", p[1]) == 2, "L12 a descriptor sent");
    C(prendi_fd(s[0], t, 16, MSG_PEEK, &a) == 2 && a >= 0, "L12 PEEK gives a copy of it");
    C(prendi_fd(s[0], t, 16, 0, &b) == 2 && b >= 0 && a != b, "L12 the read gives it for good");
    close(p[1]);
    C(write(a, "1", 1) == 1 && write(b, "2", 1) == 1 && read(p[0], t, 16) == 2 && t[0] == '1' && t[1] == '2', "L12 both write in the pipe");
    close(a); close(b);
    C(read(p[0], t, 16) == 0, "L12 and closed they are gone: end of data");
    C(sendmsg(s[1], &(struct msghdr){ .msg_iov = &(struct iovec){ g_b, 60000 }, .msg_iovlen = 1 }, 0) == 60000, "L12 sendmsg of 60 KB goes in whole");
    C(recv(s[0], g_c, 60000, MSG_PEEK) == 60000 && !memcmp(g_b, g_c, 60000), "L12 PEEK of 60 KB");
    close(s[1]);
    for (a = 0; (b = read(s[0], g_c + a, 60000 - a)) > 0; ) a += b;
    C(a == 60000 && !memcmp(g_b, g_c, 60000), "L12 read after the close");
    C(recv(s[0], t, 1, MSG_PEEK) == 0, "L12 PEEK at the end of data");
    close(s[0]); close(p[0]);
}

/* ---------------------------------------------------- the signal it died of */
static int sveglia_morto(void *a) { (void)a; alarm(1); for (;;) pause(); }
static int ucciso(int s)
{
    int st = 0; pid_t p;

    fflush(stdout);
    if ((p = fork()) == 0) for (;;) pause();
    pausa(50); kill(p, s); waitpid(p, &st, 0);
    return WIFSIGNALED(st) ? WTERMSIG(st) : -1;
}

int main(int argc, char **argv)
{
    int r;

    signal(SIGPIPE, SIG_IGN); alarm(60);     /* a call that sleeps for ever ends the program */
    if (argc < 2 || chdir(argv[1]) != 0) { printf("uso: chiamateprova DIRECTORY [udp]\n"); return 2; }
    k3(); k4(); nomi(); k7();
    g_male += figlio(k9_dentro, NULL);
    r = figlio(k9_morto, NULL); C(r == 100 + SIGXFSZ, "K9 by default SIGXFSZ ends it (%d)", r);
    k12();
    r = figlio(k12_morto, NULL); C(r == 100 + SIGTRAP, "K12 by default SIGTRAP ends it (%d)", r);
    l4(argc > 2); l12();
    r = figlio(sveglia_morto, NULL); C(r == 100 + SIGALRM, "an alarm ends it of SIGALRM (%d)", r);
    C(ucciso(SIGTERM) == SIGTERM && ucciso(SIGKILL) == SIGKILL && ucciso(SIGINT) == SIGINT, "killed: the parent sees which signal");
    printf(g_male ? "CH FINE CON ERRORI %d\n" : "CH FINE TUTTO\n", g_male);
    return g_male != 0;
}
