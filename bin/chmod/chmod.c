/* =============================================================================
 * bin/chmod/chmod.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * chmod e chown — governare i permessi dalla riga di comando
 *
 *     chmod 755 file [file...]      cambia i permessi
 *     chown mario file [file...]    cambia il proprietario (solo root)
 *     chown 1000 file              ... anche per numero
 *     chown mario:mario file       proprietario e gruppo
 *     chown mario: file            mario e il suo gruppo
 *     chown :mario file            solo il gruppo
 *
 * ! UN BINARIO CON DUE NOMI, come id/whoami: guarda argv[0]. Le due funzioni
 * condividono la lettura di /boot/utenti e il ciclo sui file; separarle
 * vorrebbe dire due copie che divergono al primo cambiamento.
 *
 * ! ESISTONO PERCHE' SENZA NON C'ERA MODO DI SISTEMARE UN PERMESSO A MANO.
 * chmod e chown erano chiamate di libreria e basta: un file con i bit
 * sbagliati — e su un disco installato prima del 17 agosto 2026 sono tutti i
 * programmi — non si poteva rimettere a posto senza scrivere un programma
 * apposta. Un sistema di permessi senza gli attrezzi per governarli e' un
 * sistema in cui il primo errore e' definitivo.
 * ============================================================================= */

#include "libc.h"
#include <pwd.h>
#include <grp.h>

/* +0.001 a ogni modifica: `chmod -version` la stampa. Vedi EX_VERSIONE in libc.h. */
EX_VERSIONE("chmod", "0.002");   /* 0.002: chown utente:gruppo, utente:, :gruppo (14/12/2026); il gruppo non diventa piu' l'uid */

/* A name or a number: 1 and *out when found. Names through the libc, which
 * reads /boot/utenti (nome:uid:gid - every user has a group of the same
 * name); a number is taken as it is (a volume just mounted may carry uids
 * no file here knows). */
static int tutto_cifre(const char *s)
{
    if (!*s) return 0;
    for (; *s; s++) if (*s < '0' || *s > '9') return 0;
    return 1;
}

static int utente_di(const char *nome, unsigned int *uid, unsigned int *gid)
{
    struct passwd *pw = getpwnam(nome);

    if (pw) { *uid = (unsigned int)pw->pw_uid; if (gid) *gid = (unsigned int)pw->pw_gid; return 1; }
    if (!tutto_cifre(nome)) return 0;
    *uid = (unsigned int)atoi(nome);
    if (gid) {
        struct passwd *q = getpwuid((uid_t)*uid);

        *gid = q ? (unsigned int)q->pw_gid : *uid;
    }
    return 1;
}

static int gruppo_di(const char *nome, unsigned int *gid)
{
    struct group *gr = getgrnam(nome);

    if (gr) { *gid = (unsigned int)gr->gr_gid; return 1; }
    if (!tutto_cifre(nome)) return 0;
    *gid = (unsigned int)atoi(nome);
    return 1;
}

/* Un numero in base otto. Rende -1 se non lo e'.
 *
 * ! BASE OTTO E NON DIECI, ed e' la convenzione di ogni Unix: i permessi sono
 * tre gruppi da tre bit, e in ottale ogni cifra e' esattamente un gruppo.
 * `755` letto in decimale sarebbe 0o1363, cioe' bit sparsi a caso. */
static int ottale(const char *s)
{
    int v = 0;

    if (!s || !*s) return -1;
    for (; *s; s++) {
        if (*s < '0' || *s > '7') return -1;
        v = v * 8 + (*s - '0');
    }
    return v;
}

