/* =============================================================================
 * exwin/bin/exbird/exbird.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * exbird — avvia Exbird, la posta di EX-OS (Thunderbird 161, voce 137)
 *
 *     exbird [argomenti]          apre la posta (-compose, mailto:...)
 *     exbird -dove                dice dove sta, e quanto occupa
 *
 * ! EXBIRD IS A PACKAGE OF THE REPOSITORY, LIKE EXILLA, never in the base
 * system (the user, 30/11/2026): netupdate -install:exbird puts it all in
 * /exwin/app/exbird - the mail program, this launcher, the icons - and
 * writes the Internet line of the start menu; -remove:exbird takes it away.
 * "Thunderbird" is Mozilla's mark: the build has its own name and icons
 * (tools/branding-exos.py), the program file inside stays "thunderbird".
 *
 * What Gecko needs, as in exwin/bin/exilla/exilla.c:
 *   - a writable profile: $HOME/.exbird/profilo;
 *   - EXILLA_FONTS: the fonts of ExWin (the name is widget/exos's);
 *   - -no-remote: no looking for an open copy to hand the arguments to;
 *   - the log in ~/.exbird/thunderbird.log (the one before: .1);
 *   - after an update the profile's compiled scripts are thrown away once
 *     (MOZ_PURGE_CACHES), or the old JavaScript keeps running.
 * ============================================================================= */

#include "libc.h"
#include <pwd.h>
#include "exwin.h"
#include "exdlg.h"

#define VERSIONE_APP "0.002"   /* 0.002: ex_spawn_big - the box and the log (thunderbird is small, libxul.so big) */
EX_VERSIONE("exbird", VERSIONE_APP);

#define PERC_MAX    512
#define MEMORIA_MB  1024u       /* what Thunderbird wants, said in the catalogue too */

/* EXBIRD_DIR moves it: a second disk, the tests */
static char g_dove[PERC_MAX] = "/exwin/app/exbird";
static char g_prog[PERC_MAX] = "/exwin/app/exbird/thunderbird";

/* size and date of the files whose change Gecko does not see by itself */
static void impronta(char *out, size_t max)
{
    static const char *const nomi[] = { "thunderbird", "omni.ja", "libxul.so" };
    char   perc[PERC_MAX + 32];
    size_t n = 0;
    unsigned int i;

    out[0] = '\0';
    for (i = 0; i < sizeof(nomi) / sizeof(nomi[0]) && n + 1 < max; i++) {
        struct stat st;
        int k;

        snprintf(perc, sizeof(perc), "%s/%s", g_dove, nomi[i]);
        if (stat(perc, &st) == 0)
            k = snprintf(out + n, max - n, "%s %lld %lld\n", nomi[i],
                         (long long)st.st_size, (long long)st.st_mtime);
        else
            k = snprintf(out + n, max - n, "%s -\n", nomi[i]);
        if (k < 0) break;
        n += (size_t)k;
    }
}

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

static void dillo(const char *testo)
{
    unsigned int sw = 0, sh = 0;

    printf("exbird: %s\n", testo);
    ex_screen_size(&sw, &sh);
    if (sw != 0) ex_dlg_avviso("Exbird", testo);    /* from the menu there is no console */
}

