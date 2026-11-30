/* =============================================================================
 * exwin/bin/exilla/exilla.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * exilla — avvia Exilla (Firefox per EX-OS)
 *
 *     exilla [indirizzo]          apre il navigatore, se c'e' con quella pagina
 *     exilla -dove                dice dove sta, e quanto occupa
 *
 * ! EXILLA E' UN PACCHETTO DEL REPOSITORY, E QUESTO PROGRAMMA NE FA PARTE.
 * Si installa come il compilatore:   netupdate -install:exilla   e finisce
 * tutta in /exwin/app/exilla - il navigatore, questo lanciatore, le icone.
 * La voce nel menu di avvio (categoria Internet) la scrive netupdate, che la
 * toglie con -remove:exilla. Fino al 9 ottobre 2026 questo programma stava nel
 * sistema di base e copiava Exilla da una chiavetta: due strade per installare
 * la stessa cosa, e una sola delle due la conosceva il registro.
 *
 * ! FIREFOX NON SI LANCIA DA SOLO, e sono quattro cose da ricordare:
 *   - PIU' PROCESSI, COME SU LINUX (23 November 2026, 0.008, voce 115):
 *     the kernel 0.358 has unix pairs, SCM_RIGHTS and memory that is a
 *     descriptor, which is what Gecko's IPC asks. Until 0.007 this launcher
 *     set MOZ_FORCE_DISABLE_E10S=1, and in one process Firefox closed on
 *     unsplash.com (a Firefox bug of that mode, voce 113). EXILLA_UN_PROCESSO=1
 *     goes back to one process, if something goes wrong;
 *   - un PROFILO scrivibile, che e' di chi usa la macchina: $HOME/.exilla;
 *   - EXILLA_FONTS: dove stanno i caratteri (quelli di ExWin);
 *   - -no-remote: non cercare un Firefox gia' aperto a cui passare la pagina.
 * Sbagliarne una da' una finestra che non si apre e nessun messaggio.
 *
 * ! FIREFOX SCRIVE IN ~/.exilla/firefox.log (24 October 2026, 0.006), not on
 * the text console: there nobody reads it, it is slow to scroll, and on the
 * real machine its messages could only be photographed. The previous run's
 * log stays as firefox.log.1, so after a crash and a restart it is still
 * there. EXILLA_DIAG=1 (the window diary of widget/exos) is on by default:
 * in a file it costs nothing. Read it over telnet with `cat`; EXWIN_LOG set
 * by hand (even empty) wins. The log is written by attesa 0.005 and later.
 *
 * ! AFTER AN UPDATE OF EXILLA THE PROFILE'S SCRIPT CACHE IS THROWN AWAY
 * (17 November 2026, 0.007, voce 73). The profile keeps the browser's
 * JavaScript already compiled (startupCache/scriptCache*.bin), and Firefox
 * drops it only when the build number INSIDE the firefox program changes.
 * An update of omni.ja alone keeps that number, so Firefox kept running the
 * old code: the Tabbrowser fix of 17/11 was installed on the test PC and the
 * first tab stayed dead. So this launcher remembers size and date of firefox
 * and of the two omni.ja in ~/.exilla/installata, and when they change it
 * starts Firefox once with MOZ_PURGE_CACHES=1. One slow start after each
 * update, not at every start (a .purgecaches file would do that).
 * ============================================================================= */

#include "libc.h"
#include <pwd.h>
#include "exwin.h"
#include "exdlg.h"

#define VERSIONE_APP "0.010"   /* 0.010: ex_spawn_big - the box and firefox.log again (since the shared libraries firefox is 460 KB, under the 8 MB of ex_spawn_program); 0.009: no HOME = the user's home from getpwuid, not "/" */
EX_VERSIONE("exilla", VERSIONE_APP);

#define PERC_MAX    512
#define MEMORIA_MB  2048u       /* quanta memoria vuole Firefox */

/* Dove sta. EXILLA_DIR la sposta: per chi ha il disco di sistema pieno e un
 * secondo disco montato, e per le prove. */
static char g_dove[PERC_MAX]    = "/exwin/app/exilla";
static char g_firefox[PERC_MAX] = "/exwin/app/exilla/firefox";
#define DOVE    g_dove
#define FIREFOX g_firefox

/* -----------------------------------------------------------------------------
 * Which Exilla is installed: size and date of the files whose change Firefox
 * does not see by itself (see the head of this file).
 * --------------------------------------------------------------------------- */
