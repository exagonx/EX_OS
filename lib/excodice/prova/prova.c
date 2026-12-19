/* lib/excodice/prova/prova.c - host test of excodice: index and colours of the samples
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "interno.h"
#include "fcntl.h"
#include "unistd.h"
#include "sys/stat.h"

long lseek(int fd, long off, int da);
int __exos_stat3(const char *p, struct stat *st)
{
    int fd = open(p, O_RDONLY);
    long n;

    if (fd < 0) return -1;
    n = lseek(fd, 0, 2);
    close(fd);
    if (n < 0) return -1;
    memset(st, 0, sizeof(*st));
    st->st_mode = S_IFREG | 0644;
    st->st_size = n;
    return 0;
}
unsigned int ex_textarea_line_count(ExWindow a) { (void)a; return 0; }
const char *ex_textarea_line(ExWindow a, unsigned int i) { (void)a; (void)i; return ""; }

static const char *SPECIE[] = { "?", "funzione", "prototipo", "variabile", "puntatore",
                                "classe", "tipo", "costante", "campo", "macro" };

int main(int argc, char **argv)
{
    static char buf[1 << 22];
    static char *righe[65536];
    unsigned int n = 0, i;
    int fd, l, lingua, colori = argc > 2;
    long letti;
    ExcIndice *ix = excodice_indice_nuovo();
    ExcColora c;
    unsigned int stato = 0;

    fd = open(argv[1], O_RDONLY);
    if (fd < 0) return 1;
    letti = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    buf[letti] = 0;
    for (char *p = buf; *p && n < 65536; ) {
        char *e = strchr(p, '\n');
        righe[n++] = p;
        if (!e) break;
        *e = 0;
        p = e + 1;
    }
    lingua = excodice_lingua(argv[1]);
    l = excodice_indice_righe(ix, lingua, (const char *const *)righe, n, argc > 3 ? argv[3] : "inc");
    printf("== %s: %s, %d nomi, %u parole\n", argv[1], excodice_lingua_nome(lingua), l, indice_parole_n(ix));
    for (i = 0; i < excodice_indice_n(ix); i++) {
        const ExcSimbolo *s = excodice_indice_voce(ix, i);
        if (s->esterno && strcmp(s->file, "(lingua)") == 0) continue;
        printf("  %-9s %-14s r%-3u-%-3u %s%s%s tipo[%s] firma[%s] padre[%s] amb%u\n",
               SPECIE[s->specie], s->nome, s->riga + 1, s->riga_fine + 1,
               s->locale ? "L" : "", s->esterno ? "E:" : "", s->esterno ? s->file : "",
               s->tipo, s->firma, s->padre, s->ambito);
    }
    if (!colori) { excodice_indice_libera(ix); return 0; }
    c.lingua = lingua;
    c.ix = ix;
    for (i = 0; i < n; i++) {
        static unsigned char ruoli[65536];
        unsigned int k, m = (unsigned int)strlen(righe[i]);
        memset(ruoli, 0, sizeof(ruoli));
        stato = excodice_colora(&c, righe[i], ruoli, stato);
        printf("%3u %s\n    ", i + 1, righe[i]);
        for (k = 0; k < m; k++) putchar(".KTSNCPFsVOGAk"[ruoli[k] < 14 ? ruoli[k] : 0]);
        printf("  st=%02x\n", stato);
    }
    excodice_indice_libera(ix);
    return 0;
}
