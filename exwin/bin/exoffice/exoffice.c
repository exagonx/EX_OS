/* =============================================================================
 * exwin/bin/exoffice/exoffice.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * exoffice — starts ExOffice (LibreOffice for EX-OS)
 *
 *     exoffice [file...]          the Start Center, or the files given
 *     writer|calc|impress|draw|base|math [file...]
 *                                 the same program under another name: that
 *                                 component (the Ufficio entries of the menu)
 *     exoffice -writer ...        the same, by option
 *     exoffice -dove              where it is, and whether it is there
 *
 * ! A PACKAGE OF THE REPOSITORY (netupdate -install:exoffice), all of it in
 * /exwin/app/exoffice: LibreOffice's tree (program/, share/, presets/...),
 * this launcher and its six copies, the icons. netupdate writes the Ufficio
 * group of the Start menu and takes it away with -remove:exoffice. The name
 * and the pictures are ours: "LibreOffice" is The Document Foundation's
 * trademark (the user, 5 December 2026: "Chiamalo ExOffice").
 *
 * ! LIBREOFFICE DOES NOT START BY ITSELF, and these are what it wants:
 *   - SAL_USE_VCLPLUGIN=qt5: the windows through Qt 5 and its exwin platform;
 *   - /exos/qt5/lib in LD_LIBRARY_PATH: libvclplug_qt5lo.so links Qt, whose
 *     libraries are not in the loader's own list (/lib, /exos/lib, /exwin/lib);
 *   - ICU_DATA=/exos/share/icu: without ICU's data there is no collator, and
 *     the Writer window ended in "Unspecified Application Error" (5/12/2026);
 *   - FONTCONFIG_PATH=/exos/fontconfig: the configuration the [fontconfig]
 *     package brings (fontconfig itself looks in /exwin/lib/fontconfig);
 *   - a PROFILE of the user's: -env:UserInstallation=~/.exoffice/profilo;
 *   - a LANGUAGE: the menus follow LC_ALL, LC_MESSAGES, LANG (lingua()).
 *
 * ! THE FIRST START MAKES THE PROFILE, AND MAY ASK TO BE STARTED AGAIN (exit
 * 81, EXITHELPER_NORMAL_RESTART: on Linux the soffice script or oosplash
 * does it). So this runs twice: the front checks and sets the environment,
 * then starts ITSELF with -dentro through ex_spawn_big - the "loading" box
 * at once, and soffice's messages in ~/.exoffice/exoffice.log. The second
 * one, when the profile is new or ExOffice changed since the last start,
 * runs soffice.bin --headless --terminate_after_init until it stops saying
 * 81, then becomes soffice.bin with execv: same pid, so the box (attesa,
 * which watches its child's windows) closes when Writer's window appears.
 * ============================================================================= */

#include "libc.h"
#include <pwd.h>
#include "exwin.h"
#include "exdlg.h"

#define VERSIONE_APP "0.001"   /* 0.001: the first one (5 December 2026) */
EX_VERSIONE("exoffice", VERSIONE_APP);

#define PERC_MAX    512
#define MEMORIA_MB  1024u       /* what LibreOffice wants to be usable */
#define RIPROVE     4           /* starts that may answer 81 in a row */

static char g_dove[PERC_MAX] = "/exwin/app/exoffice";
static char g_soffice[PERC_MAX + 32];
static char g_io[PERC_MAX + 32];

/* the component, from the name it was started with or from -writer... */
static const char *componente(const char *nome)
{
    static const char *const c[] = { "writer", "calc", "impress", "draw", "base", "math" };
    const char *b = strrchr(nome, '/');
    unsigned int i;

    b = b ? b + 1 : nome;
    if (*b == '-') b++;
    for (i = 0; i < sizeof(c) / sizeof(c[0]); i++)
        if (strcmp(b, c[i]) == 0) return c[i];
    return 0;
}

static void dillo(const char *testo)
{
    unsigned int sw = 0, sh = 0;

    printf("exoffice: %s\n", testo);
    ex_screen_size(&sw, &sh);
    if (sw != 0) ex_dlg_avviso("ExOffice", testo);
}

/* size and date of the files whose change means "make the profile again" */
static void impronta(char *out, size_t max)
{
    static const char *const nomi[] = { "program/soffice.bin", "program/libmergedlo.so",
                                        "share/registry/main.xcd" };
    char   perc[PERC_MAX + 48];
    size_t n = 0;
    unsigned int i;

    out[0] = '\0';
    for (i = 0; i < sizeof(nomi) / sizeof(nomi[0]) && n + 1 < max; i++) {
        struct stat st;
        int k;

        snprintf(perc, sizeof(perc), "%s/%s", g_dove, nomi[i]);
        k = stat(perc, &st) == 0
          ? snprintf(out + n, max - n, "%s %lld %lld\n", nomi[i], (long long)st.st_size, (long long)st.st_mtime)
          : snprintf(out + n, max - n, "%s -\n", nomi[i]);
        if (k < 0) break;
        n += (size_t)k;
    }
}

