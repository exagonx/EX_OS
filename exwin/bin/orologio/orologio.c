/* =============================================================================
 * exwin/bin/orologio/orologio.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * La data e l'ora nell'angolo della barra
 *
 * ! E' UN PROCESSO A PARTE, E NON UN FILO. Quando questo file e' nato i fili
 * non c'erano; dal 4 settembre 2026 ci sono (thread_crea, syscall 201), e la
 * scelta resta quella, perche' il motivo non era la mancanza.
 *
 * ! UN PROCESSO E' MEGLIO QUI. Quello che si vuole e' che l'ora si aggiorni
 * «qualunque cosa faccia il resto del sistema»: un filo dentro il program
 * manager condividerebbe con lui la connessione al server a finestre e la sua
 * coda di messaggi, quindi un program manager occupato sarebbe un orologio
 * fermo. Un processo separato lo scheduler lo fa
 * girare per conto suo, e se muore si porta via solo l'orologio.
 *
 * ! LA FINESTRA STA SOPRA A TUTTE, come la barra: e' un pezzo della barra, e
 * deve restare visibile anche sotto una finestra a schermo intero.
 *
 * L'ORA E' QUELLA LOCALE: localtime() col fuso del kernel (/boot/fuso.cfg,
 * date -fuso:), dalla 0.340. Prima localtime() era identica a gmtime() e
 * l'orologio della macchina, in ora locale, passava per UTC.
 * ============================================================================= */

#include "libc.h"
#include "exwin.h"
#include "exdlg.h"
#include "exinfo.h"

/* +0.001 a ogni modifica: `orologio -version` la stampa. Vedi EX_VERSIONE in libc.h. */
#define VERSIONE_APP "0.004"   /* 0.004: right button - Data e ora (date, time, zone, time server) and Gestione risorse (voce 143) */
EX_VERSIONE("orologio", VERSIONE_APP);

/* ! LA MISURA E' RICAVATA DAL TESTO PIU' LUNGO CHE PUO' USCIRE, non scelta a
 * occhio: «19/08/2026  05:49:07» sono venti caratteri, e col font di sistema
 * un carattere e' otto pixel. Quattro di margine per parte. */
#define TESTO_MAX   20
#define FIN_W       (TESTO_MAX * 8 + 8)
#define FIN_H       20

/* La barra delle applicazioni del program manager e' alta 28 e sta in fondo:
 * lo stesso numero sta in exwin/bin/pm/pm.c. Se cambia la', cambia qui. */
#define BARRA_H     28

static ExWindow g_f;
static char       g_testo[TESTO_MAX + 1] = "";

static const char *MESI[12] = {
    "gen", "feb", "mar", "apr", "mag", "giu",
    "lug", "ago", "set", "ott", "nov", "dic"
};

/* Riempie g_testo con la data e l'ora. Rende 1 se e' CAMBIATO. */
static int aggiorna(void)
{
    struct timeval tv;
    struct tm     *t;
    char           nuovo[TESTO_MAX + 1];

    if (gettimeofday(&tv, 0) != 0) return 0;

    t = localtime(&tv.tv_sec);
    if (!t) return 0;

    /* ! IL MESE E' UNA PAROLA, NON UN NUMERO, e non e' vezzo: «08/09» e' una
     * data diversa in Europa e in America, «8 set» no. Con tre lettere si sta
     * anche in meno spazio di quattro cifre e due barre. */
    sprintf(nuovo, "%2d %s %04d  %02d:%02d",
            t->tm_mday,
            (t->tm_mon >= 0 && t->tm_mon < 12) ? MESI[t->tm_mon] : "???",
            t->tm_year + 1900, t->tm_hour, t->tm_min);

    if (strcmp(nuovo, g_testo) == 0) return 0;

    strcpy(g_testo, nuovo);
    return 1;
}

/* =============================================================================
 * THE RIGHT BUTTON (0.004, voce 143, the user: "il tasto destro
 * sull'orologio deve permettere la personalizzazione ... e la Gestione
 * risorse"): Data e ora... and Gestione risorse.
 *
 * ! THE PANEL RUNS /bin/date, IT DOES NOT SET THE CLOCK ITSELF: date already
 * knows the RTC, the zone in the kernel and /boot/fuso.cfg, NTP, and the
 * line in /boot/avvio.sh; a second copy of that here would drift from it.
 * What date answers goes on the panel as it is - "Serve essere root"
 * included: the clock runs as the user at the desk.
 * ============================================================================= */
