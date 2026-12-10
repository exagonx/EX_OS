/* =============================================================================
 * tools/prove/fifoprova.c - named FIFOs as on Linux (kernel 0.388, D29)
 *
 *     fifoprova DIRECTORY
 *
 * mkfifo, mknod, and open() of the node: one pipe for everybody who opens
 * it, a reader waits for a writer and a writer for a reader, O_NONBLOCK
 * (ENXIO for a writer with no reader), a signal cuts the wait (EINTR),
 * O_RDWR never waits, what is left goes with the last close. One line per
 * check on stdout: "FF ok ..." or "FF MALE ...", then "FF FINE TUTTO" or
 * "FF FINE CON ERRORI". It passes on Linux too, the reference.
 * ============================================================================= */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int g_male;

/* the condition once: it may have side effects */
#define CONTROLLA(cond, ...) do { int c_ = (cond); printf(c_ ? "FF ok   " : "FF MALE "); \
                                  printf(__VA_ARGS__); if (!c_) g_male++; fflush(stdout); } while (0)

static void pausa_ms(int ms)
{
    struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000L };

    nanosleep(&t, 0);
}

static void preso(int s) { (void)s; }

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "/disk";
    char        f[256], reg[256], dev[256], buf[4096];
    struct stat st;
    int         r, w, e, st_figlio;
    pid_t       pid;
    long        tot = 0;
    ssize_t     n;

    snprintf(f, sizeof f, "%s/tubo", dir);
    snprintf(reg, sizeof reg, "%s/vuoto", dir);
    snprintf(dev, sizeof dev, "%s/dispositivo", dir);
    unlink(f); unlink(reg); unlink(dev);

    CONTROLLA(mkfifo(f, 0644) == 0, "mkfifo %s\n", f);
    CONTROLLA(stat(f, &st) == 0 && S_ISFIFO(st.st_mode) && (st.st_mode & 0777) == (0644 & ~(mode_t)0022),
              "stat: S_ISFIFO, modo %o\n", (unsigned)st.st_mode);
    e = mkfifo(f, 0644) == -1 ? errno : 0;
    CONTROLLA(e == EEXIST, "mkfifo di nuovo: EEXIST (%d)\n", e);

    w = open(f, O_WRONLY | O_NONBLOCK);
    e = errno;
    CONTROLLA(w == -1 && e == ENXIO, "scrittura O_NONBLOCK senza lettori: ENXIO (%d)\n", e);
    if (w >= 0) close(w);

    r = open(f, O_RDONLY | O_NONBLOCK);
    CONTROLLA(r >= 0, "lettura O_NONBLOCK: subito\n");
    w = open(f, O_WRONLY);
    CONTROLLA(w >= 0, "scrittura con un lettore: subito\n");
    CONTROLLA(write(w, "ciao", 4) == 4, "scrive 4 byte\n");
    memset(buf, 0, sizeof buf);
    CONTROLLA(read(r, buf, sizeof buf) == 4 && memcmp(buf, "ciao", 4) == 0, "li legge dall'altra apertura\n");
    CONTROLLA(fstat(r, &st) == 0 && S_ISFIFO(st.st_mode), "fstat dell'estremo: S_ISFIFO\n");
    close(w);
    n = read(r, buf, sizeof buf);
    CONTROLLA(n == 0, "chiuso lo scrittore: fine dei dati (%ld)\n", (long)n);
    close(r);

    /* a child opens for writing and waits; the parent opens for reading later */
    pid = fork();
    if (pid == 0) {
        int  ww = open(f, O_WRONLY), k;
        char b[1000];

        memset(b, 'x', sizeof b);
        for (k = 0; ww >= 0 && k < 100; k++) if (write(ww, b, sizeof b) != (ssize_t)sizeof b) _exit(2);
        _exit(ww >= 0 ? 0 : 1);
    }
    pausa_ms(300);
    CONTROLLA(waitpid(pid, &st_figlio, WNOHANG) == 0, "il figlio aspetta un lettore nella open()\n");
    r = open(f, O_RDONLY);
    while (r >= 0 && (n = read(r, buf, sizeof buf)) > 0) tot += n;
    waitpid(pid, &st_figlio, 0);
    CONTROLLA(r >= 0 && tot == 100000, "100000 byte dal figlio (%ld), poi la fine\n", tot);
    CONTROLLA(WIFEXITED(st_figlio) && WEXITSTATUS(st_figlio) == 0, "il figlio ha finito bene\n");
    if (r >= 0) close(r);

    /* a reader waiting in open() and a signal */
    {
        struct sigaction sa;

        memset(&sa, 0, sizeof sa);
        sa.sa_handler = preso;              /* no SA_RESTART */
        sigaction(SIGUSR1, &sa, 0);
        pid = fork();
        if (pid == 0) { pausa_ms(300); kill(getppid(), SIGUSR1); _exit(0); }
        r = open(f, O_RDONLY);
        e = errno;
        waitpid(pid, 0, 0);
        CONTROLLA(r == -1 && e == EINTR, "un segnale taglia l'attesa nella open(): EINTR (%d)\n", e);
        if (r >= 0) close(r);
    }

    /* O_RDWR: never waits, both ways on one descriptor */
    r = open(f, O_RDWR);
    CONTROLLA(r >= 0, "O_RDWR: subito, senza nessun altro\n");
    CONTROLLA(write(r, "eco", 3) == 3 && read(r, buf, sizeof buf) == 3 && memcmp(buf, "eco", 3) == 0,
              "O_RDWR: scrive e rilegge dallo stesso descrittore\n");
    CONTROLLA(fstat(r, &st) == 0 && S_ISFIFO(st.st_mode), "fstat di O_RDWR: S_ISFIFO\n");
    CONTROLLA(write(r, "resto", 5) == 5, "lascia 5 byte e chiude\n");
    close(r);
    r = open(f, O_RDWR | O_NONBLOCK);
    n = read(r, buf, sizeof buf);
    e = errno;
    CONTROLLA(n == -1 && e == EAGAIN, "riaperto: vuoto, i byte sono andati con l'ultima chiusura (%ld)\n", (long)n);
    close(r);

    CONTROLLA(mknod(reg, S_IFREG | 0600, 0) == 0 && stat(reg, &st) == 0 && S_ISREG(st.st_mode) && st.st_size == 0,
              "mknod S_IFREG: un file vuoto\n");
    e = mknod(dev, S_IFCHR | 0600, 0) == -1 ? errno : 0;
#ifdef __linux__
    /* Linux lets a process with CAP_MKNOD make it (a container's root) */
    CONTROLLA(e == EPERM || e == 0, "mknod S_IFCHR: EPERM, o permesso a chi ha CAP_MKNOD (%d)\n", e);
#else
    /* EX-OS has no device nodes: its devices are names, not inodes */
    CONTROLLA(e == EPERM, "mknod S_IFCHR: EPERM (%d)\n", e);
#endif
    CONTROLLA(unlink(f) == 0 && stat(f, &st) == -1, "unlink del FIFO\n");
    unlink(reg); unlink(dev);

    printf(g_male ? "FF FINE CON ERRORI\n" : "FF FINE TUTTO\n");
    return g_male != 0;
}
