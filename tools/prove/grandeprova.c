/* tools/prove/grandeprova.c <dir> <GB that must be EFBIG> [fat]: files past
 * 2 and 4 GB (kernel 0.408, listabug K10). Sparse files, a few blocks each.
 * <dir>/host, if there, is 5 GB + 6 bytes made outside, "FUORI\n" at its end.
 * Lines "GR OK <what>" or "GR NO <what>: ...", last "GR FINE <errors>".
 * Leaves <dir>/resta: 5 GB + 6 bytes, "DENTRO" at 5 GB, for who checks the
 * volume from outside. Passes on Linux too. */
#define _GNU_SOURCE
#define _LARGEFILE64_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/stat.h>
#ifndef SEEK_DATA
#define SEEK_DATA 3
#define SEEK_HOLE 4
#endif
#ifndef O_LARGEFILE
#define O_LARGEFILE 0
#endif
#ifdef __exos__
#define fopen64 fopen           /* no O_LARGEFILE there: every file is one */
#endif
#define GB (1024LL * 1024 * 1024)

static int errori;
static void esito(int buono, const char *cosa)
{
    int e = errno;
    if (buono) printf("GR OK %s\n", cosa);
    else { printf("GR NO %s: errno %d\n", cosa, e); errori++; }
    errno = 0;
}
static int c_e(int fd, long long dove, const char *t)      /* t is at `dove`? */
{
    char b[64];
    int  n = (int)strlen(t);
    memset(b, 1, sizeof b);
    return pread64(fd, b, n, dove) == n && memcmp(b, t, n) == 0;
}
static int zeri(int fd, long long dove)
{
    char b[16];
    int  i;
    memset(b, 1, sizeof b);
    if (pread64(fd, b, 16, dove) != 16) return 0;
    for (i = 0; i < 16; i++) if (b[i]) return 0;
    return 1;
}
static long long misura(const char *p) { struct stat64 s; return stat64(p, &s) ? -1 : (long long)s.st_size; }

