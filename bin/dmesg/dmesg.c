/* =============================================================================
 * bin/dmesg/dmesg.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * dmesg — quel che il kernel ha detto (8 ottobre 2026, vuole il kernel 0.242)
 *
 *     dmesg            l'avvio, poi gli ultimi messaggi
 *     dmesg -a         solo l'avvio
 *     dmesg -u         solo gli ultimi
 *     dmesg PAROLA     solo le righe che contengono PAROLA
 *     dmesg -segui     avvisi ed errori man mano che arrivano
 *     dmesg -salva[:S] [FILE]   l'avvio e gli ultimi su disco (0.004)
 *     dmesg -install / -remove  -salva a ogni accensione, in avvio.sh
 *
 * -segui is for a machine that may lose its disk: it asks for nothing after
 * the first round, so it goes on printing when no program can be loaded.
 * tools/dmesg-pc.py keeps it on a telnet session and saves it on the PC.
 *
 * Il kernel tiene due zone (kernel/arch/x86/kprintf.c): i primi 32 KB detti
 * dall'accensione, che non si sovrascrivono, e un anello con gli ultimi 32.
 * Serve su una macchina vera guidata da una sessione di rete, dove lo schermo
 * non si vede e la seriale non c'e': «perche' il driver ha rinunciato» sta
 * scritto qui.
 * ============================================================================= */

#include "libc.h"

/* +0.001 a ogni modifica: `dmesg -version` la stampa. */
EX_VERSIONE("dmesg", "0.004");

#define ZONA 32768

static char g_buf[ZONA + 1];
static char g_prima[ZONA + 1];
static int  g_solo_guai = 0;

/* Stampa la zona, intera o le sole righe con `parola`. Toglie i codici di
 * colore: su un terminale di rete sarebbero rumore. */
static void stampa(int n, const char *parola)
{
    int i = 0;

    while (i < n) {
        char riga[512];
        int  k = 0;

        while (i < n && g_buf[i] != '\n') {
            char c = g_buf[i++];

            if (c == 0x1B) {                    /* ESC [ ... lettera */
                while (i < n && g_buf[i] != '\n' &&
                       !((g_buf[i] >= 'A' && g_buf[i] <= 'Z') ||
                         (g_buf[i] >= 'a' && g_buf[i] <= 'z'))) i++;
                if (i < n && g_buf[i] != '\n') i++;
                continue;
            }
            if (c == '\r') continue;
            if (k < (int)sizeof(riga) - 1) riga[k++] = c;
        }
        if (i < n) i++;                         /* l'a capo */
        riga[k] = 0;
        if (g_solo_guai && !strstr(riga, "[WARN") && !strstr(riga, "[ERR")) continue;
        if (parola == NULL || strstr(riga, parola) != NULL) printf("%s\n", riga);
    }
}

/* (0.004; the user, 3/12/2026: "vedo dei messaggi [WARN], possono essere
 * memorizzati in un log di avvio cosi' che tu li possa analizzare?") the
 * kernel's zones live in RAM and die with the machine: -salva writes them to
 * a file, the previous one kept as FILE.1, so two boots can be compared.
 * stdout goes to the file, so stampa() serves both. */
#define LOG_AVVIO "/boot/avvio.log"

static int salva(const char *file, int attesa)
{
    char vecchio[256];
    int  fd, n;

    if (attesa > 0) sleep((unsigned int)attesa);    /* late drivers have their say */
    snprintf(vecchio, sizeof(vecchio), "%s.1", file);
    unlink(vecchio);
    rename(file, vecchio);
    fd = open(file, O_WRONLY | O_CREAT | O_TRUNC, 0600);   /* root's: addresses, names */
    if (fd < 0) {
        printf("dmesg: non riesco a scrivere %s (errno %d).\n", file, errno);
        return 1;
    }
    fflush(stdout);
    if (dup2(fd, 1) < 0) { close(fd); return 1; }
    close(fd);
    n = klog_leggi(g_buf, ZONA, 0);
    if (n < 0) { printf("dmesg: registro del kernel non leggibile (%d)\n", n); return 1; }
    stampa(n, NULL);
    n = klog_leggi(g_buf, ZONA, 1);
    if (n > 0) {
        printf("----- gli ultimi messaggi -----\n");
        stampa(n, NULL);
    }
    fflush(stdout);
    return 0;
}

/* -install / -remove: the block in /boot/avvio.sh (avvio_blocco, libc), kept
 * by hwconfig when it rewrites the file. '&' and 30 s: the boot does not wait,
 * and what the drivers started with '&' say in their first seconds is in. */
