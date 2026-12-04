/* =============================================================================
 * bin/ln/ln.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * =============================================================================
 *
 * Links (kernel 0.382, voce 144 - the user's choice: real links):
 *
 *   ln bersaglio [nome]        a hard link: a second name for the file
 *   ln -s bersaglio [nome]     a symbolic link: nome holds the text bersaglio
 *   -f                         an existing nome is replaced
 *
 * Without nome, or when nome is a folder, the link takes bersaglio's last
 * name inside it. Only on ext2/ext4 (FAT and the CD have no links); a hard
 * link only on the same volume and never to a folder.
 * ! THE TARGET OF -s IS TEXT: written as given, relative to the LINK's
 * folder - "ln -s ../lib/x /disk/a/y" points at /disk/lib/x - as on Unix.
 * ============================================================================= */
#include "libc.h"

EX_VERSIONE("ln", "0.001");

static const char *ultimo_nome(const char *p)
{
    const char *u = p, *q;
    size_t      l = strlen(p);

    while (l > 1 && p[l - 1] == '/') l--;
    for (q = p; q < p + l; q++) if (*q == '/' && q + 1 < p + l) u = q + 1;
    return u;
}

int main(int argc, char **argv)
{
    int         i = 1, simbolico = 0, forza = 0, r;
    const char *bersaglio, *nome;
    char        dentro[320];
    struct stat st;

    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        const char *o = argv[i] + 1;

        if (strcmp(argv[i], "--") == 0) { i++; break; }
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("uso: ln [-s] [-f] bersaglio [nome]\n");
            printf("     senza -s un collegamento fisico (un altro nome dello stesso file,\n");
            printf("     stesso disco, non una cartella); -s un collegamento simbolico\n");
            printf("     -f  sostituisce nome se c'e' gia'\n");
            printf("Il bersaglio di -s e' testo, relativo alla cartella del collegamento.\n");
            return 0;
        }
        for (; *o; o++) {
            if (*o == 's') simbolico = 1;
            else if (*o == 'f') forza = 1;
            else { printf("ln: opzione sconosciuta -%c (ln -h)\n", *o); return 1; }
        }
    }
    if (i >= argc || argc - i > 2) { printf("uso: ln [-s] [-f] bersaglio [nome]\n"); return 1; }
    bersaglio = argv[i];
    nome = i + 1 < argc ? argv[i + 1] : ultimo_nome(bersaglio);

    /* a folder (followed: "ln -s x cartella-link" goes inside, as GNU ln) */
    if (stat(nome, &st) == 0 && S_ISDIR(st.st_mode)) {
        size_t l = strlen(nome);

        snprintf(dentro, sizeof(dentro), "%s%s%s", nome,
                 l && nome[l - 1] == '/' ? "" : "/", ultimo_nome(bersaglio));
        nome = dentro;
    }
    if (forza && lstat(nome, &st) == 0) {
        if (S_ISDIR(st.st_mode)) { printf("ln: %s e' una cartella\n", nome); return 1; }
        if (unlink(nome) != 0) { printf("ln: non tolgo %s: %s\n", nome, strerror(errno)); return 1; }
    }
    r = simbolico ? symlink(bersaglio, nome) : link(bersaglio, nome);
    if (r != 0) {
        int e = errno;

        printf("ln: %s -> %s: %s", nome, bersaglio, strerror(e));
        if (e == EPERM) printf(" (FAT e CD non hanno collegamenti%s)", simbolico ? "" : "; e mai a una cartella");
        if (e == EXDEV) printf(" (un collegamento fisico resta sullo stesso disco: ln -s)");
        if (e == ENOSYS) printf(" (serve il kernel 0.382)");
        printf("\n");
        return 1;
    }
    return 0;
}
