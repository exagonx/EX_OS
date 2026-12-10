/* tools/prove/memcpu.c - what D29 (OpenJDK) asked of the kernel 0.388:
 * the CPU clocks are processor time (process, thread, another thread by
 * pthread_getcpuclockid, a process by clock_getcpuclockid), madvise
 * MADV_DONTNEED gives the RAM back (VmRSS) and reads zeros, a file mapped
 * MAP_PRIVATE for writing is copy-on-write (the file unchanged, a
 * DONTNEED brings the file's bytes back, mprotect PROT_READ stops a write
 * even after a DONTNEED), and libc_jdk.c: sysinfo, getloadavg, sendfile,
 * strsep, confstr, mallinfo2, malloc_trim. Lines start with "MP ". Usage: memcpu FILE */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <sys/mman.h>
#include <sys/sendfile.h>
#include <sys/sysinfo.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int g_no;
/* c evaluated once: it may be a call */
#define CONTROLLA(c, ...) do { int c_ = !!(c); printf(c_ ? "MP ok   " : "MP MALE "); printf(__VA_ARGS__); if (!c_) g_no++; fflush(stdout); } while (0)

static double sec(clockid_t c)
{
    struct timespec t;

    if (clock_gettime(c, &t) != 0) return -1.0;
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static double ora(void) { return sec(CLOCK_MONOTONIC); }

static volatile unsigned long g_giri;
static void gira(double s) { double f = ora() + s; while (ora() < f) g_giri++; }

static volatile int g_via;
static void *filo(void *x) { (void)x; gira(1.0); while (!g_via) usleep(10000); return NULL; }

static long rss_kb(void)
{
    char  r[128];
    long  v = -1;
    FILE *f = fopen("/proc/self/status", "r");

    if (!f) return -1;
    while (fgets(r, sizeof(r), f)) if (sscanf(r, "VmRSS: %ld", &v) == 1) break;
    fclose(f);
    return v;
}

int main(int argc, char **argv)
{
    const char *nome = argc > 1 ? argv[1] : "/disk/mp.dat";
    double      p0, t0, p1, t1, w0;
    pthread_t   th;
    clockid_t   c;
    int         fd, i, st;
    char       *m, *n;
    long        prima, dopo;
    size_t      grande = 16u << 20;

    /* 1. the clocks */
    p0 = sec(CLOCK_PROCESS_CPUTIME_ID); t0 = sec(CLOCK_THREAD_CPUTIME_ID);
    gira(1.0);
    p1 = sec(CLOCK_PROCESS_CPUTIME_ID); t1 = sec(CLOCK_THREAD_CPUTIME_ID);
    CONTROLLA(p1 - p0 > 0.7 && p1 - p0 < 1.3, "1 s di calcolo: processo %.2f s\n", p1 - p0);
    CONTROLLA(t1 - t0 > 0.7 && t1 - t0 < 1.3, "1 s di calcolo: filo %.2f s\n", t1 - t0);
    w0 = sec(CLOCK_THREAD_CPUTIME_ID);
    sleep(1);
    CONTROLLA(sec(CLOCK_THREAD_CPUTIME_ID) - w0 < 0.2, "1 s di sonno: filo %.2f s (non e' l'orologio a muro)\n",
              sec(CLOCK_THREAD_CPUTIME_ID) - w0);
    pthread_create(&th, NULL, filo, NULL);
    usleep(1500000);
    CONTROLLA(pthread_getcpuclockid(th, &c) == 0, "pthread_getcpuclockid (%d)\n", (int)c);
    CONTROLLA(sec(c) > 0.7 && sec(c) < 1.5, "l'altro filo ha calcolato %.2f s\n", sec(c));
    CONTROLLA(sec(CLOCK_PROCESS_CPUTIME_ID) - p1 > 0.7, "il processo conta anche lui: %.2f s\n",
              sec(CLOCK_PROCESS_CPUTIME_ID) - p1);
    g_via = 1;
    pthread_join(th, NULL);
    CONTROLLA(clock_getcpuclockid(getpid(), &c) == 0 && sec(c) > 1.5, "clock_getcpuclockid(getpid): %.2f s\n", sec(c));
    CONTROLLA(clock_getcpuclockid(999999, &c) != 0, "clock_getcpuclockid di un pid che non c'e': errore\n");

    /* 2. madvise */
    m = mmap(NULL, grande, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    memset(m, 0xAB, grande);
    prima = rss_kb();
    CONTROLLA(madvise(m, grande, MADV_DONTNEED) == 0, "madvise DONTNEED\n");
    dopo = rss_kb();
    CONTROLLA(prima - dopo > 12000, "la RAM torna: VmRSS %ld -> %ld kB\n", prima, dopo);
    {
        unsigned char v[3] = { 9, 9, 9 };

        CONTROLLA(mincore(m, 3 * 4096, v) == 0 && v[0] == 0 && v[1] == 0 && v[2] == 0,
                  "mincore dopo DONTNEED: %d %d %d (non in RAM)\n", v[0], v[1], v[2]);
    }
    for (i = 0; i < (int)grande && m[i] == 0; i += 4096) ;
    CONTROLLA(i >= (int)grande, "dopo DONTNEED si leggono zeri\n");
    m[5] = 7;
    CONTROLLA(m[5] == 7, "e si riscrive\n");
    {
        unsigned char v[3] = { 9, 9, 9 };

        CONTROLLA(mincore(m, 3 * 4096, v) == 0 && v[0] == 1,
                  "mincore: la pagina appena toccata e' in RAM (%d)\n", v[0]);
    }
    munmap(m, grande);
    {
        unsigned char v[1];

        CONTROLLA(mincore(m, 4096, v) != 0 && errno == ENOMEM, "mincore dopo munmap: ENOMEM\n");
    }

    /* 3. a private writable file mapping */
    fd = open(nome, O_RDWR | O_CREAT | O_TRUNC, 0644);
    for (i = 0; i < 3 * 4096; i++) { char ch = (char)('A' + i % 26); write(fd, &ch, 1); }
    m = mmap(NULL, 3 * 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0);
    CONTROLLA(m != MAP_FAILED && m[0] == 'A' && m[4096] == (char)('A' + 4096 % 26), "MAP_PRIVATE scrivibile: i byte del file\n");
    memcpy(m + 10, "privato", 7);
    n = mmap(NULL, 3 * 4096, PROT_READ, MAP_SHARED, fd, 0);
    CONTROLLA(n[10] == 'A' + 10, "un'altra mappa dello stesso file non vede la scrittura privata\n");
    {
        char b[8] = { 0 };
        pread(fd, b, 7, 10);
        CONTROLLA(memcmp(b, "privato", 7) != 0, "il file resta com'era (\"%.7s\")\n", b);
    }
    if (fork() == 0) {                     /* the child's copy is its own too */
        m[20] = 'X';
        _exit(m[10] == 'p' ? 0 : 1);
    }
    wait(&st);
    CONTROLLA(st == 0 && m[20] == (char)('A' + 20), "fork: il figlio vede la copia, la sua scrittura resta sua\n");
    CONTROLLA(madvise(m, 4096, MADV_DONTNEED) == 0 && m[10] == 'A' + 10, "DONTNEED riporta i byte del file\n");
    mprotect(m, 3 * 4096, PROT_READ);
    madvise(m + 4096, 4096, MADV_DONTNEED);
    if (fork() == 0) {
        signal(SIGSEGV, SIG_DFL);
        m[4096 + 3] = 'Z';                  /* must die */
        _exit(0);
    }
    wait(&st);
    /* EX-OS still writes -SIG for a death by signal, not Unix's encoding
     * (domande D44): both mean the write was refused */
    CONTROLLA((WIFSIGNALED(st) && WTERMSIG(st) == SIGSEGV) || st == -SIGSEGV,
              "mprotect PROT_READ + DONTNEED: scrivere e' SIGSEGV (stato %d)\n", st);
    munmap(n, 3 * 4096);
    munmap(m, 3 * 4096);
    close(fd);
    /* 4. libc_jdk.c */
    {
        struct sysinfo   si;
        struct mallinfo2 mi;
        double           ca[3] = { -1, -1, -1 };
        char             riga[] = "a,b,,c", *q = riga, buf[64];
        const char      *pz[5];
        int              k = 0, f2, f3;
        off_t            pos = 3;
        void            *grandi[64];

        {   /* /proc/self/maps and /proc/self/stat's startstack, as HotSpot reads them */
            int        fm = open(nome, O_RDONLY), trovato_pila = 0, trovato_anon = 0, trovato_file = 0;
            int        pila_stat = 0, linee = 0;
            char      *an = mmap(0, 3 * 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            char      *fi = fm >= 0 ? mmap(0, 4096, PROT_READ, MAP_PRIVATE, fm, 4096) : MAP_FAILED;
            char       l[512];
            FILE      *mf = fopen("/proc/self/maps", "r");
            unsigned long startstack = 0;
            FILE      *sf = fopen("/proc/self/stat", "r");

            an[0] = 1;
            if (sf) {
                char sb[1024], *z;
                int  campo = 2;

                if (fgets(sb, sizeof sb, sf) && (z = strrchr(sb, ')')) != 0) {
                    for (z++; *z && campo < 28; z++) if (*z == ' ') campo++;
                    startstack = strtoul(z, 0, 10);
                }
                fclose(sf);
            }
            while (mf && fgets(l, sizeof l, mf)) {
                unsigned long da, a, off;
                char          perm[8];

                linee++;
                if (sscanf(l, "%lx-%lx %7s %lx", &da, &a, perm, &off) != 4) continue;
                if (strstr(l, "[stack]") && (unsigned long)&k >= da && (unsigned long)&k < a) trovato_pila = 1;
                if (strstr(l, "[stack]") && startstack >= da && startstack < a) pila_stat = 1;
                if ((unsigned long)an >= da && (unsigned long)an + 3 * 4096 <= a && perm[0] == 'r' && perm[1] == 'w' && perm[3] == 'p')
                    trovato_anon = 1;
                if (fi != MAP_FAILED && (unsigned long)fi >= da && (unsigned long)fi < a && perm[1] == '-' &&
                    off + ((unsigned long)fi - da) == 4096) trovato_file = 1;
            }
            if (mf) fclose(mf);
            CONTROLLA(mf && linee > 3 && trovato_pila, "/proc/self/maps: %d righe, la variabile locale in [stack]\n", linee);
            CONTROLLA(pila_stat, "/proc/self/stat startstack %#lx in [stack]\n", startstack);
            CONTROLLA(trovato_anon, "/proc/self/maps: la mmap anonima rw-p\n");
            CONTROLLA(trovato_file, "/proc/self/maps: la mappa del file, sola lettura, posizione 4096\n");
            munmap(an, 3 * 4096);
            if (fi != MAP_FAILED) munmap(fi, 4096);
            if (fm >= 0) close(fm);
        }
        CONTROLLA(sysinfo(&si) == 0 && si.totalram > 0 && si.mem_unit > 0 && si.procs > 0 && si.uptime > 0,
                  "sysinfo: %lu x %u byte di RAM, %u fili, su da %ld s\n",
                  si.totalram, si.mem_unit, si.procs, si.uptime);
        CONTROLLA(getloadavg(ca, 3) == 3 && ca[0] >= 0 && ca[2] >= 0, "getloadavg: %.2f %.2f %.2f\n", ca[0], ca[1], ca[2]);
        while (k < 5 && (pz[k] = strsep(&q, ",")) != NULL) k++;
        CONTROLLA(k == 4 && !strcmp(pz[0], "a") && !strcmp(pz[2], "") && !strcmp(pz[3], "c"), "strsep: 4 pezzi, uno vuoto\n");
        CONTROLLA(confstr(_CS_PATH, buf, sizeof(buf)) > 1 && strstr(buf, "/bin"), "confstr(_CS_PATH): %s\n", buf);
        f2 = open(nome, O_RDONLY);
        f3 = open("/dev/null", O_WRONLY);
        if (f3 < 0) { char t[300]; snprintf(t, sizeof(t), "%s.copia", nome); f3 = open(t, O_WRONLY | O_CREAT | O_TRUNC, 0644); }
        CONTROLLA(sendfile(f3, f2, &pos, 5000) == 5000 && pos == 5003 && lseek(f2, 0, SEEK_CUR) == 0,
                  "sendfile con posizione: 5000 byte, pos 5003, il descrittore resta a 0\n");
        CONTROLLA(sendfile(f3, f2, NULL, 100000) == 3 * 4096 && lseek(f2, 0, SEEK_CUR) == 3 * 4096,
                  "sendfile senza posizione: tutto il file, fino alla fine\n");
        close(f2); close(f3);
        for (k = 0; k < 64; k++) { grandi[k] = malloc(64 * 1024); memset(grandi[k], 1, 64 * 1024); }
        for (k = 0; k < 64; k += 2) free(grandi[k]);
        mi = mallinfo2();
        CONTROLLA(mi.uordblks >= 32u * 64 * 1024 && mi.fordblks >= 30u * 64 * 1024 && mi.arena >= mi.uordblks,
                  "mallinfo2: %zu in uso, %zu liberi, arena %zu\n", mi.uordblks, mi.fordblks, mi.arena);
        prima = rss_kb();
        malloc_trim(0);
        dopo = rss_kb();
        CONTROLLA(prima - dopo > 1000, "malloc_trim: VmRSS %ld -> %ld kB\n", prima, dopo);
        for (k = 1; k < 64; k += 2) free(grandi[k]);
    }
    printf("MP FINE %s\n", g_no ? "CON ERRORI" : "TUTTO");
    return g_no ? 1 : 0;
}
