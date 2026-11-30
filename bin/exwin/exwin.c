/* =============================================================================
 * bin/exwin/exwin.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * exwin — accende l'interfaccia grafica
 *
 *     exwin            server e scrivania sulla prossima console
 *     exwin -c 2       su una console scelta
 *     exwin -s FILE    con un'immagine di sfondo
 *
 * ! QUESTO STA IN /bin E NON IN /exwin/bin, e non e' una svista. Lo si digita
 * da una shell, prima che la grafica esista: metterlo insieme alle
 * applicazioni grafiche vorrebbe dire cercarlo dove si arriva solo dopo
 * averlo eseguito.
 *
 * ! LA GRAFICA NASCE SU UN'ALTRA CONSOLE, ed e' tutta la ragione di questo
 * comando. La shell da cui si digita resta viva sulla sua: con Alt+Fn si passa
 * dall'una all'altra, e se il server muore si torna al prompt invece che a uno
 * schermo fermo. Avviare il server sulla PROPRIA console vorrebbe dire due
 * programmi che si contendono lo schermo e la tastiera.
 * ============================================================================= */

#include "libc.h"

/* +0.001 a ogni modifica: `exwin -version` la stampa. Vedi EX_VERSIONE in libc.h. */
EX_VERSIONE("exwin", "0.003");

/* ! I PERCORSI SI CERCANO IN DUE POSTI. Su un sistema installato l'albero sta
 * nella radice; avviando dal CD sta sotto /cdrom. Cercare solo il primo
 * vorrebbe dire un comando che non funziona proprio quando si prova il CD. */
static const char *trova(const char *a, const char *b)
{
    if (access(a, 0) == 0) return a;
    if (access(b, 0) == 0) return b;
    return 0;
}

/* =============================================================================
 * ! CHI ASPETTA E' UNA COPIA DI QUESTO PROGRAMMA, non questo programma.
 *
 * Aspettare dentro main() vorrebbe dire tenere occupata la shell da cui si e'
 * digitato `exwin` per tutto il tempo in cui la grafica gira: con Alt+F1 si
 * tornerebbe a una console che non risponde.
 *
 * Non c'e' fork() in EX-OS — c'e' spawn — quindi si lancia una copia di se'
 * con `--attendi <console>`: quella non apre niente, guarda, e quando la
 * grafica finisce riporta lo schermo dov'era. Il padre torna subito al prompt.
 *
 * ! E IL RAMO SI GUARDA PRIMA DI QUALUNQUE ALTRA COSA. Averlo dimenticato e'
 * costato un pomeriggio: la copia non riconosceva l'opzione, si comportava da
 * exwin normale, apriva un secondo server E LANCIAVA UN'ALTRA COPIA. Il
 * sintomo era uno schermo blu senza barra, e in fondo alla seriale
 * «SCHED: PCB pool esaurito» — cioe' la tabella dei processi finita. Una
 * ricorsione che si vede solo dall'esaurimento non somiglia a una ricorsione.
 * ========================================================================== */
static int attendi_e_torna(int partenza)
{
    int giri;

    /* Prima che la grafica CI SIA: il server rivendica la console qualche
     * decimo di secondo dopo essere partito, e scambiare il non essere ancora
     * nato per l'essere gia' morto riporterebbe lo schermo indietro subito. */
    for (giri = 0; giri < 100 && console_grafica(0) < 0; giri++)
        usleep(100000);

    if (console_grafica(0) < 0) return 0;   /* non e' mai partita */

    while (console_grafica(0) >= 0) usleep(500000);

    console_switch((unsigned int)partenza);
    return 0;
}


/* The folder of the user's profile: $HOME, root's when it says nothing.
 * Programs start there (26/11/2026, the user: "per default la directory di
 * partenza deve essere quella del profilo utente"). */
static const char *casa_utente(void)
{
    const char *c = getenv("HOME");

    return (c && c[0] && strcmp(c, "/") != 0) ? c : "/root";
}

/* A relative path given on the command line, made absolute before the chdir. */
static const char *assoluto(const char *p, char *buf, size_t max)
{
    size_t l;

    if (!p || p[0] == '/' || !getcwd(buf, max)) return p;
    l = strlen(buf);
    snprintf(buf + l, max - l, "%s%s", (l && buf[l - 1] == '/') ? "" : "/", p);
    return buf;
}