static int installa(int togli)
{
    int rc;

    if (getuid() != 0) { printf("dmesg: -install e -remove solo da root.\n"); return 1; }
    rc = avvio_blocco("dmesg", NULL);
    if (rc == 0 && !togli)
        rc = avvio_blocco("dmesg",
                          "# I messaggi del kernel di questo avvio in /boot/avvio.log (quelli\n"
                          "# dell'avvio prima in avvio.log.1), 30 secondi dopo, in sottofondo.\n"
                          "# `dmesg -remove` toglie questo blocco.\n"
                          "dmesg -salva:30 &\n");
    if (rc < 0) {
        printf("dmesg: non riesco a scrivere /boot/avvio.sh (errno %d).\n", errno);
        return 1;
    }
    printf(togli ? "dmesg: niente piu' registro dell'avvio su disco.\n"
                 : "dmesg: a ogni accensione i messaggi in " LOG_AVVIO " (/boot/avvio.sh).\n");
    return 0;
}

/* The ring is rewritten as it fills, so what is new is what follows the end of
 * the previous reading. */
static void segui(const char *parola)
{
    int prima = 0, n, code, i, trovato;

    g_solo_guai = 1;
    for (;;) {
        n = klog_leggi(g_buf, ZONA, 1);
        if (n < 0) return;
        code = prima < 256 ? prima : 256;
        trovato = 0;                    /* nothing in common: all of it */
        for (i = n - code; code > 0 && i >= 0; i--)
            if (memcmp(g_buf + i, g_prima + prima - code, (size_t)code) == 0) {
                trovato = i + code;
                break;
            }
        memcpy(g_prima, g_buf, (size_t)n);
        prima = n;
        memmove(g_buf, g_buf + trovato, (size_t)(n - trovato));
        stampa(n - trovato, parola);
        fflush(stdout);
        sleep(1);
    }
}

int main(int argc, char **argv)
{
    const char *parola = NULL;
    int avvio = 1, ultimi = 1, segue = 0, i, n;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-install") == 0) return installa(0);
        if (strcmp(argv[i], "-remove") == 0)  return installa(1);
        if (strncmp(argv[i], "-salva", 6) == 0 && (argv[i][6] == 0 || argv[i][6] == ':')) {
            return salva(i + 1 < argc ? argv[i + 1] : LOG_AVVIO,
                         argv[i][6] == ':' ? atoi(argv[i] + 7) : 0);
        }
        if (strcmp(argv[i], "-segui") == 0)  { segue = 1; }
        else if (strcmp(argv[i], "-a") == 0) ultimi = 0;
        else if (strcmp(argv[i], "-u") == 0) avvio = 0;
        else if (argv[i][0] == '-') {
            printf("uso: dmesg [-a | -u | -segui] [PAROLA]\n");
            printf("     dmesg -salva[:SECONDI] [FILE]    dmesg -install | -remove\n");
            printf("  -a      solo quel che il kernel ha detto all'avvio\n");
            printf("  -u      solo gli ultimi messaggi\n");
            printf("  -segui  avvisi ed errori man mano che arrivano\n");
            printf("  PAROLA  solo le righe che la contengono (WARN: gli avvisi)\n");
            printf("  -salva  avvio e ultimi in FILE (" LOG_AVVIO ", il vecchio in .1),\n"
                   "          dopo SECONDI; -install lo fa a ogni accensione\n");
            return 2;
        } else parola = argv[i];
    }

    if (segue) {
        if (klog_leggi(g_buf, ZONA, 1) == -EPERM) {
            printf("dmesg: il registro del kernel e' di root e di chi siede alla console:\n"
                   "       da telnet o ssh, sudo dmesg.\n");
            return 1;
        }
        segui(parola);
        return 1;
    }

    if (avvio) {
        n = klog_leggi(g_buf, ZONA, 0);
        /* kernel 0.367 (debug/bug_PRIV001): root and the console's user */
        if (n == -EPERM) {
            printf("dmesg: il registro del kernel e' di root e di chi siede alla console:\n"
                   "       da telnet o ssh, sudo dmesg.\n");
            return 1;
        }
        if (n < 0) {
            printf("dmesg: il kernel non tiene il registro dei messaggi (%d):\n"
                   "       serve il kernel 0.242 o successivo.\n", n);
            return 1;
        }
        stampa(n, parola);
    }
    if (ultimi) {
        n = klog_leggi(g_buf, ZONA, 1);
        if (n > 0) {
            if (avvio && parola == NULL) printf("----- gli ultimi messaggi -----\n");
            stampa(n, parola);
        }
    }
    return 0;
}