static void impronta(char *out, size_t max)
{
    static const char *const nomi[] = { "firefox", "omni.ja", "browser/omni.ja" };
    char   perc[PERC_MAX + 32];
    size_t n = 0;
    unsigned int i;

    out[0] = '\0';
    for (i = 0; i < sizeof(nomi) / sizeof(nomi[0]) && n + 1 < max; i++) {
        struct stat st;
        int k;

        snprintf(perc, sizeof(perc), "%s/%s", DOVE, nomi[i]);
        if (stat(perc, &st) == 0)
            k = snprintf(out + n, max - n, "%s %lld %lld\n", nomi[i],
                         (long long)st.st_size, (long long)st.st_mtime);
        else
            k = snprintf(out + n, max - n, "%s -\n", nomi[i]);
        if (k < 0) break;
        n += (size_t)k;
    }
}

/* 1 if what was written in `file` is not `ora` (missing file included) */
static int impronta_cambiata(const char *file, const char *ora)
{
    char  prima[400];
    FILE *f = fopen(file, "r");
    size_t n;

    if (!f) return 1;
    n = fread(prima, 1, sizeof(prima) - 1, f);
    fclose(f);
    prima[n] = '\0';
    return strcmp(prima, ora) != 0;
}

static void impronta_scrivi(const char *file, const char *ora)
{
    FILE *f = fopen(file, "w");

    if (!f) return;
    fputs(ora, f);
    fclose(f);
}

/* -----------------------------------------------------------------------------
 * L'avvio
 * --------------------------------------------------------------------------- */
static void dillo(const char *testo)
{
    unsigned int sw = 0, sh = 0;

    printf("exilla: %s\n", testo);
    ex_screen_size(&sw, &sh);
    if (sw != 0) ex_dlg_avviso("Exilla", testo);    /* dal menu non c'e' una console */
}