static void uso(const char *chi)
{
    printf("uso: %s ", chi);
    if (strcmp(chi, "chown") == 0) {
        printf("<utente>[:[gruppo]] | :<gruppo> <file> [file...]\n\n");
        printf("  mario         il proprietario, il gruppo resta\n");
        printf("  mario:staff   proprietario e gruppo\n");
        printf("  mario:        mario e il suo gruppo\n");
        printf("  :staff        solo il gruppo\n");
        printf("Nomi o numeri (uid, gid).\n\n");
        printf("Cambia il proprietario. SOLO root: se un utente potesse\n");
        printf("regalare i propri file potrebbe anche prendersi quelli\n");
        printf("che trova.\n");
    } else {
        printf("<permessi in ottale> <file> [file...]\n\n");
        printf("  755   il padrone tutto, gli altri leggono ed eseguono\n");
        printf("  644   il padrone legge e scrive, gli altri leggono\n");
        printf("  600   solo il padrone\n\n");
        printf("Lo puo' fare il PROPRIETARIO, non solo root: cambiare i\n");
        printf("propri permessi non toglie niente a nessuno.\n");
    }
    printf("\nSu FAT e ISO 9660 i permessi non esistono: chmod non fa\n");
    printf("niente e chown lo dice invece di fingere.\n");
}

int main(int argc, char **argv)
{
    const char *chi = argv[0] ? argv[0] : "chmod";
    int  e_chown, i, errori = 0, valore = 0;
    unsigned int uid = 0xFFFFFFFFu, gid = 0xFFFFFFFFu;   /* ~0: unchanged */

    {
        const char *s;
        for (s = chi; *s; s++) if (*s == '/') chi = s + 1;
    }
    e_chown = (strcmp(chi, "chown") == 0);

    if (argc < 3) { uso(chi); return 1; }

    if (e_chown) {
        /* (14/12/2026, on the .253: "chown graziano:graziano" answered
         * "utente sconosciuto" - the whole text was taken as a user's name;
         * and a bare user set the group to the uid's number) */
        char  spec[256], *due;

        strncpy(spec, argv[1], sizeof(spec) - 1);
        spec[sizeof(spec) - 1] = 0;
        due = strchr(spec, ':');
        if (due) *due++ = 0;
        if (spec[0] && !utente_di(spec, &uid, (due && !*due) ? &gid : 0)) {
            printf("chown: utente sconosciuto: %s\n", spec);
            return 1;
        }
        if (due && *due && !gruppo_di(due, &gid)) {
            printf("chown: gruppo sconosciuto: %s\n", due);
            return 1;
        }
        if (!spec[0] && !(due && *due)) { uso(chi); return 1; }
    } else {
        valore = ottale(argv[1]);
        if (valore < 0) {
            printf("chmod: '%s' non e' un numero in base otto.\n", argv[1]);
            printf("       I permessi si scrivono cosi': 755, 644, 600.\n");
            return 1;
        }
    }

    for (i = 2; i < argc; i++) {
        int r;

        if (e_chown) {
            /* what is not given stays: the kernel's chown by path takes no
             * -1, so the file's own values are read first */
            unsigned int u = uid, g = gid;
            struct stat  st;

            if ((u == 0xFFFFFFFFu || g == 0xFFFFFFFFu) && stat(argv[i], &st) == 0) {
                if (u == 0xFFFFFFFFu) u = (unsigned int)st.st_uid;
                if (g == 0xFFFFFFFFu) g = (unsigned int)st.st_gid;
            }
            r = (u == 0xFFFFFFFFu || g == 0xFFFFFFFFu) ? (errno = ENOENT, -1) : chown(argv[i], u, g);
        } else
            r = chmod(argv[i], (unsigned int)valore);

        if (r != 0) {
            /* ! IL MOTIVO SI DICE PER ESTESO. «operazione non riuscita» su un
             * permesso lascia chi legge a indovinare fra «non sono io il
             * padrone», «il file non c'e'» e «questo volume non ha i
             * permessi»: sono tre rimedi diversi. */
            printf("%s: %s: %s\n", chi, argv[i], strerror(errno));
            if (errno == ENOSYS)
                printf("      (questo volume non ha i proprietari: e' FAT o un CD)\n");
            errori++;
        }
    }

    return errori ? 1 : 0;
}