static int letto_uguale(const char *file, const char *ora)
{
    char   prima[600];
    FILE  *f = fopen(file, "r");
    size_t n;

    if (!f) return 0;
    n = fread(prima, 1, sizeof(prima) - 1, f);
    fclose(f);
    prima[n] = '\0';
    return strcmp(prima, ora) == 0;
}

/* -----------------------------------------------------------------------------
 * The second run: the profile if needed, then soffice.bin in its place
 * --------------------------------------------------------------------------- */
static int dentro(int argc, char **argv)
{
    static char profilo[PERC_MAX + 64], segno[PERC_MAX + 32], ora[600];
    const char *casa = getenv("HOME");
    char *av[64];
    int   n = 0, i, giro;

    snprintf(profilo, sizeof(profilo), "-env:UserInstallation=file://%s/.exoffice/profilo", casa);
    snprintf(segno, sizeof(segno), "%s/.exoffice/installata", casa);
    impronta(ora, sizeof(ora));

    if (!letto_uguale(segno, ora)) {
        char *pv[] = { g_soffice, (char *)"--headless", (char *)"--norestore",
                       (char *)"--terminate_after_init", profilo, 0 };

        printf("exoffice: preparo il profilo in %s/.exoffice/profilo\n", casa);
        for (giro = 0; giro < RIPROVE; giro++) {
            int pid = spawn_ex(g_soffice, pv, environ, 0, 0), st = 0;

            if (pid < 0) { printf("exoffice: soffice.bin non parte\n"); return 1; }
            waitpid(pid, &st, 0);
            if (WEXITSTATUS(st) == 0) break;
            if (WEXITSTATUS(st) != 81) {
                printf("exoffice: la preparazione del profilo e' uscita con %d\n", WEXITSTATUS(st));
                return WEXITSTATUS(st);
            }
        }
        {
            FILE *f = fopen(segno, "w");

            if (f) { fputs(ora, f); fclose(f); }
        }
    }

    av[n++] = g_soffice;
    av[n++] = profilo;
    for (i = 1; i < argc && n < 62; i++) {
        const char *c = componente(argv[i]);

        if (strcmp(argv[i], "-dentro") == 0) continue;
        if (c && argv[i][0] == '-') {             /* -writer -> --writer */
            static char opz[16];

            snprintf(opz, sizeof(opz), "--%s", c);
            av[n++] = opz;
            continue;
        }
        av[n++] = argv[i];
    }
    av[n] = 0;
    execv(g_soffice, av);
    printf("exoffice: execv di %s non riuscita (errno %d)\n", g_soffice, errno);
    return 1;
}

/* -----------------------------------------------------------------------------
 * The front: checks, environment, then itself again under the loading box
 * --------------------------------------------------------------------------- */
static void aggiungi_a_lista(const char *var, const char *dir)
{
    const char *v = getenv(var);
    static char nuova[2048];

    if (v && strstr(v, dir)) return;
    if (v && v[0]) snprintf(nuova, sizeof(nuova), "%s:%s", dir, v);
    else           snprintf(nuova, sizeof(nuova), "%s", dir);
    setenv(var, nuova, 1);
}


/* ! THE MENUS' LANGUAGE (built with en-US and it, 5 December 2026):
 * LibreOffice takes it from LC_ALL, LC_MESSAGES, LANG. accesso starts the
 * session with LANG=C.UTF-8, and "C" means English to it - on a system that
 * talks Italian everywhere else. A real locale the user set stays;
 * EXOFFICE_LINGUA beats everything. */
static int lingua_vera(const char *v)
{
    return v && v[0] && strcmp(v, "C") != 0 && strcmp(v, "POSIX") != 0 &&
           strncmp(v, "C.", 2) != 0;
}

static void lingua(void)
{
    const char *l = getenv("EXOFFICE_LINGUA");

    if (l && l[0]) {
        setenv("LC_ALL", l, 1);
        return;
    }
    if (lingua_vera(getenv("LC_ALL")) || lingua_vera(getenv("LC_MESSAGES")) ||
        lingua_vera(getenv("LANG")))
        return;
    unsetenv("LC_ALL");         /* an empty or "C" one would win over LANG */
    unsetenv("LC_MESSAGES");
    setenv("LANG", "it_IT.UTF-8", 1);
}