static int avvia(int argc, char **argv)
{
    static char profilo[PERC_MAX], casa_exilla[PERC_MAX];
    static char installata[PERC_MAX + 16], ora[400];
    int   nuova;
    const char *casa = getenv("HOME");
    char *av[16];
    int   n = 0, i;
    unsigned int sw = 0, sh = 0;

    if (access(FIREFOX, F_OK) != 0) {
        dillo("Exilla non e' installata. Da una console, con la rete:   "
              "netupdate -install:exilla");
        return 1;
    }
    ex_screen_size(&sw, &sh);
    if (sw == 0) {
        printf("exilla: la scrivania non e' accesa. Prima:  exwin\n");
        return 1;
    }

    /* ! FIREFOX VUOLE DUE GIGABYTE, E CHI NE HA MENO LO DEVE SAPERE PRIMA
     * (l'utente, 9 ottobre 2026: «un avviso per i programmi che richiedono
     * piu' RAM di quanta ce n'e' fisicamente»). Non si rifiuta di partire:
     * con lo scambio su disco puo' anche andare, piano - ma lento e
     * instabile senza un perche' e' peggio di una domanda. La soglia sta un
     * po' sotto i 2048 MB: una macchina «da 2 GB» ne dichiara qualcuno in
     * meno, fra BIOS e video. Un avviso per tutti i programmi, col numero
     * scritto nel catalogo, e' @AVVISO-MEMORIA in in_lavorazione.txt. */
    {
        MemInfo mi;

        /* (chi parte dal menu e' gia' stato avvisato dal program manager,
         * che legge «ram=2048» dalla voce: non lo si chiede due volte) */
        if (!getenv("EXWIN_RAM_DETTO") &&
            meminfo(&mi) == 0 && mi.total_kb / 1024u < MEMORIA_MB - 200u) {
            char t[260];

            snprintf(t, sizeof(t), "Questa macchina ha %u MB di memoria. Exilla (Firefox) ne "
                     "vuole almeno %u: con meno parte, ma e' lenta e puo' fermarsi.",
                     mi.total_kb / 1024u, MEMORIA_MB);
            printf("exilla: %s\n", t);
            if (!ex_dlg_conferma("Exilla", t, "Avvia lo stesso", "Annulla")) return 1;
        }
    }

    /* ! A USER WITHOUT HOME GOT "/" (voce 132): the profile and everything
     * Firefox makes beside it (~/.cache, ~/.local) in the root of the disk.
     * Now the user's own home, from /boot/utenti (getpwuid: root /root, the
     * others /home/<name>). */
    if (!casa || !casa[0] || strcmp(casa, "/") == 0) {
        struct passwd *pw = getpwuid(getuid());

        casa = (pw && pw->pw_dir && pw->pw_dir[0] && strcmp(pw->pw_dir, "/") != 0)
             ? pw->pw_dir : (getuid() == 0 ? "/root" : "/tmp");
        setenv("HOME", casa, 1);
    }
    mkdir(casa, 0700);
    snprintf(casa_exilla, sizeof(casa_exilla), "%s/.exilla", casa);
    mkdir(casa_exilla, 0700);
    snprintf(profilo, sizeof(profilo), "%s/.exilla/profilo", casa);
    mkdir(profilo, 0700);

    if (!getenv("EXWIN_LOG")) {
        static char log[300], prima[310];

        snprintf(log, sizeof(log), "%s/.exilla/firefox.log", casa);
        snprintf(prima, sizeof(prima), "%s.1", log);
        unlink(prima);
        rename(log, prima);
        setenv("EXWIN_LOG", log, 1);
    }
    /* a different Exilla since the last start: the profile's compiled
     * scripts are the old ones (see the head of this file) */
    snprintf(installata, sizeof(installata), "%s/.exilla/installata", casa);
    impronta(ora, sizeof(ora));
    nuova = impronta_cambiata(installata, ora);
    if (nuova) {
        printf("exilla: Exilla e' cambiata dall'ultimo avvio: Firefox rifa' la "
               "cache degli script (un avvio piu' lento)\n");
        setenv("MOZ_PURGE_CACHES", "1", 1);
    }

    setenv("EXILLA_DIAG", "1", 0);
    /* more processes unless asked otherwise (see the head of this file) */
    {
        const char *uno = getenv("EXILLA_UN_PROCESSO");

        if (uno && strcmp(uno, "1") == 0) setenv("MOZ_FORCE_DISABLE_E10S", "1", 1);
        else                              unsetenv("MOZ_FORCE_DISABLE_E10S");
    }
    setenv("EXILLA_FONTS", "/exwin/font", 0);
    setenv("LANG", "it_IT.UTF-8", 0);

    av[n++] = (char *)FIREFOX;
    av[n++] = (char *)"-no-remote";
    av[n++] = (char *)"-profile";
    av[n++] = profilo;
    for (i = 1; i < argc && n < 15; i++) av[n++] = argv[i];
    av[n] = 0;

    /* Firefox parte come processo suo, con l'ambiente preparato qui sopra, e
     * questo programma ha finito: e' una porta, non un guardiano.
     * ! Through ex_spawn_program (17 October 2026): firefox is hundreds of
     * megabytes, so the "loading, please wait" box with the hourglass shows
     * at once and stays until Firefox's window appears. */
    if (ex_spawn_big(FIREFOX, av, "Exilla") < 0) {
        dillo("Firefox non parte (memoria insufficiente, o il file e' rovinato: netupdate -check).");
        return 1;
    }
    if (nuova) impronta_scrivi(installata, ora);
    return 0;
}

int main(int argc, char **argv)
{
    {
        const char *d = getenv("EXILLA_DIR");

        if (d && d[0] == '/' && strlen(d) + 10 < sizeof(g_dove)) {
            strcpy(g_dove, d);
            snprintf(g_firefox, sizeof(g_firefox), "%s/firefox", d);
        }
    }

    if (argc >= 2 && (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0)) {
        printf("uso: exilla [indirizzo]        apre Exilla (Firefox per EX-OS)\n");
        printf("     (EXILLA_DIR=/altro/posto la cerca li')\n");
        printf("     exilla -dove              dice se e' installata\n");
        printf("     i messaggi di Firefox: ~/.exilla/firefox.log (quello di prima: .1)\n");
        return 0;
    }
    if (argc >= 2 && strcmp(argv[1], "-dove") == 0) {
        struct stat st;

        if (stat(FIREFOX, &st) == 0)
            printf("Exilla e' installata in %s (firefox: %u MB).\n", DOVE,
                   (unsigned int)(st.st_size / (1024 * 1024)));
        else
            printf("Exilla non e' installata. Si installa con:  netupdate -install:exilla\n");
        return 0;
    }
    return avvia(argc, argv);
}