#define ID_DATA     1
#define ID_ORA      2
#define ID_IMPOSTA  3
#define ID_FUSO     4
#define ID_LEGALE   5
#define ID_APPLICA  6
#define ID_SERVER   7
#define ID_SINCRO   8
#define ID_AVVIO    9
#define PAN_W       520
#define PAN_H       250

static long proc(ExWindow f, unsigned int msg, unsigned int wp, long lp);
static ExWindow g_pan, g_pdata, g_pora, g_pfuso, g_plegale, g_pserver, g_pavvio, g_pesito;

/* runs `date ARG` and shows what it printed */
static void esegui_date(const char *arg)
{
    char  cmd[300], out[600];
    FILE *fp;
    int   n = 0, c;

    snprintf(cmd, sizeof(cmd), "/bin/date %s 2>&1", arg);
    fp = popen(cmd, "r");
    if (!fp) { ex_set_text(g_pesito, "Non riesco ad avviare /bin/date."); return; }
    while ((c = fgetc(fp)) != EOF && n < (int)sizeof(out) - 1) out[n++] = (char)(c == '\n' ? ' ' : c);
    out[n] = '\0';
    pclose(fp);
    ex_set_text(g_pesito, n ? out : "Fatto.");
    aggiorna();
}

/* /boot/fuso.cfg as date writes it: minuti, legale, server */
static void leggi_fuso(int *minuti, int *ue, char *server, unsigned int max)
{
    FILE *fp = fopen("/boot/fuso.cfg", "r");
    char  riga[200];

    *minuti = 60; *ue = 1;
    snprintf(server, max, "pool.ntp.org");
    if (!fp) return;
    while (fgets(riga, sizeof(riga), fp)) {
        char *v = strchr(riga, '='), *e;

        if (riga[0] == '#' || !v) continue;
        v++;
        while (*v == ' ') v++;
        for (e = v + strlen(v); e > v && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' '); ) *--e = '\0';
        if (strncmp(riga, "minuti", 6) == 0) *minuti = atoi(v);
        else if (strncmp(riga, "legale", 6) == 0) *ue = strcmp(v, "ue") == 0;
        else if (strncmp(riga, "server", 6) == 0 && *v) snprintf(server, max, "%s", v);
    }
    fclose(fp);
}

static int avvio_ha_ntp(void)
{
    FILE *fp = fopen("/boot/avvio.sh", "r");
    char  riga[200];
    int   si = 0;

    if (!fp) return 0;
    while (fgets(riga, sizeof(riga), fp))
        if (riga[0] != '#' && strstr(riga, "date -auto")) si = 1;
    fclose(fp);
    return si;
}

static long proc_pannello(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    char arg[200];

    switch (msg) {
    case EXM_CLOSE:
        ex_destroy(f);
        g_pan = 0;
        return EX_NO_REDRAW;
    case EXM_COMMAND:
        if (wp == ID_IMPOSTA) {
            /* one write per run, as date wants: the date, then the time */
            snprintf(arg, sizeof(arg), "-set-date:%s", ex_get_text(g_pdata));
            esegui_date(arg);
            if (strstr(ex_get_text(g_pesito), "date:") == 0) {
                snprintf(arg, sizeof(arg), "-set-time:%s", ex_get_text(g_pora));
                esegui_date(arg);
            }
        } else if (wp == ID_APPLICA) {
            snprintf(arg, sizeof(arg), "-fuso:%s,%s", ex_get_text(g_pfuso), ex_is_checked(g_plegale) ? "ue" : "no");
            esegui_date(arg);
        } else if (wp == ID_SINCRO) {
            snprintf(arg, sizeof(arg), "-server:%s", ex_get_text(g_pserver));
            esegui_date(arg);
            if (strstr(ex_get_text(g_pesito), "date:") == 0) esegui_date("-ntp");
        } else if (wp == ID_AVVIO) {
            esegui_date(ex_is_checked(g_pavvio) ? "-install" : "-remove");
            ex_set_checked(g_pavvio, avvio_ha_ntp());
        }
        if (g_f) proc(g_f, EXM_PAINT, 0, 0);    /* the clock, after a new time */
        return 0;
    default:
        return ex_default_proc(f, msg, wp, lp);
    }
}