static int avvia(int argc, char **argv)
{
    static char casa_ex[PERC_MAX], log[PERC_MAX + 32], prima[PERC_MAX + 40];
    const char *casa = getenv("HOME");
    const char *c = componente(argv[0]);
    char *av[64];
    int   n = 0, i;
    unsigned int sw = 0, sh = 0;

    if (access(g_soffice, F_OK) != 0) {
        dillo("ExOffice non e' installato. Da una console, con la rete:   "
              "netupdate -install:exoffice");
        return 1;
    }
    ex_screen_size(&sw, &sh);
    if (sw == 0) {
        printf("exoffice: la scrivania non e' accesa. Prima:  exwin\n");
        return 1;
    }
    {
        MemInfo mi;

        /* (from the menu pm already warned, reading ram= from the entry) */
        if (!getenv("EXWIN_RAM_DETTO") &&
            meminfo(&mi) == 0 && mi.total_kb / 1024u < MEMORIA_MB - 100u) {
            char t[260];

            snprintf(t, sizeof(t), "Questa macchina ha %u MB di memoria. ExOffice ne vuole "
                     "almeno %u: con meno parte, ma e' lento e puo' fermarsi.",
                     mi.total_kb / 1024u, MEMORIA_MB);
            printf("exoffice: %s\n", t);
            if (!ex_dlg_conferma("ExOffice", t, "Avvia lo stesso", "Annulla")) return 1;
        }
    }

    /* no HOME, or "/": the user's own home (as Exilla, voce 132) */
    if (!casa || !casa[0] || strcmp(casa, "/") == 0) {
        struct passwd *pw = getpwuid(getuid());

        casa = (pw && pw->pw_dir && pw->pw_dir[0] && strcmp(pw->pw_dir, "/") != 0)
             ? pw->pw_dir : (getuid() == 0 ? "/root" : "/tmp");
        setenv("HOME", casa, 1);
    }
    mkdir(casa, 0700);
    snprintf(casa_ex, sizeof(casa_ex), "%s/.exoffice", casa);
    mkdir(casa_ex, 0700);

    /* soffice's messages in a file, the previous run's kept as .1 */
    if (!getenv("EXWIN_LOG")) {
        snprintf(log, sizeof(log), "%s/exoffice.log", casa_ex);
        snprintf(prima, sizeof(prima), "%s.1", log);
        unlink(prima);
        rename(log, prima);
        setenv("EXWIN_LOG", log, 1);
    }

    setenv("SAL_USE_VCLPLUGIN", "qt5", 0);
    aggiungi_a_lista("LD_LIBRARY_PATH", "/exos/qt5/lib");
    setenv("ICU_DATA", "/exos/share/icu", 0);
    setenv("FONTCONFIG_PATH", "/exos/fontconfig", 0);
    lingua();

    av[n++] = g_io;
    av[n++] = (char *)"-dentro";
    if (c) {
        static char opz[16];

        snprintf(opz, sizeof(opz), "-%s", c);
        av[n++] = opz;
    }
    for (i = 1; i < argc && n < 62; i++) av[n++] = argv[i];
    av[n] = 0;

    if (ex_spawn_big(g_io, av, "ExOffice") < 0) {
        dillo("ExOffice non parte (memoria insufficiente, o un file rovinato: netupdate -check).");
        return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    {
        const char *d = getenv("EXOFFICE_DIR");

        if (d && d[0] == '/' && strlen(d) + 2 < sizeof(g_dove)) strcpy(g_dove, d);
    }
    snprintf(g_soffice, sizeof(g_soffice), "%s/program/soffice.bin", g_dove);
    snprintf(g_io, sizeof(g_io), "%s/exoffice", g_dove);

    if (argc >= 2 && (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0)) {
        printf("uso: exoffice [file...]              ExOffice (LibreOffice per EX-OS)\n");
        printf("     exoffice -writer|-calc|-impress|-draw|-base|-math [file...]\n");
        printf("     (writer, calc... nella sua cartella fanno lo stesso)\n");
        printf("     exoffice -dove                  dice se e' installato\n");
        printf("     i messaggi: ~/.exoffice/exoffice.log (quello di prima: .1)\n");
        printf("     EXOFFICE_DIR=/altro/posto lo cerca li'\n");
        printf("     EXOFFICE_LINGUA=en_US.UTF-8 l'interfaccia in un'altra lingua\n");
        return 0;
    }
    if (argc >= 2 && strcmp(argv[1], "-dove") == 0) {
        if (access(g_soffice, F_OK) == 0)
            printf("ExOffice e' installato in %s.\n", g_dove);
        else
            printf("ExOffice non e' installato. Si installa con:  netupdate -install:exoffice\n");
        return 0;
    }
    if (argc >= 2 && strcmp(argv[1], "-dentro") == 0) return dentro(argc, argv);
    return avvia(argc, argv);
}