int main(int argc, char **argv)
{
    const char *server, *pm, *sfondo = 0;
    char        sfondo_ass[512];
    ConsoleInfo ci;
    VideoInfo   v;
    char        c_arg[8];
    char       *sv[16], *pv[4];
    int i, console = -1, n, partenza = 0;

    /* ! IL RAMO DELL'ATTESA PER PRIMO, e non apre niente: e' la copia lanciata
     * da noi stessi in fondo a questa funzione. Vedi attendi_e_torna(). */
    for (i = 1; i < argc; i++)
        if (strcmp(argv[i], "--attendi") == 0 && i + 1 < argc)
            return attendi_e_torna(atoi(argv[i + 1]));

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-c") == 0 && i + 1 < argc) console = atoi(argv[++i]);
        else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) sfondo = argv[++i];
        else if (strcmp(argv[i], "-h") == 0) {
            printf("uso: exwin [-c CONSOLE] [-s IMMAGINE] [opzioni del server]\n");
            printf("  accende server grafico e scrivania su un'altra console.\n");
            return 0;
        }
    }

    /* ! LO SCHERMO DEV'ESSERE GIA' IN GRAFICA, e non lo si puo' cambiare da
     * qui: la modalita' la imposta Stage 2 con il BIOS, prima del modo
     * protetto. Dirlo adesso, con il rimedio, evita di far scoprire il
     * problema a un server che muore senza spiegazioni. */
    if (video_info(&v) != 0 || v.larghezza == 0) {
        printf("exwin: lo schermo e' in modo TESTO.\n");
        printf("       Scegli una risoluzione e riavvia:\n");
        printf("         /dev/svga.drv 800x600   (poi  reboot)\n");
        return 1;
    }

    /* ! NON PIU' /dev/wserver.drv, dal 19 agosto 2026. Il server non e' un
     * driver: mappa il framebuffer con fb_map(), che non chiede privilegi.
     * Finche' stava in /dev — che e' di root — un utente normale non poteva
     * eseguirlo, quindi non poteva avere una scrivania. */
    server = trova("/exwin/bin/wserver", "/cdrom/exwin/bin/wserver");
    pm     = trova("/exwin/bin/pm",    "/cdrom/exwin/bin/pm");

    if (!server) { printf("exwin: /exwin/bin/wserver non trovato\n"); return 1; }
    if (!pm)     { printf("exwin: /exwin/bin/pm non trovato\n"); return 1; }

    /* =====================================================================
     * ! L'ULTIMA CONSOLE, NON LA PROSSIMA.
     *
     * Prima si prendeva «quella dopo la mia»: lanciando exwin dalla prima si
     * finiva sulla seconda, cioe' in mezzo alle console di testo. Chi lavora
     * in testo si ritrovava Alt+F2 occupato dalla grafica senza averlo
     * chiesto, e le console utili diventavano tre.
     *
     * L'ultima e' di casa: Alt+F1..F4 restano di chi scrive, la grafica sta in
     * fondo. E siccome e' l'ULTIMA e non un numero scritto qui, il giorno che
     * le console diventassero sei questo file non cambia.
     * ===================================================================== */
    if (console_info(&ci) != 0) {
        printf("exwin: non so su che console sono\n");
        return 1;
    }
    partenza = (int)ci.mia;

    if (console < 0) {
        console = (int)ci.totale - 1;
        if (console == partenza) {
            printf("exwin: c'e' una sola console: la grafica coprirebbe la shell\n");
            return 1;
        }
    }

    sprintf(c_arg, "%d", console);

    n = 0;
    sv[n++] = (char *)server;
    sv[n++] = "-c";
    sv[n++] = c_arg;
    sv[n++] = "-t";     /* la console e' sua: la tastiera pure */

    /* ! CIO' CHE exwin NON RICONOSCE LO PASSA AL SERVER, invece di rifiutarlo.
     * Le opzioni del server sono sue e cambiano con lui: elencarle anche qui
     * vorrebbe dire una seconda verita' accanto a quella vera, e le due
     * divergono alla prima opzione aggiunta. Cosi' `exwin -nommx` arriva dove
     * deve senza che questo file sappia cosa voglia dire. */
    /* ! AND AN OPTION THAT DOES NOT FIT IS SAID, NOT DROPPED. The list had
     * room for ONE option of the server (sv[6]: four fixed, one, the end):
     * `exwin -conta -contorno` started the server without -contorno and
     * nobody knew. Found on 22 September 2026 because the pixel counts of
     * the two runs were identical. */
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-c") == 0) { i++; continue; }
        if (strcmp(argv[i], "-s") == 0) { i++; continue; }
        if (n >= (int)(sizeof(sv)/sizeof(sv[0])) - 1) {
            printf("exwin: troppe opzioni, lascio fuori %s\n", argv[i]);
            continue;
        }
        sv[n++] = argv[i];
    }
    sv[n]   = 0;

    /* ! L'AMBIENTE VA PASSATO A MANO: `envp` nullo vuol dire ambiente VUOTO,
     * non «eredita». Da qui nasce tutta la scrivania, quindi qui si decide se
     * le applicazioni grafiche sapranno chi le sta usando — a cominciare da
     * HOME. Vedi lo stesso commento in wserver.c e in pm.c. */
    /* ! THE DESKTOP SPEAKS UTF-8, AND SAYS SO (exwin 0.003, voce 138, 30
     * November 2026). ExWin draws UTF-8; the console stays CP437, so this
     * is the session's, not the system's. Without it Qt (iconv by locale
     * name, no nl_langinfo) found no codeset and read file names as
     * Latin-1: "using Latin-1 for conversion, iconv_open failed" from VLC.
     * C.UTF-8: the character set only, no language. A LANG already set
     * stays. */
    setenv("LANG", "C.UTF-8", 0);
    if (spawn_ex(sv[0], sv, environ, 0, 0) < 0) {
        printf("exwin: non riesco ad avviare %s\n", server);
        return 1;
    }

    /* ! SI ASPETTA CHE IL SERVER SI REGISTRI, invece di sperarci. La
     * scrivania lo cerca per nome e ha una sua attesa, ma partire mentre il
     * server sta ancora mappando il framebuffer vuol dire tre secondi di
     * niente sullo schermo senza che si capisca cosa stia succedendo. */
    usleep(600000);

    n = 0;
    pv[n++] = (char *)pm;
    /* ! THE DESKTOP STARTS IN THE USER'S PROFILE, as a session does on
     * Linux: pm and everything it starts inherit it (a file manager or an
     * editor opened from the menu showed "/"). The image first, if relative. */
    sfondo = assoluto(sfondo, sfondo_ass, sizeof(sfondo_ass));
    if (chdir(casa_utente()) != 0)
        printf("exwin: non entro in %s: i programmi partono da qui\n", casa_utente());
    if (sfondo) { pv[n++] = "-s"; pv[n++] = (char *)sfondo; }
    pv[n] = 0;

    if (spawn_ex(pv[0], pv, environ, 0, 0) < 0) {
        printf("exwin: non riesco ad avviare %s\n", pm);
        return 1;
    }

    /* ! CI SI VA, NON SI DICE COME ANDARCI. Stampare «Alt+F5 per andarci» e
     * lasciare l'utente davanti alla shell era una schermata di istruzioni al
     * posto della cosa chiesta: chi digita `exwin` vuole la grafica, adesso.
     * Il messaggio resta, ma sulla console da cui si e' partiti, cosi' e' li'
     * ad aspettare quando si torna. */
    printf("exwin: grafica accesa sulla console %d.\n", console + 1);
    printf("       Alt+F%d per tornare qui.\n", partenza + 1);

    if (console_switch((unsigned int)console) != 0)
        printf("exwin: non riesco a passare alla console %d: vacci con Alt+F%d\n",
               console + 1, console + 1);

    /* ! CHI RIPORTA LO SCHERMO INDIETRO E' UNA COPIA DI QUESTO PROGRAMMA, e
     * il perche' sta sopra attendi_e_torna(): aspettare qui bloccherebbe la
     * shell da cui si e' digitato `exwin` per tutto il tempo della grafica. */
    {
        const char *io_stesso = trova("/bin/exwin", "/cdrom/bin/exwin");
        char        p_arg[16];
        char       *gv[4];

        if (io_stesso) {
            sprintf(p_arg, "%d", partenza);
            gv[0] = (char *)io_stesso;
            gv[1] = "--attendi";
            gv[2] = p_arg;
            gv[3] = 0;
            spawn_ex(gv[0], gv, environ, 0, 0);
        }
    }
    return 0;
}