static void pannello_apri(void)
{
    unsigned int sw = 0, sh = 0;
    char         b[160], server[128];
    int          minuti, ue, y = 10;
    time_t       ora = time(0);
    struct tm   *t = localtime(&ora);

    if (g_pan) { ex_activate(g_pan); return; }
    ex_screen_size(&sw, &sh);
    g_pan = ex_create("window", "Data e ora", EX_CAPTION | EX_BORDER | EX_CLOSEBOX,
                      (int)sw - PAN_W - 6, (int)sh - BARRA_H - PAN_H - 30, PAN_W, PAN_H, 0, 0, proc_pannello);
    if (!g_pan) return;

    ex_create("label", "Data (AAAA/MM/GG)", EX_CHILD, 10, y + 3, 150, 18, g_pan, 0, 0);
    snprintf(b, sizeof(b), "%04d/%02d/%02d", t->tm_year + 1900, t->tm_mon + 1, t->tm_mday);
    g_pdata = ex_create("textbox", b, EX_CHILD, 160, y, 100, 22, g_pan, ID_DATA, 0);
    ex_create("label", "Ora", EX_CHILD, 270, y + 3, 30, 18, g_pan, 0, 0);
    snprintf(b, sizeof(b), "%02d:%02d:%02d", t->tm_hour, t->tm_min, t->tm_sec);
    g_pora = ex_create("textbox", b, EX_CHILD, 304, y, 76, 22, g_pan, ID_ORA, 0);
    ex_create("button", "Imposta", EX_CHILD, 416, y, 94, 22, g_pan, ID_IMPOSTA, 0);
    y += 34;

    leggi_fuso(&minuti, &ue, server, sizeof(server));
    ex_create("label", "Fuso (ore da UTC)", EX_CHILD, 10, y + 3, 150, 18, g_pan, 0, 0);
    if (minuti % 60) snprintf(b, sizeof(b), "%+d:%02d", minuti / 60, (minuti < 0 ? -minuti : minuti) % 60);
    else snprintf(b, sizeof(b), "%+d", minuti / 60);
    g_pfuso = ex_create("textbox", b, EX_CHILD, 160, y, 60, 22, g_pan, ID_FUSO, 0);
    g_plegale = ex_create("checkbox", "Ora legale europea", EX_CHILD, 228, y + 2, 176, 20, g_pan, ID_LEGALE, 0);
    ex_set_checked(g_plegale, ue);
    ex_create("button", "Applica", EX_CHILD, 416, y, 94, 22, g_pan, ID_APPLICA, 0);
    y += 34;

    ex_create("label", "Server dell'ora", EX_CHILD, 10, y + 3, 150, 18, g_pan, 0, 0);
    g_pserver = ex_create("textbox", server, EX_CHILD, 160, y, 240, 22, g_pan, ID_SERVER, 0);
    ex_create("button", "Sincronizza", EX_CHILD, 416, y, 94, 22, g_pan, ID_SINCRO, 0);
    y += 30;
    g_pavvio = ex_create("checkbox", "Rimetti l'ora dalla rete a ogni accensione", EX_CHILD,
                         10, y, 400, 20, g_pan, ID_AVVIO, 0);
    ex_set_checked(g_pavvio, avvio_ha_ntp());
    y += 30;
    g_pesito = ex_create("label", "Cambiare l'ora, il fuso o il server serve root: lo dice date.",
                         EX_CHILD, 10, y, PAN_W - 20, PAN_H - y - 8, g_pan, 0, 0);
    ex_default_proc(g_pan, EXM_PAINT, 0, 0);
    ex_update(g_pan);
}

static void menu_destro(int x, int y)
{
    static const char *const voci[] = { "Data e ora...", "Gestione risorse", "-", "Informazioni su" };
    int k = ex_popup_menu(g_f, x, y, voci, 4);

    if (k == 0) pannello_apri();
    else if (k == 1) {
        char *argv[] = { "/exwin/bin/risorse", "-prestazioni", 0 };
        ex_spawn_program(argv[0], argv, "Gestione risorse");
    } else if (k == 3) {
        char t[512];

        exinfo_testo(t, sizeof(t), "Orologio", VERSIONE_APP,
                     "La data e l'ora nell'angolo della barra.  Tasto destro: "
                     "Data e ora, Gestione risorse.");
        ex_dlg_avviso("Informazioni su", t);
    }
}