static int avvia(int argc, char **argv)
{
    static char casa_eb[PERC_MAX], profilo[PERC_MAX];
    static char installata[PERC_MAX + 16], ora[400];
    const char *casa = getenv("HOME");
    char *av[32];
    int   n = 0, i, nuova;
    unsigned int sw = 0, sh = 0;

    if (access(g_prog, F_OK) != 0) {
        dillo("Exbird non e' installato. Da una console, con la rete:   "
              "netupdate -install:exbird");
        return 1;
    }
    ex_screen_size(&sw, &sh);
    if (sw == 0) {
        printf("exbird: la scrivania non e' accesa. Prima:  exwin\n");
        return 1;
    }
    {
        MemInfo mi;

        /* the program manager already asked when the menu line says ram= */
        if (!getenv("EXWIN_RAM_DETTO") &&
            meminfo(&mi) == 0 && mi.total_kb / 1024u < MEMORIA_MB - 100u) {
            char t[260];

            snprintf(t, sizeof(t), "Questa macchina ha %u MB di memoria. Exbird ne vuole "
                     "almeno %u: con meno parte, ma e' lento e puo' fermarsi.",
                     mi.total_kb / 1024u, MEMORIA_MB);
            printf("exbird: %s\n", t);
            if (!ex_dlg_conferma("Exbird", t, "Avvia lo stesso", "Annulla")) return 1;
        }
    }

    /* no HOME, or "/": the user's own home (voce 132, as exilla 0.009) */
    if (!casa || !casa[0] || strcmp(casa, "/") == 0) {
        struct passwd *pw = getpwuid(getuid());

        casa = (pw && pw->pw_dir && pw->pw_dir[0] && strcmp(pw->pw_dir, "/") != 0)
             ? pw->pw_dir : (getuid() == 0 ? "/root" : "/tmp");
        setenv("HOME", casa, 1);
    }
    mkdir(casa, 0700);
    snprintf(casa_eb, sizeof(casa_eb), "%s/.exbird", casa);
    mkdir(casa_eb, 0700);
    snprintf(profilo, sizeof(profilo), "%s/profilo", casa_eb);
    mkdir(profilo, 0700);

    if (!getenv("EXWIN_LOG")) {
        static char log[PERC_MAX + 32], prima[PERC_MAX + 40];

        snprintf(log, sizeof(log), "%s/thunderbird.log", casa_eb);
        snprintf(prima, sizeof(prima), "%s.1", log);
        unlink(prima);
        rename(log, prima);
        setenv("EXWIN_LOG", log, 1);
    }
    snprintf(installata, sizeof(installata), "%s/installato", casa_eb);
    impronta(ora, sizeof(ora));
    nuova = impronta_cambiata(installata, ora);
    if (nuova) {
        printf("exbird: Exbird e' cambiato dall'ultimo avvio: rifa' la cache degli "
               "script (un avvio piu' lento)\n");
        setenv("MOZ_PURGE_CACHES", "1", 1);
    }

    setenv("EXILLA_DIAG", "1", 0);
    setenv("EXILLA_FONTS", "/exwin/font", 0);
    setenv("LANG", "it_IT.UTF-8", 0);

    av[n++] = g_prog;
    av[n++] = (char *)"-no-remote";
    av[n++] = (char *)"-profile";
    av[n++] = profilo;
    for (i = 1; i < argc && n < 31; i++) av[n++] = argv[i];
    av[n] = 0;

    /* the hourglass box stays until the window appears (ex_spawn_program) */
    if (ex_spawn_big(g_prog, av, "Exbird") < 0) {
        dillo("Exbird non parte (memoria insufficiente, o un file rovinato: netupdate -check).");
        return 1;
    }
    if (nuova) impronta_scrivi(installata, ora);
    return 0;
}

int main(int argc, char **argv)
{
    const char *d = getenv("EXBIRD_DIR");

    if (d && d[0] == '/' && strlen(d) + 14 < sizeof(g_dove)) {
        strcpy(g_dove, d);
        snprintf(g_prog, sizeof(g_prog), "%s/thunderbird", d);
    }
    if (argc >= 2 && (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0)) {
        printf("uso: exbird [argomenti]        apre Exbird, la posta (Thunderbird per EX-OS)\n");
        printf("     exbird -compose \"to='a@b',subject='...'\"   una lettera nuova\n");
        printf("     (EXBIRD_DIR=/altro/posto lo cerca li')\n");
        printf("     exbird -dove              dice se e' installato\n");
        printf("     i messaggi: ~/.exbird/thunderbird.log (quello di prima: .1)\n");
        return 0;
    }
    if (argc >= 2 && strcmp(argv[1], "-dove") == 0) {
        struct stat st;
        char x[PERC_MAX + 16];

        snprintf(x, sizeof(x), "%s/libxul.so", g_dove);
        if (access(g_prog, F_OK) == 0 && stat(x, &st) == 0)
            printf("Exbird e' installato in %s (libxul.so: %u MB).\n", g_dove,
                   (unsigned int)(st.st_size / (1024 * 1024)));
        else
            printf("Exbird non e' installato. Si installa con:  netupdate -install:exbird\n");
        return 0;
    }
    return avvia(argc, argv);
}
