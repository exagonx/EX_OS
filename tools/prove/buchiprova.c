/* tools/prove/buchiprova.c: the holes munmap leaves are used again by mmap,
 * and big malloc blocks are mappings of their own (kernel 0.395, D64 point 2).
 * Lines: "BU OK <what>" or "BU NO <what>: <why>", last "BU FINE <errors>".
 * Passes on Linux too (the reference). */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/wait.h>

#define MB (1024u * 1024u)
static int errori;

static void esito(int buono, const char *cosa, const char *perche)
{
    if (buono) printf("BU OK %s\n", cosa);
    else { printf("BU NO %s: %s\n", cosa, perche); errori++; }
    fflush(stdout);
}

static char *mappa(size_t n)
{
    void *p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return p == MAP_FAILED ? NULL : (char *)p;
}

int main(void)
{
    char  perche[200];
    char *a, *b, *c, *d, *e;
    int   i, k, rotti;

    /* a hole in the middle is taken by the next mmap that fits */
    a = mappa(MB); b = mappa(MB); c = mappa(MB);
    memset(b, 0x55, MB);
    munmap(b, MB);
    d = mappa(MB);
    snprintf(perche, sizeof(perche), "a %p b %p c %p, poi %p", (void *)a, (void *)b, (void *)c, (void *)d);
    esito(d == b, "mmap riprende il buco di munmap", perche);
    esito(d && d[0] == 0 && d[MB - 1] == 0, "il buco ripreso e' a zero", "non zero");
    munmap(d, MB);
    e = mappa(256 * 1024);
    snprintf(perche, sizeof(perche), "buco %p, preso %p", (void *)b, (void *)e);
    esito(e >= b && e + 256 * 1024 <= b + MB, "un pezzo piu' piccolo sta nel buco", perche);
    munmap(e, 256 * 1024);

    /* fork: the child has its own copy of the space and of its holes */
    {
        pid_t f = fork();
        int   st = 0;

        if (f == 0) {
            char *x = mappa(MB);
            if (x == NULL) _exit(2);
            memset(x, 1, MB);
            _exit(x == b ? 0 : 3);
        }
        waitpid(f, &st, 0);
        d = mappa(MB);
        snprintf(perche, sizeof(perche), "figlio %d, padre %p", WEXITSTATUS(st), (void *)d);
        esito(WIFEXITED(st) && WEXITSTATUS(st) == 0 && d == b && d[0] == 0,
              "fork: il figlio usa il suo buco, quello del padre resta", perche);
        munmap(d, MB);
    }
    munmap(a, MB);
    munmap(c, MB);

    /* 3000 big blocks of 300 KB - 3 MB with small ones in between: without
     * the holes they would climb 4.5 GB, past every 32-bit space */
    {
        void    *vivi[16] = {0};
        uintptr_t prima = (uintptr_t)sbrk(0), dopo;

        rotti = 0;
        for (i = 0; i < 3000; i++) {
            size_t n = 300 * 1024 + (size_t)(rand() % (int)(2700 * 1024));
            k = rand() % 16;
            free(vivi[k]);
            vivi[k] = malloc(n);
            if (vivi[k] == NULL) { rotti++; continue; }
            ((char *)vivi[k])[0] = (char)i;
            ((char *)vivi[k])[n - 1] = (char)i;
            free(malloc(1 + rand() % 2000));
        }
        /* on EX-OS sbrk(0) is heap_end, the top of every mapping */
        dopo = (uintptr_t)sbrk(0);
        snprintf(perche, sizeof(perche), "%d malloc fallite, la cima e' salita di %lu MB",
                 rotti, (unsigned long)((dopo - prima) / MB));
        esito(rotti == 0 && dopo - prima < 256u * MB, "3000 malloc grandi: lo spazio torna", perche);
        for (k = 0; k < 16; k++) free(vivi[k]);
    }

    /* calloc of a big block after a dirty one of the same size: zero */
    {
        char *x = malloc(2 * MB);
        memset(x, 0x77, 2 * MB);
        free(x);
        x = calloc(1, 2 * MB);
        rotti = 0;
        for (i = 0; i < (int)(2 * MB); i += 4093) rotti += x[i] != 0;
        esito(x && rotti == 0 && x[2 * MB - 1] == 0, "calloc grande a zero", "byte non a zero");
        /* realloc of a big block keeps what it held */
        for (i = 0; i < (int)(2 * MB); i += 4096) x[i] = (char)(i >> 12);
        x = realloc(x, 5 * MB);
        rotti = 0;
        for (i = 0; x && i < (int)(2 * MB); i += 4096) rotti += x[i] != (char)(i >> 12);
        esito(x && rotti == 0, "realloc grande tiene il contenuto", "contenuto perso");
        x = realloc(x, 100);
        esito(x && x[0] == 0, "realloc da grande a piccolo", "perso");
        free(x);
    }
    /* memalign of a big block: aligned and freed */
    {
        void *x = NULL;
        esito(posix_memalign(&x, 4096, 3 * MB) == 0 && ((uintptr_t)x & 4095) == 0,
              "posix_memalign grande allineato", "non allineato");
        free(x);
    }
    printf("BU FINE %d\n", errori);
    return errori ? 1 : 0;
}