static long proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    switch (msg) {
    case EXM_CLOSE:
        ex_quit(0);
        return 0;

    case EXM_RIGHT_CLICK:
        menu_destro(EX_X(lp), EX_Y(lp));
        return EX_NO_REDRAW;

    /* =====================================================================
     * ! QUI «INFORMAZIONI SU» SI APRE CON UN CLIC, NON DA UN MENU, e non e'
     * un'eccezione presa alla leggera: questa finestra e' alta VENTI PIXEL e
     * non ha nemmeno la barra del titolo — e' arredamento della scrivania, non
     * un'applicazione (lo dice pm.c dove lo avvia). Una barra dei menu qui
     * sarebbe piu' alta dell'orologio: metterla per rispettare la forma della
     * regola vorrebbe dire romperne il senso.
     *
     * ! E IL CLIC E' L'UNICO GESTO CHE QUESTA FINESTRA PUO' RICEVERE. Non ci
     * si puo' battere dentro — non prende il fuoco della tastiera — quindi o
     * si risponde al mouse o non si risponde a niente.
     * ===================================================================== */
    case EXM_MOUSE_DOWN: {
        char t[512];

        exinfo_testo(t, sizeof(t), "Orologio", VERSIONE_APP,
                     "La data e l'ora nell'angolo della barra.  E' un processo "
                     "a se' e non un pezzo della scrivania: cosi' l'ora "
                     "continua a cambiare qualunque cosa stia facendo il "
                     "program manager.");
        ex_dlg_avviso("Informazioni su", t);
        return 0;
    }

    /* ! SI RIDISEGNA SOLO SE IL TESTO E' CAMBIATO, e la sveglia batte molto
     * piu' spesso del minuto. Ridisegnare ogni volta vorrebbe dire chiedere al
     * server di ricomporre lo schermo due volte al secondo per sempre — su una
     * macchina che ridisegna tutto lo schermo a ogni aggiornamento e' lavoro
     * continuo per niente. Cosi' si lavora sessanta volte in meno. */
    /* ! AND THE RETURN VALUE IS WHAT KEEPS THAT PROMISE (29 September 2026).
     * `return 0` means "handled" to the toolkit, which then redraws the whole
     * window anyway: the check above saved nothing, and a change of minute was
     * drawn twice. EX_NO_REDRAW says "nothing to do", or "done". */
    case EXM_TIMER:
        if (!aggiorna()) return EX_NO_REDRAW;
        proc(f, EXM_PAINT, 0, 0);
        return EX_NO_REDRAW;

    case EXM_PAINT:
        ex_fill_rect(f, 0, 0, FIN_W, FIN_H, ex_tema_colore(EX_TC_FONDO));
        ex_draw_sunken(f, 0, 0, FIN_W, FIN_H);
        ex_draw_text(f, (FIN_W - ex_text_width(EX_FONT_SYSTEM, g_testo)) / 2,
                  2, g_testo, EX_BLACK);
        ex_update(f);
        return 0;

    default:
        return ex_default_proc(f, msg, wp, lp);
    }
}

int main(int argc, char **argv)
{
    ExMsg        m;
    unsigned int sw = 0, sh = 0;

    (void)argc; (void)argv;

    ex_screen_size(&sw, &sh);
    if (sw == 0) {
        printf("orologio: il server a finestre non risponde.\n");
        printf("          Avvialo con:  exwin\n");
        return 1;
    }

    /* All'estremita' destra della barra, con quattro pixel di aria dal bordo. */
    g_f = ex_create("window", "", EX_TOPMOST,
                  (int)sw - FIN_W - 4, (int)sh - BARRA_H + 4,
                  FIN_W, FIN_H, 0, 0, proc);
    if (!g_f) {
        printf("orologio: non riesco a creare la finestra\n");
        return 1;
    }

    aggiorna();
    proc(g_f, EXM_PAINT, 0, 0);

    /* ! MEZZO SECONDO, PER UN OROLOGIO AL MINUTO, e non e' spreco: la sveglia
     * costa un confronto dentro un ciclo che gia' si sveglia da solo cinque
     * volte al secondo, e il disegno si fa solo quando il testo cambia. Con un
     * periodo di un minuto esatto l'ora si vedrebbe cambiare con un ritardo
     * fino a un minuto intero, che su un orologio si nota. */
    ex_set_timer(g_f, 500);

    while (ex_get_message(&m)) ex_dispatch(&m);
    return 0;
}
