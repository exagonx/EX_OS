/* tools/prove/mapcondivisa.c - MAP_SHARED for writing between processes
 * (kernel 0.388, D20a). The parent maps FILE, a child opens and maps it on
 * its own; writes through one mapping are seen in the other, pwrite() is
 * seen in the mappings and a mapping's write in pread(); msync; a write past
 * the end in the last page does not grow the file. Lines start with "MC ".
 * The file is left for tools/prova_mapcondivisa.sh to read with debugfs. */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#define DIM (8192 + 100)
static int g_no;

/* c evaluated once: it may be a call */
#define CONTROLLA(c, ...) do { int c_ = !!(c); printf(c_ ? "MC ok   " : "MC MALE "); printf(__VA_ARGS__); if (!c_) g_no++; fflush(stdout); } while (0)

static void aspetta(int fd) { char c; if (read(fd, &c, 1) != 1) _exit(9); }
static void avvisa(int fd)  { char c = 'x'; if (write(fd, &c, 1) != 1) _exit(9); }

int main(int argc, char **argv)
{
    const char *nome = argc > 1 ? argv[1] : "/disk/mc.dat";
    char  buf[64], *m;
    int   fd, a[2], b[2], figlio, st = 0, i;

    fd = open(nome, O_RDWR | O_CREAT | O_TRUNC, 0644);
    for (i = 0; i < DIM; i++) { char c = (char)('a' + i % 26); if (write(fd, &c, 1) != 1) return 2; }
    m = mmap(NULL, DIM, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    CONTROLLA(m != MAP_FAILED, "mmap MAP_SHARED scrivibile (%p)\n", (void *)m);
    if (m == MAP_FAILED) return 1;
    CONTROLLA(m[27] == 'b' && m[8191] == (char)('a' + 8191 % 26), "la mappa ha il contenuto del file\n");
    pipe(a); pipe(b);
    figlio = fork();
    if (figlio == 0) {
        int   f2 = open(nome, O_RDWR);
        char *n  = mmap(NULL, DIM, PROT_READ | PROT_WRITE, MAP_SHARED, f2, 0);

        int   f3 = open(nome, O_RDONLY);
        char *r  = mmap(NULL, DIM, PROT_READ, MAP_SHARED, f3, 0);
        volatile char prima;

        if (n == MAP_FAILED || r == MAP_FAILED) { printf("MC MALE figlio: mmap\n"); _exit(1); }
        prima = r[100];                                  /* touched BEFORE the parent writes */
        (void)prima;
        avvisa(b[1]);
        aspetta(a[0]);                                   /* 1: the parent wrote at 100 */
        CONTROLLA(!memcmp(r + 100, "ciao-padre", 10), "figlio: la mappa in sola lettura vede la scrittura del padre\n");
        CONTROLLA(!memcmp(n + 100, "ciao-padre", 10), "figlio: vede la scrittura del padre nella sua mappa\n");
        memcpy(n + 5000, "ciao-figlio", 11);
        avvisa(b[1]);
        aspetta(a[0]);                                   /* 2: the parent used pwrite at 200 */
        CONTROLLA(!memcmp(n + 200, "scritto-con-write", 17), "figlio: vede il pwrite del padre nella mappa\n");
        memcpy(n + 300, "dalla-mappa", 11);
        avvisa(b[1]);
        aspetta(a[0]);                                   /* 3: end */
        munmap(n, DIM); close(f2);
        _exit(g_no ? 1 : 0);
    }
    aspetta(b[0]);                                       /* the child mapped and touched */
    memcpy(m + 100, "ciao-padre", 10);
    avvisa(a[1]);
    aspetta(b[0]);
    CONTROLLA(!memcmp(m + 5000, "ciao-figlio", 11), "padre: vede la scrittura del figlio\n");
    CONTROLLA(pwrite(fd, "scritto-con-write", 17, 200) == 17, "pwrite\n");
    avvisa(a[1]);
    aspetta(b[0]);
    memset(buf, 0, sizeof(buf));
    CONTROLLA(pread(fd, buf, 11, 300) == 11 && !memcmp(buf, "dalla-mappa", 11),
              "padre: pread vede la scrittura del figlio nella mappa (\"%s\")\n", buf);
    m[DIM + 10] = 'Z';                                   /* past the end, same page */
    CONTROLLA(msync(m, DIM, MS_SYNC) == 0, "msync\n");
    avvisa(a[1]);
    waitpid(figlio, &st, 0);
    CONTROLLA(st == 0, "il figlio finisce bene (%d)\n", st);
    munmap(m, DIM);
    close(fd);
    fd = open(nome, O_RDONLY);
    CONTROLLA(lseek(fd, 0, SEEK_END) == DIM, "la dimensione resta %d\n", DIM);
    memset(buf, 0, sizeof(buf));
    pread(fd, buf, 10, 100);
    CONTROLLA(!memcmp(buf, "ciao-padre", 10), "riaperto: 100 = \"%s\"\n", buf);
    pread(fd, buf, 11, 5000);
    CONTROLLA(!memcmp(buf, "ciao-figlio", 11), "riaperto: 5000 = \"%.11s\"\n", buf);
    close(fd);
    printf("MC FINE %s\n", g_no ? "CON ERRORI" : "TUTTO");
    return g_no ? 1 : 0;
}