int main(int c, char **v)
{
    char      p[256], q[256], b[64];
    int       fd, r;
    long long no = c > 2 ? atoll(v[2]) * GB : 0, pag;
    FILE     *f;
    char     *m;

    if (c < 3) return 2;
    snprintf(p, sizeof p, "%s/g", v[1]);
    unlink(p);
    fd = open(p, O_RDWR | O_CREAT | O_TRUNC | O_LARGEFILE, 0644);
    esito(fd >= 0, "open");
    esito(pwrite64(fd, "x", 1, no) == -1 && errno == EFBIG, "pwrite oltre il massimo: EFBIG");
    if (c > 3) {
        esito(pwrite64(fd, "ciao", 4, 0) == 4 && c_e(fd, 0, "ciao"), "i primi byte");
        esito(ftruncate64(fd, no + GB) == -1 && errno == EFBIG, "ftruncate oltre il massimo: EFBIG");
        esito(pread64(fd, b, 4, no + 1) == 0, "pread oltre la fine: 0");
        esito(lseek64(fd, 1, SEEK_DATA) == 1 && lseek64(fd, 0, SEEK_HOLE) == 4, "FAT: tutto dati, il buco e' la fine");
        goto fine;
    }
    esito(ftruncate64(fd, no + GB) == -1 && errno == EFBIG, "ftruncate oltre il massimo: EFBIG");
    esito(misura(p) == 0, "e il file resta vuoto");
    esito(pwrite64(fd, "x", 1, -1) == -1 && errno == EINVAL, "pwrite a -1: EINVAL");
    esito(pwrite64(fd, "tre", 3, 3 * GB) == 3, "pwrite a 3 GB");
    esito(c_e(fd, 3 * GB, "tre") && zeri(fd, GB) && misura(p) == 3 * GB + 3, "si rilegge, prima ci sono zeri, la misura e' giusta");
    esito(lseek64(fd, 4 * GB - 6, SEEK_SET) == 4 * GB - 6, "lseek a 4 GB - 6");
    esito(write(fd, "abcdefghijkl", 12) == 12, "write a cavallo dei 4 GB");
    esito(lseek64(fd, 0, SEEK_CUR) == 4 * GB + 6, "la posizione dopo");
    esito(lseek64(fd, -12, SEEK_END) == 4 * GB - 6 && read(fd, b, 64) == 12 && !memcmp(b, "abcdefghijkl", 12), "read a cavallo, da SEEK_END");
    esito(read(fd, b, 64) == 0, "poi la fine");
    esito(pwrite64(fd, "cinque", 6, 5 * GB) == 6 && c_e(fd, 5 * GB, "cinque"), "pwrite a 5 GB");
    esito(zeri(fd, GB) && zeri(fd, 0), "niente scritto 4 GB piu' in basso");
    esito(misura(p) == 5 * GB + 6, "stat64: 5 GB + 6");
    esito(lseek64(fd, -1, SEEK_SET) == -1 && errno == EINVAL, "lseek a -1: EINVAL");
    if (sizeof(long) == 4) {
        struct stat s;
        lseek64(fd, 7, SEEK_SET);
        esito(lseek(fd, 0, SEEK_END) == -1 && errno == EOVERFLOW, "lseek a 32 bit: EOVERFLOW");
        esito(lseek64(fd, 0, SEEK_CUR) == 7, "e la posizione non si muove");
        esito(stat(p, &s) == -1 && errno == EOVERFLOW, "stat a 32 bit: EOVERFLOW");
    } else esito(lseek(fd, 0, SEEK_END) == (long)(5 * GB + 6), "lseek con un long a 64 bit");
    r = open(p, O_WRONLY | O_APPEND | O_LARGEFILE);
    esito(r >= 0 && write(r, "coda", 4) == 4 && c_e(fd, 5 * GB, "cinquecoda"), "O_APPEND oltre i 4 GB");
    close(r);
    pag = 4 * GB + 4096;
    esito(pwrite64(fd, "mappa", 5, pag) == 5, "una pagina da mappare");
    m = mmap64(0, 8192, PROT_READ, MAP_PRIVATE, fd, pag);
    esito(m != MAP_FAILED && !memcmp(m, "mappa", 5), "mmap in lettura oltre i 4 GB");
    if (m != MAP_FAILED) munmap(m, 8192);
    m = mmap64(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, pag);
    esito(m != MAP_FAILED, "mmap condivisa oltre i 4 GB");
    if (m != MAP_FAILED) {
        m[0] = 'M';
        esito(msync(m, 4096, MS_SYNC) == 0 && c_e(fd, pag, "Mappa"), "msync la scrive nel posto giusto");
        munmap(m, 4096);
    }
    esito(zeri(fd, 4096), "e non 4 GB piu' in basso");
    esito(ftruncate64(fd, 4 * GB + 3) == 0 && misura(p) == 4 * GB + 3 && c_e(fd, 4 * GB - 6, "abcdefghi"), "ftruncate a 4 GB + 3");
    esito(truncate64(p, 5 * GB) == 0 && zeri(fd, 4 * GB + 3) && zeri(fd, 5 * GB - 16), "truncate a 5 GB: zeri, non i dati di prima");
    esito(ftruncate64(fd, 100) == 0 && misura(p) == 100, "e di nuovo a 100");
    /* the holes (K11) */
    m = malloc(65536); memset(m, 7, 65536);
    esito(ftruncate64(fd, 0) == 0 && pwrite64(fd, m, 65536, GB) == 65536 && ftruncate64(fd, 3 * GB) == 0, "64 KB a 1 GB, in un file di 3");
    free(m);
    esito(lseek64(fd, 0, SEEK_DATA) == GB && lseek64(fd, 0, SEEK_CUR) == GB, "SEEK_DATA salta il buco, e la posizione e' li'");
    esito(lseek64(fd, 5, SEEK_HOLE) == 5, "SEEK_HOLE dentro un buco: dov'e'");
    esito(lseek64(fd, GB + 10, SEEK_DATA) == GB + 10, "SEEK_DATA dentro i dati: dov'e'");
    esito(lseek64(fd, GB, SEEK_HOLE) == GB + 65536, "SEEK_HOLE: dopo i 64 KB");
    esito(lseek64(fd, GB + 65536, SEEK_DATA) == -1 && errno == ENXIO, "nessun altro dato: ENXIO");
    esito(lseek64(fd, 3 * GB, SEEK_HOLE) == -1 && errno == ENXIO, "alla fine: ENXIO");
    m = mmap64(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 2 * GB);
    if (m != MAP_FAILED) m[0] = 'x';
    esito(m != MAP_FAILED && lseek64(fd, GB + 65536, SEEK_DATA) == 2 * GB, "una pagina scritta con mmap e' un dato");
    if (m != MAP_FAILED) munmap(m, 4096);
    esito(pwrite64(fd, "fine", 4, 3 * GB - 4) == 4 && lseek64(fd, 3 * GB - 2, SEEK_HOLE) == 3 * GB, "dati fino in fondo: il buco e' la fine");
    ftruncate64(fd, 100);
    close(fd);
    f = fopen64(p, "r+");
    esito(f && fseeko64(f, 5 * GB, SEEK_SET) == 0 && fputs("riga\nseconda\n", f) >= 0 && ftello64(f) == 5 * GB + 13, "fseeko64, fputs, ftello64");
    esito(f && fseeko64(f, -8, SEEK_CUR) == 0 && fgets(b, sizeof b, f) && !strcmp(b, "seconda\n"), "indietro di 8 e fgets");
    esito(f && fseeko64(f, 5 * GB, SEEK_SET) == 0 && getc(f) == 'r' && ftello64(f) == 5 * GB + 1, "getc e ftello64 col buffer pieno");
    if (f) fclose(f);
fine:
    if (c > 3) close(fd);
    esito(unlink(p) == 0, "unlink");
    if (c <= 3) {
        snprintf(q, sizeof q, "%s/host", v[1]);
        if ((fd = open(q, O_RDONLY | O_LARGEFILE)) >= 0) {
            esito(c_e(fd, 5 * GB, "FUORI\n") && misura(q) == 5 * GB + 6, "il file fatto fuori: misura e coda");
            close(fd);
        }
        snprintf(q, sizeof q, "%s/resta", v[1]);
        fd = open(q, O_RDWR | O_CREAT | O_TRUNC | O_LARGEFILE, 0644);
        esito(fd >= 0 && pwrite64(fd, "DENTRO", 6, 5 * GB) == 6 && fsync(fd) == 0 && close(fd) == 0, "il file che resta");
        {   /* the type in the folder's entries: e2fsck outside looks at it */
            char k[300];

            snprintf(q, sizeof q, "%s/cart", v[1]);
            r = mkdir(q, 0755);
            snprintf(q, sizeof q, "%s/col1", v[1]); snprintf(k, sizeof k, "%s/col2", v[1]);
            if (symlink("resta", q) == 0) r |= rename(q, k) != 0 || readlink(k, b, sizeof b) != 5;
            esito(r == 0, "una cartella, un collegamento rinominato");
        }
    }
    printf("GR FINE %d\n", errori);
    return errori != 0;
}
