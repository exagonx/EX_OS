/* =============================================================================
 * exwin/bin/pm/pm.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Il program manager: scrivania, barra delle applicazioni, menu di avvio
 *
 *     /exwin/bin/pm            la scrivania
 *     /exwin/bin/pm -s FILE    con un'immagine di sfondo
 *
 * ! STA IN /exwin E NON IN /bin, ED E' UNA DECISIONE, NON UN VEZZO. I
 * programmi di /bin si lanciano da una shell e parlano con un terminale;
 * questi vogliono il server a finestre, e lanciati da una shell senza server
 * non fanno niente. Tenerli mescolati vorrebbe dire un `ls /bin` in cui meta'
 * dei nomi non si puo' usare li' dove si sta guardando. La stessa ragione per
 * cui i driver stanno in /dev e non in /bin.
 *
 * ! E L'ELENCO DELLE APPLICAZIONI E' UN FILE, NON UNA TABELLA COMPILATA.
 * /exwin/lib/applicazioni.txt: aggiungerne una e' una riga. Un elenco dentro
 * il binario vorrebbe dire rifare il program manager per ogni applicazione
 * nuova — e chi installa un programma non ha i sorgenti.
 *
 * ! LA BARRA STA SOPRA A TUTTO (EX_TOPMOST). Se una finestra qualunque potesse
 * coprirla, l'unico modo di tornare al menu sarebbe spostare quella finestra —
 * e con una finestra a schermo intero non si potrebbe affatto.
 * ============================================================================= */

#include "libc.h"
#include "exwin.h"
#include "exdlg.h"
#include "exinfo.h"
#include "exsuono.h"
#include "kbd_proto.h"
#include "exuser.h"           /* exuser_e_amministratore, for come_root */
#include "wifid_proto.h"      /* the WiFi icon (@WIFI) */
#include "video_proto.h"      /* the card's modes, now (voce 184) */

/* +0.001 a ogni modifica: `pm -version` la stampa. Vedi EX_VERSIONE in libc.h. */
#define VERSIONE_APP "0.041"   /* 0.041: the Start menu follows its file: a program installed with the desktop open is there at once; 0.040: the Video panel changes the mode now through the card's driver, no reboot (exwin.so 0.047, wserver 0.032, voce 184); the desktop and the taskbar follow a new screen size (EXM_SCREEN); 0.039: a window that asks for attention blinks in the taskbar until it gets the keyboard (exwin.so 0.045, wserver 0.031, exirc voce 166); 0.038: deleting from the desktop does not follow a symbolic link into its folder (kernel 0.382); 0.037: the row of the Start menu under the pointer lights up as with the arrows; 0.036: <root=1> in the menu, the password asked before starting (voce 152); 0.035: la misura del puntatore in Impostazioni > Scrivania (voce 139 D14) */
EX_VERSIONE("pm", VERSIONE_APP);

#define BARRA_H     28
#define MENU_W      220
#define VOCE_H      24
#define ID_AVVIO    1
#define ICONA_LATO   16     /* in una voce alta 24, con l'aria intorno */
#define ID_ESCI     90
#define ID_SPEGNI   91
#define ID_RIAVVIA  95
#define ID_GESTISCI 92
#define ID_INFO     93
#define ID_IMPOST   94
#define ID_REGISTRO 96

/* Le quattro risoluzioni: gli stessi nomi che accetta /dev/svga.drv, e
 * nello stesso ordine della tabella dentro Stage 2. */
#define ID_RIS      100     /* ..103: uno per modo */
#define ID_SFONDO_SCEGLI 110
#define ID_SFONDO_NIENTE 111
#define ID_SFONDO_MODO   112     /* ..115: angolo, centro, allarga, ripeti */
#define ID_SUONO_AVVIO   116     /* la spunta «Suono all'avvio» */
#define ID_VEDI_OROLOGIO 117     /* @AVVIO-SCRIVANIA: l'orologio nella barra */
#define ID_VEDI_VOLUME   118     /* e l'icona del volume */
#define ID_VEDI_ICONE    119     /* the icons beside the menu's entries (voce 80) */
#define ID_PUNT_MISURA   125     /* (0.035) the pointer's size */
/* the screen saver (voce 116) */
#define ID_SS_TIPO       120
#define ID_SS_MINUTI     121
#define ID_SS_SCHERMO    122
#define ID_SS_PROVA      123
#define ID_SS_APPLICA    124
/* @PANNELLO-VIDEO (17 October 2026): the panel's tabs, and the Video tab */
#define ID_IMP_SCHEDE    130
#define ID_V_LISTA       131
#define ID_V_PROVA       132
#define ID_V_APPLICA     133
#define ID_A_GRUPPO      150     /* Applicazioni: the group of types */
#define ID_A_LISTA       151
#define ID_A_SCEGLI      152
#define ID_A_PREDEF      153
#define ID_A_NUOVO       154     /* (0.035, voce 145) Nuovo tipo... */
#define ID_NT_LISTA      160     /* its window: the icons */
#define ID_NT_OK         161
#define ID_NT_NO         162
/* the question after a trial reboot */
#define ID_P_TIENI       140
#define ID_P_TORNA       141

/* The menu manager window (voce 140): the tree and the chosen item's card. */
#define ID_M_ALBERO   1
#define ID_M_NOME     2
#define ID_M_PERC     3
#define ID_M_PERC_SF  4
#define ID_M_ICONA    5
#define ID_M_ICONA_SF 6
#define ID_M_RAM      7
#define ID_M_AUTO     8
#define ID_M_SEC      9
#define ID_M_NASC     10
#define ID_M_GRUPPO   11
#define ID_M_PROG     12
#define ID_M_TOGLI    13
#define ID_M_SALVA    14
#define ID_M_APPLICA  15
#define ID_M_CHIUDI   16
#define ID_M_ROOT     17   /* (0.036, voce 152) <root=1> */

#define GEST_W      640
#define GEST_H      440

/* =============================================================================
 * ! THE MENU IS A TREE (voce 140, the user, 30/11/2026): groups inside
 * groups, programs that start by themselves (<autostart[=seconds]>), hidden
 * programs. It lives in /exwin/lib/applicazioni.cfg and exwin.so reads and
 * writes it (ex_appmenu_*, lib/exwin/appmenu.c, the same source netupdate
 * uses). No fixed number of items, groups or levels: until pm 0.033 there
 * were 8 KB of file and 48 items (APP_MAX), and Exilla, Exbird, VLC and the
 * user's own programs were getting there.
 *
 * Each program's icon is opened the first time the menu draws it and kept in
 * its node (data = icon + 1; 1 = tried and not there, so it is not tried at
 * every drawing).
 * ============================================================================= */
static ExAppMenu   *g_am = 0;
static int          g_da_cdrom = 0;     /* the list came from /cdrom: paths too */
static char        *g_elenco = 0;       /* the .cfg it is saved to */
static int          g_da_txt = 0;       /* it was read from the old .txt */

static ExWindow g_barra, g_menu = 0;
static int      g_da_tastiera = 0;      /* il menu e' stato aperto coi tasti */

/* The menu's levels: 0 = the menu, 1.. = the side list of each group opened
 * (any depth). Each keeps its window, its group, its rows in screen order
 * (for the keys: "chosen" = has the focus) and the chosen one. */
typedef struct {
    ExWindow      fin;
    ExAppNode    *gruppo;
    ExWindow     *voce;
    unsigned int *id;
    int           n, posti, sel, y;
} Livello;
static Livello *g_liv = 0;
static int      g_liv_n = 0, g_liv_posti = 0;

/* The node behind each row: id = ID_NODO + index, far above the fixed ids.
 * Emptied when the menu closes. */
#define ID_NODO 0x10000u
static ExAppNode  **g_nodi = 0;
static unsigned int g_nodi_n = 0, g_nodi_posti = 0;

/* ! «RIAVVIA» SI RICORDA, NON SI ESEGUE SUBITO. Il perche' sta accanto a
 * ID_RIAVVIA in barra_proc: prima la scrivania se ne va per bene, poi la
 * macchina riparte. Lo esegue main(), dopo il ciclo dei messaggi. */
static int g_riavvia = 0;
static unsigned int g_sw, g_sh;

static void menu_chiudi(void);
static void schermo_cambiato(long lp);   /* (0.040) EXM_SCREEN */

/* A path of the list as it is on this boot: under /cdrom when the list came
 * from the CD (the root is not the CD then). malloc'd; free it. */
static char *percorso_vero(const char *p)
{
    char *b;
    int   n;

    if (!p) p = "";
    if (!g_da_cdrom || strncmp(p, "/exwin/", 7) != 0) return strdup(p);
    n = snprintf(0, 0, "/cdrom%s", p);
    b = (char *)malloc((size_t)n + 1);
    if (b) snprintf(b, (size_t)n + 1, "/cdrom%s", p);
    return b;
}

/* A program's icon, opened once; a group's is its first program's. */
static ExIcon icona_nodo(ExAppNode *a)
{
    ExAppNode *c;

    if (!a) return 0;
    if (a->group) {
        for (c = a->first; c; c = c->next) {
            ExIcon ic = icona_nodo(c);

            if (ic) return ic;
        }
        return 0;
    }
    if (!a->data) {
        char  *p = a->icon ? percorso_vero(a->icon) : 0;
        ExIcon ic = p ? ex_icon_open(p) : 0;

        free(p);
        a->data = (void *)(uintptr_t)(ic + 1u);
    }
    return (ExIcon)((uintptr_t)a->data - 1u);
}

/* ! SI CERCA IN DUE POSTI, E L'ORDINE CONTA: su un sistema installato
 * l'albero sta in /exwin; avviando dal CD sta sotto /cdrom quando la radice
 * non e' il CD. In ognuno prima il .cfg, poi il vecchio .txt.
 *
 * ! A .cfg THAT DOES NOT READ DOES NOT LEAVE A DESKTOP WITHOUT A MENU: the
 * reason and the line go to the serial log and in the manager window, and
 * the .txt is read if it is still there. */
static char g_menu_errore[300] = "";

static ExAppMenu *menu_leggi(void)
{
    static const char *const radici[2] = { "", "/cdrom" };
    struct stat st;
    char        cfg[64], txt[64];
    ExAppMenu  *m = 0;
    int         r;

    g_menu_errore[0] = '\0';
    /* EXWIN_MENU=<file>: that file instead, read and saved (a test on a
     * writable disk, a menu of one's own) */
    if (getenv("EXWIN_MENU") && getenv("EXWIN_MENU")[0]) {
        char e[260];

        g_da_cdrom = g_da_txt = 0;
        free(g_elenco);
        g_elenco = strdup(getenv("EXWIN_MENU"));
        m = ex_appmenu_load(g_elenco, e, sizeof(e));
        if (!m) {
            snprintf(g_menu_errore, sizeof(g_menu_errore), "%s, %s", g_elenco, e);
            log_seriale("pm: il menu non si legge:");
            log_seriale(g_menu_errore);
            m = ex_appmenu_new();
        }
        return m;
    }
    for (r = 0; r < 2 && !m; r++) {
        int ha_cfg, ha_txt;

        snprintf(cfg, sizeof(cfg), "%s%s", radici[r], EX_APPMENU_CFG);
        snprintf(txt, sizeof(txt), "%s%s", radici[r], EX_APPMENU_TXT);
        ha_cfg = stat(cfg, &st) == 0;
        ha_txt = stat(txt, &st) == 0;
        if (!ha_cfg && !ha_txt) continue;
        g_da_cdrom = r == 1;
        g_da_txt = 0;
        free(g_elenco);
        g_elenco = strdup(cfg);
        if (ha_cfg) {
            char e[260];

            m = ex_appmenu_load(cfg, e, sizeof(e));
            if (!m) {
                snprintf(g_menu_errore, sizeof(g_menu_errore), "%s, %s", cfg, e);
                log_seriale("pm: il menu non si legge:");
                log_seriale(g_menu_errore);
            }
        }
        if (!m && ha_txt) {
            m = ex_appmenu_load_txt(txt, 0, 0);
            if (m) g_da_txt = 1;
        }
    }
    if (!m) m = ex_appmenu_new();
    return m;
}

/* The .cfg as it was when g_am was read from it: changed, menu_rileggi. */
static struct { long long quando; unsigned long misura, ino; } g_am_file;

static int menu_file(long long *quando, unsigned long *misura, unsigned long *ino)
{
    struct stat st;

    if (!g_elenco || stat(g_elenco, &st) != 0) return 0;
    *quando = (long long)st.st_mtime;
    *misura = (unsigned long)st.st_size;
    *ino    = (unsigned long)st.st_ino;
    return 1;
}

static void menu_segna(void)
{
    if (!menu_file(&g_am_file.quando, &g_am_file.misura, &g_am_file.ino))
        memset(&g_am_file, 0, sizeof(g_am_file));
}

static ExAppNode *nodo_uguale(ExAppNode *in, const ExAppNode *a)
{
    ExAppNode *c, *r;

    for (c = in->first; c; c = c->next) {
        if (c->group) { if ((r = nodo_uguale(c, a)) != 0) return r; continue; }
        if (!c->data && c->icon && a->icon && c->path && a->path &&
            strcmp(c->icon, a->icon) == 0 && strcmp(c->path, a->path) == 0) return c;
    }
    return 0;
}

/* The icons already open go to the same programs of the new menu. */
static void icone_passa(ExAppMenu *nuovo, ExAppNode *in)
{
    ExAppNode *c, *n;

    for (c = in->first; c; c = c->next) {
        if (c->group) { icone_passa(nuovo, c); continue; }
        if ((uintptr_t)c->data <= 1u) continue;
        n = nodo_uguale(&nuovo->menu, c);
        if (!n) n = nodo_uguale(&nuovo->hidden, c);
        if (n) { n->data = c->data; c->data = 0; }
    }
}

/* ! THE MENU WAS READ ONCE, AT START (0.041): whoever installed a program with
 * the desktop open looked for it in its group and there was fuck all until the
 * next login (FileZilla, 23 December 2026; the line was in the file). Now the
 * file is looked at each time the menu opens. ! AN OPEN ICON IS NOT CLOSED: the
 * taskbar draws the same one for the program's windows. A file that does not
 * read leaves the menu there was. */
static void menu_rileggi(void)
{
    long long     q;
    unsigned long m, i;
    ExAppMenu    *n;

    if (g_menu || g_da_cdrom || !menu_file(&q, &m, &i)) return;
    if (q == g_am_file.quando && m == g_am_file.misura && i == g_am_file.ino) return;
    n = menu_leggi();
    menu_segna();
    if (g_menu_errore[0]) { ex_appmenu_free(n); return; }
    if (g_am) {
        icone_passa(n, &g_am->menu);
        icone_passa(n, &g_am->hidden);
        ex_appmenu_free(g_am);
    }
    g_am = n;
    log_seriale("pm: il menu e' cambiato, riletto");
}

/* The menu at start. ! THE OLD .txt BECOMES THE .cfg the first time (voce
 * 140): the user's items kept, the .txt renamed .old. Not from the CD, which
 * is read-only. */
static void elenco_carica(void)
{
    char        e[260];
    struct stat st;

    g_am = menu_leggi();
    if (g_am && g_da_txt && !g_da_cdrom && !g_menu_errore[0] && g_elenco &&
        ex_appmenu_save(g_am, g_elenco, e, sizeof(e)) == 0) {
        if (rename(EX_APPMENU_TXT, EX_APPMENU_TXT ".old") == 0)
            log_seriale("pm: applicazioni.txt convertito in applicazioni.cfg (il vecchio in .old)");
        g_da_txt = 0;
    } else if (g_am && !g_da_txt && !g_da_cdrom && !g_menu_errore[0] && g_elenco &&
               strcmp(g_elenco, EX_APPMENU_CFG) == 0 && stat(EX_APPMENU_TXT, &st) == 0) {
        /* both: a netupdate older than 0.056 brought the .cfg and kept
         * writing the .txt. What the .txt has more goes into the .cfg. */
        ExAppMenu *v = ex_appmenu_load_txt(EX_APPMENU_TXT, 0, 0);

        if (v) {
            if (ex_appmenu_merge(g_am, v, 0, EX_MERGE_AUTOSTART) >= 0 &&
                ex_appmenu_save(g_am, g_elenco, e, sizeof(e)) == 0 &&
                rename(EX_APPMENU_TXT, EX_APPMENU_TXT ".old") == 0)
                log_seriale("pm: le voci di applicazioni.txt unite ad applicazioni.cfg (il vecchio in .old)");
            ex_appmenu_free(v);
        }
    }
    menu_segna();
}

/* =============================================================================
 * THE MENU MANAGER - Impostazioni > Sistema > "Applicazioni del menu..."
 * (voce 140, the user: "a tree, groups as folders (menu and hidden); groups
 * and items are created, renamed, moved, deleted; a chosen item shows its
 * card: name, path (Browse), icon (with the preview), RAM, 'starts by itself'
 * and the seconds, 'hidden'. Written with Save/Apply, not at every click").
 *
 * It works on a copy read from the file (g_ed): Chiudi without saving leaves
 * the menu as it was. Each tree item's data is its node; each node's data is
 * its tree item.
 * ============================================================================= */
static ExWindow   g_gest = 0, g_g_albero, g_g_nome, g_g_perc, g_g_icona, g_g_ram,
                  g_g_auto, g_g_sec, g_g_nasc, g_g_anteprima, g_g_stato, g_g_root;
static ExWindow   g_g_perc_sf, g_g_icona_sf;
static ExAppMenu *g_ed = 0;
static ExAppNode *g_ed_sel = 0;
static int        g_ed_cambiato = 0;
static ExIcon     g_g_ic = 0;

static void gest_dico(const char *t)
{
    if (g_g_stato) ex_set_text(g_g_stato, t);
}

static ExAppNode *nodo_dell(ExTreeItem it)
{
    return it ? (ExAppNode *)(uintptr_t)ex_tree_get_data(g_g_albero, it) : 0;
}

static ExTreeItem item_del(ExAppNode *n)
{
    return n ? (ExTreeItem)(uintptr_t)n->data : 0;
}

static int nascosto(const ExAppNode *n)
{
    while (n && n->parent) n = n->parent;
    return n == &g_ed->hidden;
}

static void albero_rami(ExTreeItem su, ExAppNode *in)
{
    ExAppNode *c;

    for (c = in->first; c; c = c->next) {
        ExTreeItem it = ex_tree_add(g_g_albero, su, c->name);

        ex_tree_set_data(g_g_albero, it, (unsigned long)(uintptr_t)c);
        c->data = (void *)(uintptr_t)it;
        if (c->group) {
            ex_tree_set_folder(g_g_albero, it, 1);
            albero_rami(it, c);
        }
    }
}

/* The tree from the copy, the chosen node chosen again. */
static void albero_fai(void)
{
    ExTreeItem r1, r2;

    ex_tree_clear(g_g_albero);
    r1 = ex_tree_add(g_g_albero, 0, "Menu Avvio");
    r2 = ex_tree_add(g_g_albero, 0, "Nascosti (non nel menu)");
    ex_tree_set_data(g_g_albero, r1, (unsigned long)(uintptr_t)&g_ed->menu);
    ex_tree_set_data(g_g_albero, r2, (unsigned long)(uintptr_t)&g_ed->hidden);
    ex_tree_set_folder(g_g_albero, r1, 1);
    ex_tree_set_folder(g_g_albero, r2, 1);
    g_ed->menu.data = (void *)(uintptr_t)r1;
    g_ed->hidden.data = (void *)(uintptr_t)r2;
    albero_rami(r1, &g_ed->menu);
    albero_rami(r2, &g_ed->hidden);
    ex_tree_expand(g_g_albero, r1, 1);
    ex_tree_select(g_g_albero, g_ed_sel ? item_del(g_ed_sel) : r1);
}

/* The preview row: the item as the menu will show it. The icon is opened
 * again only when its path changed. */
static char *g_g_vnome = 0, *g_g_vico = 0;     /* what the preview shows */

static int cambiato(char **visto, const char *ora)
{
    if (!ora) ora = "";
    if (*visto && strcmp(*visto, ora) == 0) return 0;
    free(*visto);
    *visto = strdup(ora);
    return 1;
}

static void anteprima(void)
{
    const char *ico = ex_get_text(g_g_icona), *nome = ex_get_text(g_g_nome);

    if (cambiato(&g_g_vico, ico)) {
        char *p = (ico && ico[0]) ? percorso_vero(ico) : 0;

        if (g_g_ic) { ex_icon_close(g_g_ic); g_g_ic = 0; }
        if (p) g_g_ic = ex_icon_open(p);
        free(p);
        ex_set_icon(g_g_anteprima, g_g_ic, ICONA_LATO);
    }
    if (cambiato(&g_g_vnome, nome)) {
        ex_set_text(g_g_anteprima, nome);
        /* the tree follows the name being typed; the node takes it on Apply */
        if (g_ed_sel && g_ed_sel->parent && nome && nome[0])
            ex_tree_set_text(g_g_albero, item_del(g_ed_sel), nome);
    }
}

static void gest_scheda(ExAppNode *n)
{
    char num[24];
    int  prog = n && !n->group && n->parent;
    int  gruppo = n && n->group && n->parent;

    g_ed_sel = n;
    ex_set_text(g_g_nome, (prog || gruppo) ? n->name : "");
    ex_set_text(g_g_perc, prog && n->path ? n->path : "");
    ex_set_text(g_g_icona, prog && n->icon ? n->icon : "");
    snprintf(num, sizeof(num), "%u", prog ? n->ram : 0u);
    ex_set_text(g_g_ram, prog && n->ram ? num : "");
    ex_set_checked(g_g_auto, prog && n->autostart >= 0);
    snprintf(num, sizeof(num), "%d", prog && n->autostart > 0 ? n->autostart : 0);
    ex_set_text(g_g_sec, num);
    ex_set_checked(g_g_nasc, (prog || gruppo) && nascosto(n));
    ex_set_checked(g_g_root, prog && n->root);
    ex_enable(g_g_root, prog);
    ex_enable(g_g_nome, prog || gruppo);
    ex_enable(g_g_perc, prog);
    ex_enable(g_g_perc_sf, prog);
    ex_enable(g_g_icona, prog);
    ex_enable(g_g_icona_sf, prog);
    ex_enable(g_g_ram, prog);
    ex_enable(g_g_auto, prog);
    ex_enable(g_g_sec, prog);
    ex_enable(g_g_nasc, prog || gruppo);
    anteprima();
}

/* The card into the node. 0 if something is not right (said in the status). */
static int gest_scheda_prendi(void)
{
    ExAppNode  *n = g_ed_sel;
    const char *nome;

    if (!n || !n->parent) return 1;
    nome = ex_get_text(g_g_nome);
    if (!nome || !nome[0]) { gest_dico("Il nome non puo' essere vuoto."); return 0; }
    if (strcmp(nome, n->name) != 0) {
        ex_appmenu_set(n, EX_APP_NAME, nome);
        ex_tree_set_text(g_g_albero, item_del(n), nome);
        g_ed_cambiato = 1;
    }
    if (!n->group) {
        const char  *pe = ex_get_text(g_g_perc), *ic = ex_get_text(g_g_icona);
        unsigned int ram = (unsigned int)atoi(ex_get_text(g_g_ram));
        int          au = ex_is_checked(g_g_auto) ? atoi(ex_get_text(g_g_sec)) : -1;

        if (!pe || !pe[0]) { gest_dico("Manca il programma da avviare."); return 0; }
        if (au < -1) au = 0;
        if (!n->path || strcmp(pe, n->path) != 0) { ex_appmenu_set(n, EX_APP_PATH, pe); g_ed_cambiato = 1; }
        if (strcmp(ic ? ic : "", n->icon ? n->icon : "") != 0) { ex_appmenu_set(n, EX_APP_ICON, ic); g_ed_cambiato = 1; }
        if (ram != n->ram) { n->ram = ram; g_ed_cambiato = 1; }
        if (au != n->autostart) { n->autostart = au; g_ed_cambiato = 1; }
        if (ex_is_checked(g_g_root) != (n->root != 0)) { n->root = ex_is_checked(g_g_root); g_ed_cambiato = 1; }
    }
    return 1;
}

/* Where a new item goes: inside the chosen group, else after the chosen
 * program in its group; with nothing chosen, at the end of the menu. */
static ExAppNode *dove_nuovo(ExAppNode **dopo)
{
    ExAppNode *n = g_ed_sel;

    *dopo = 0;
    if (!n) return &g_ed->menu;
    if (n->group) return n;
    *dopo = n;
    return n->parent;
}

static void gest_nuovo(int gruppo)
{
    char       v[4096] = "";
    ExAppNode *dopo, *in, *n;

    if (!gest_scheda_prendi()) return;
    in = dove_nuovo(&dopo);
    if (gruppo) {
        if (!ex_dlg_chiedi("Nuovo gruppo", "Nome del gruppo:", "Crea", v, 200) || !v[0]) return;
        n = ex_appmenu_add(in, dopo, 1, v);
    } else {
        const char *base;

        strcpy(v, "/exwin/bin/");
        if (!ex_dlg_apri(v, sizeof(v)) || !v[0]) return;
        base = strrchr(v, '/');
        n = ex_appmenu_add(in, dopo, 0, base ? base + 1 : v);
        if (n) ex_appmenu_set(n, EX_APP_PATH, v);
    }
    if (!n) { gest_dico("Memoria finita."); return; }
    g_ed_sel = n;
    g_ed_cambiato = 1;
    albero_fai();
    gest_scheda(n);
    gest_dico(gruppo ? "Gruppo creato: i programmi si trascinano dentro." :
                       "Programma aggiunto: nome, icona e il resto qui accanto.");
}

static void gest_togli(void)
{
    ExAppNode *n = g_ed_sel, *dopo;

    if (!n || !n->parent) { gest_dico("Scegli prima una voce."); return; }
    if (n->group && n->first) {
        char t[300];

        snprintf(t, sizeof(t), "Togliere il gruppo \"%s\" e le %u voci che contiene?",
                 n->name, ex_appmenu_count(n));
        if (!ex_dlg_conferma("Togli", t, "Togli", "Annulla")) return;
    }
    dopo = n->prev ? n->prev : n->parent;
    ex_appmenu_remove(n);
    g_ed_sel = dopo;
    g_ed_cambiato = 1;
    albero_fai();
    gest_scheda(g_ed_sel);
    gest_dico("Tolto (non ancora salvato).");
}

/* An item dragged in the tree: the same move in the copy, or refused. */
static void gest_spostato(void)
{
    ExTreeItem it = ex_tree_get_selected(g_g_albero), su = ex_tree_parent(g_g_albero, it);
    ExTreeItem prima = ex_tree_prev(g_g_albero, it);
    ExAppNode *n = nodo_dell(it), *in = nodo_dell(su);

    /* the card of the item that was chosen before the drag, kept */
    if (g_ed_sel) gest_scheda_prendi();
    if (!n || !n->parent || !in || !in->group ||
        ex_appmenu_move(n, in, nodo_dell(prima)) != 0) {
        gest_dico("Li' non si sposta: dentro un gruppo, in Menu Avvio o in Nascosti.");
    } else {
        g_ed_cambiato = 1;
        gest_dico("Spostato (non ancora salvato).");
    }
    g_ed_sel = n;
    albero_fai();
    gest_scheda(n);
}

static void gest_nascondi(void)
{
    ExAppNode *n = g_ed_sel, *dove;

    if (!n || !n->parent) return;
    if (!gest_scheda_prendi()) { ex_set_checked(g_g_nasc, nascosto(n)); return; }
    dove = ex_is_checked(g_g_nasc) ? &g_ed->hidden : &g_ed->menu;
    if (nascosto(n) == (dove == &g_ed->hidden)) return;
    ex_appmenu_move(n, dove, dove->last);
    g_ed_cambiato = 1;
    albero_fai();
    gest_scheda(n);
    gest_dico(dove == &g_ed->hidden ? "Ora e' fra i nascosti: non compare nel menu." :
                                      "Ora e' in fondo al menu.");
}

/* Write the copy, then the menu reads it again. */
static int gest_salva(void)
{
    char e[300], t[400];

    if (!gest_scheda_prendi()) return 0;
    if (g_da_cdrom || !g_elenco) {
        gest_dico("Non salvato: avviando dal CD il menu e' di sola lettura.");
        return 0;
    }
    if (ex_appmenu_save(g_ed, g_elenco, e, sizeof(e)) != 0) {
        snprintf(t, sizeof(t), "Non salvato: %s", e);
        gest_dico(t);
        return 0;
    }
    if (g_da_txt) { rename(EX_APPMENU_TXT, EX_APPMENU_TXT ".old"); g_da_txt = 0; }
    menu_chiudi();
    menu_rileggi();
    g_ed_cambiato = 0;
    snprintf(t, sizeof(t), "Salvato in %s: il menu e' gia' quello nuovo.", g_elenco);
    gest_dico(t);
    return 1;
}

static void gest_via(void)
{
    if (g_g_ic) { ex_icon_close(g_g_ic); g_g_ic = 0; }
    free(g_g_vnome); g_g_vnome = 0;
    free(g_g_vico);  g_g_vico = 0;
    if (g_gest) ex_destroy(g_gest);
    g_gest = 0;
    ex_appmenu_free(g_ed);
    g_ed = 0;
    g_ed_sel = 0;
}

static long gest_proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    switch (msg) {
    case EXM_CLOSE:
        if (g_ed_cambiato && !ex_dlg_conferma("Applicazioni del menu",
                "Le modifiche non salvate si perdono.", "Chiudi", "Annulla")) return 0;
        gest_via();
        return 0;

    case EXM_TIMER:
        /* ! A TEXT BOX SAYS NOTHING WHILE ONE TYPES: the preview looks twice
         * a second, and redraws only what changed */
        anteprima();
        return 0;

    case EXM_COMMAND:
        if (wp == ID_M_ALBERO) {
            int e = EX_TREE_EVENT(lp);

            if (e == EX_TREE_SELECT) {
                ExAppNode *n = nodo_dell(ex_tree_get_selected(g_g_albero));

                if (n != g_ed_sel) {
                    ExAppNode *prima = g_ed_sel;

                    if (!gest_scheda_prendi()) {     /* stay on the item until it is right */
                        g_ed_sel = prima;
                        ex_tree_select(g_g_albero, item_del(prima));
                        return 0;
                    }
                    gest_scheda(n);
                }
            } else if (e == EX_TREE_MOVED) gest_spostato();
            break;
        }
        if (wp == ID_M_GRUPPO) { gest_nuovo(1); break; }
        if (wp == ID_M_PROG)   { gest_nuovo(0); break; }
        if (wp == ID_M_TOGLI)  { gest_togli();  break; }
        if (wp == ID_M_NASC)   { gest_nascondi(); break; }
        if (wp == ID_M_NOME || wp == ID_M_ICONA) { anteprima(); break; }
        if (wp == ID_M_PERC_SF || wp == ID_M_ICONA_SF) {
            char v[4096];
            ExWindow c = wp == ID_M_PERC_SF ? g_g_perc : g_g_icona;
            const char *ora = ex_get_text(c);

            snprintf(v, sizeof(v), "%s", ora && ora[0] ? ora :
                     (wp == ID_M_PERC_SF ? "/exwin/bin/" : "/exwin/icon/"));
            if (ex_dlg_apri(v, sizeof(v)) && v[0]) { ex_set_text(c, v); anteprima(); }
            break;
        }
        if (wp == ID_M_APPLICA) { gest_salva(); break; }
        if (wp == ID_M_SALVA)   { if (gest_salva()) { gest_via(); return 0; } break; }
        if (wp == ID_M_CHIUDI)  { return gest_proc(f, EXM_CLOSE, 0, 0); }
        return 0;

    default:
        return ex_default_proc(f, msg, wp, lp);
    }
    ex_default_proc(f, EXM_PAINT, 0, 0);
    return 0;
}

static void gest_apri(void)
{
    int x, y, cx = 300, cw = GEST_W - 300 - 10;

    /* Gia' aperta: si porta davanti invece di aprirne una seconda. */
    if (g_gest) { ex_show(g_gest, 1); return; }
    g_ed = menu_leggi();
    if (!g_ed) return;
    g_ed_sel = 0;
    g_ed_cambiato = 0;

    x = (int)g_sw > GEST_W ? ((int)g_sw - GEST_W) / 2 : 0;
    y = (int)g_sh > GEST_H ? ((int)g_sh - GEST_H) / 2 : 0;
    g_gest = ex_create("window", "Applicazioni del menu", EX_CAPTION | EX_BORDER | EX_CLOSEBOX,
                       x, y, GEST_W, GEST_H, 0, 0, gest_proc);
    if (!g_gest) { ex_appmenu_free(g_ed); g_ed = 0; return; }

    g_g_albero = ex_create("tree", "", EX_CHILD, 8, 8, 282, GEST_H - 112, g_gest, ID_M_ALBERO, 0);
    ex_tree_allow_drag(g_g_albero, 1);

    ex_create("label", "Nome", EX_CHILD, cx, 12, 90, 16, g_gest, 0, 0);
    g_g_nome = ex_create("textbox", "", EX_CHILD, cx + 92, 8, cw - 92, 24, g_gest, ID_M_NOME, 0);
    ex_create("label", "Programma", EX_CHILD, cx, 44, 90, 16, g_gest, 0, 0);
    g_g_perc = ex_create("textbox", "", EX_CHILD, cx + 92, 40, cw - 92 - 74, 24, g_gest, ID_M_PERC, 0);
    g_g_perc_sf = ex_create("button", "Sfoglia", EX_CHILD, cx + cw - 70, 40, 70, 24, g_gest, ID_M_PERC_SF, 0);
    ex_create("label", "Icona", EX_CHILD, cx, 76, 90, 16, g_gest, 0, 0);
    g_g_icona = ex_create("textbox", "", EX_CHILD, cx + 92, 72, cw - 92 - 74, 24, g_gest, ID_M_ICONA, 0);
    g_g_icona_sf = ex_create("button", "Sfoglia", EX_CHILD, cx + cw - 70, 72, 70, 24, g_gest, ID_M_ICONA_SF, 0);
    ex_create("label", "Nel menu", EX_CHILD, cx, 108, 90, 16, g_gest, 0, 0);
    g_g_anteprima = ex_create("menuitem", "", EX_CHILD, cx + 92, 104, MENU_W - 8, VOCE_H - 2, g_gest, 0, 0);
    ex_create("label", "Memoria (MB)", EX_CHILD, cx, 140, 90, 16, g_gest, 0, 0);
    g_g_ram = ex_create("textbox", "", EX_CHILD, cx + 92, 136, 80, 24, g_gest, ID_M_RAM, 0);
    g_g_auto = ex_create("checkbox", "Parte da solo, dopo", EX_CHILD,
                         cx, 172, 168, 20, g_gest, ID_M_AUTO, 0);
    g_g_sec = ex_create("textbox", "0", EX_CHILD, cx + 172, 168, 44, 24, g_gest, ID_M_SEC, 0);
    ex_create("label", "secondi", EX_CHILD, cx + 222, 172, cw - 222, 16, g_gest, 0, 0);
    ex_create("label", "(con la scrivania, anche se nascosto)", EX_CHILD, cx + 20, 194, cw - 20, 16,
              g_gest, 0, 0);
    g_g_nasc = ex_create("checkbox", "Nascosto: non nel menu", EX_CHILD, cx, 220, cw, 20,
                         g_gest, ID_M_NASC, 0);
    g_g_root = ex_create("checkbox", "Parte da root (chiede la password)", EX_CHILD, cx, 246, cw, 20,
                         g_gest, ID_M_ROOT, 0);

    ex_create("button", "Nuovo gruppo", EX_CHILD, 8, GEST_H - 98, 120, 26, g_gest, ID_M_GRUPPO, 0);
    ex_create("button", "Nuovo programma", EX_CHILD, 134, GEST_H - 98, 140, 26, g_gest, ID_M_PROG, 0);
    ex_create("button", "Togli", EX_CHILD, 280, GEST_H - 98, 80, 26, g_gest, ID_M_TOGLI, 0);
    ex_create("label", "Trascina per spostare.", EX_CHILD, 368, GEST_H - 92, GEST_W - 376, 16,
              g_gest, 0, 0);
    g_g_stato = ex_create("label", "", EX_CHILD, 8, GEST_H - 62, GEST_W - 16, 16, g_gest, 0, 0);
    ex_create("button", "Salva", EX_CHILD, GEST_W - 270, GEST_H - 34, 80, 26, g_gest, ID_M_SALVA, 0);
    ex_create("button", "Applica", EX_CHILD, GEST_W - 182, GEST_H - 34, 80, 26, g_gest, ID_M_APPLICA, 0);
    ex_create("button", "Chiudi", EX_CHILD, GEST_W - 94, GEST_H - 34, 86, 26, g_gest, ID_M_CHIUDI, 0);

    albero_fai();
    gest_scheda(0);
    ex_set_timer(g_gest, 500);
    if (g_menu_errore[0]) {
        char t[360];

        snprintf(t, sizeof(t), "Il file non si legge (%s): qui c'e' %s.", g_menu_errore,
                 g_da_txt ? "il vecchio applicazioni.txt" : "un menu vuoto");
        gest_dico(t);
    } else if (g_elenco) {
        char t[300];

        snprintf(t, sizeof(t), "%s%s", g_elenco, g_da_txt ? " (si crea al primo salvataggio)" : "");
        gest_dico(t);
    }
    ex_default_proc(g_gest, EXM_PAINT, 0, 0);
}
/* -----------------------------------------------------------------------------
 * Il menu di avvio
 *
 * ! E' UNA FINESTRA, NON UN DISEGNO SULLA BARRA. Cosi' sta sopra alle altre
 * senza casi particolari, si chiude distruggendola, e i clic sulle sue voci
 * arrivano come EXM_COMMAND — cioe' con lo stesso meccanismo di tutto il
 * resto, invece che con un calcolo di coordinate a mano.
 * --------------------------------------------------------------------------- */
static long menu_proc(ExWindow f, unsigned int msg, unsigned int wp, long lp);

/* =============================================================================
 * THE SYSTEM LOG (@EXWIN-LOG, 26 September 2026)
 *
 * What the programs of the desktop print — wserver, and everything started
 * from this menu, which inherits the console of the graphics — has stayed in
 * that console's cells since 22 September instead of scrolling over the
 * windows. console_testo() gives it back (SYS_CONSOLE_TESTO), and this window
 * shows it, reading again once a second.
 *
 * ! IT IS NOT MODAL, although «modal» was in the request. On EX-OS a modal
 * window blocks every window of its PROCESS, and the taskbar belongs to this
 * process: a modal log would freeze the taskbar for as long as it is open.
 * It stays above the others instead (EX_TOPMOST is not used either: a log is
 * read side by side with the program that writes it).
 *
 * ! THE TEXT IS REPLACED ONLY WHEN IT CHANGED, and the reader's place is
 * kept: at the bottom it follows the new lines, higher up it stays where it
 * was. Refilling every second regardless would throw the reader back to the
 * top while reading.
 *
 * ! SINCE 27 SEPTEMBER IT IS THE RING, not the screen: console_registro()
 * gives the last 32 KB written, each line with its time and pid, so what
 * scrolled off is still here. On an older kernel (no syscall 215) the window
 * falls back to the screen, console_testo(), as before.
 * ============================================================================= */
#define REG_W       640
#define REG_H       360
#define REG_BUF     32769       /* the kernel's ring (32 KB), and the '\0' */

static ExWindow   g_reg = 0, g_reg_area = 0;
static unsigned int g_reg_firma = 0;

static unsigned int firma(const char *p, int n)
{
    unsigned int h = 2166136261u;
    int i;

    for (i = 0; i < n; i++) h = (h ^ (unsigned char)p[i]) * 16777619u;
    return h ^ (unsigned int)n;
}

static void registro_leggi(int forza)
{
    static char  buf[REG_BUF];
    static int   anello = 1;
    int          n = anello ? console_registro(buf, REG_BUF - 1) : -2;
    unsigned int f, vis = 0, prima, righe;
    int          in_fondo;
    char        *riga, *dopo;

    if (!g_reg_area) return;
    if (n < -1) {                 /* not «no graphics»: no ring, or no right */
        int t = console_testo(buf, REG_BUF - 1);
        if (t >= 0) { anello = 0; n = t; }
    }
    if (n < 0) n = sprintf(buf, "Il registro non si legge: %s\n",
                           n == -1 ? "la grafica non e' accesa"
                                   : "la scrivania e' di un altro utente");
    buf[n] = '\0';

    f = firma(buf, n);
    if (!forza && f == g_reg_firma) return;
    g_reg_firma = f;

    prima    = ex_textarea_get_view(g_reg_area, &vis);
    righe    = ex_textarea_line_count(g_reg_area);
    in_fondo = forza || prima + vis >= righe;

    ex_textarea_clear(g_reg_area);
    for (riga = buf; *riga; riga = dopo) {
        dopo = strchr(riga, '\n');
        if (dopo) *dopo++ = '\0'; else dopo = riga + strlen(riga);
        if (!ex_textarea_add_line(g_reg_area, riga)) break;
    }

    righe = ex_textarea_line_count(g_reg_area);
    if (in_fondo) ex_textarea_scroll_to(g_reg_area, righe > vis ? righe - vis : 0);
    else          ex_textarea_scroll_to(g_reg_area, prima);
    ex_default_proc(g_reg, EXM_PAINT, 0, 0);
    ex_update(g_reg);
}

static long reg_proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    switch (msg) {
    case EXM_CLOSE:
        ex_destroy(g_reg);
        g_reg = g_reg_area = 0;
        return 0;
    case EXM_TIMER:
        registro_leggi(0);
        return 0;
    case EXM_SIZE:
        ex_resize(g_reg_area, EX_X(lp) - 8, EX_Y(lp) - 8);
        break;
    }
    return ex_default_proc(f, msg, wp, lp);
}

static void registro_apri(void)
{
    if (g_reg) { registro_leggi(1); return; }

    g_reg = ex_create("window", "Registro di sistema",
                    EX_CAPTION | EX_BORDER | EX_CLOSEBOX | EX_RESIZABLE,
                    EX_AUTO, EX_AUTO, REG_W, REG_H, 0, 0, reg_proc);
    if (!g_reg) return;
    g_reg_area = ex_create("textarea", "", EX_CHILD, 4, 4, REG_W - 8, REG_H - 8,
                         g_reg, 0, 0);
    if (!g_reg_area) { ex_destroy(g_reg); g_reg = 0; return; }

    ex_set_timer(g_reg, 1000);
    registro_leggi(1);
}

/* =============================================================================
 * SHUTTING DOWN AND RESTARTING WITH THE GRAPHICS ON (@GRAFICA-MODALE, 26 Sept)
 *
 * Asked: from the desktop, «Riavvia» and «Spegni» scrolled text like a
 * terminal. They did, for two reasons: «Riavvia» first switched the desktop
 * off (the server put the screen back to text mode and died) and rebooted
 * after, so the kernel's messages scrolled on the text screen; «Spegni»
 * called reboot() at once, without asking any program to close.
 *
 * Now both go the same way, and the window server is the LAST to stop:
 *   1. a window says what is happening — no close button: it is not a
 *      question;
 *   2. every other program is asked to close, as with its X button
 *      (ex_close_others), and the window lists who is left, from the list
 *      the taskbar already follows;
 *   3. when nobody is left: «syncing the disks», and reboot(), which syncs.
 *
 * ! A PROGRAM THAT DOES NOT CLOSE DOES NOT HOLD THE MACHINE HOSTAGE, and does
 * not lose its work in silence either: after ARR_ATTESA seconds two buttons
 * appear, «Procedi comunque» and «Annulla». A program asking «save?» gets
 * the time to be answered.
 * ============================================================================= */
#define ARR_W       440
#define ARR_H       130
#define ARR_ATTESA  20          /* seconds before offering to go on anyway */
#define ID_ARR_VAI  120
#define ID_ARR_NO   121

static ExWindow   g_arr = 0, g_arr_testo = 0;
static int          g_arr_cosa = -1;        /* EXOS_RB_*, -1 = none in progress */
static unsigned int g_arr_da = 0;           /* uptime_ms() when it started */
static int          g_arr_pulsanti = 0;

static void arr_dico(const char *t)
{
    if (!g_arr) return;
    ex_set_text(g_arr_testo, t);
    ex_default_proc(g_arr, EXM_PAINT, 0, 0);
    ex_update(g_arr);
}

static void arr_fine(void)
{
    if (g_arr) ex_destroy(g_arr);
    g_arr = g_arr_testo = 0;
    g_arr_cosa = -1;
    g_arr_pulsanti = 0;
}

static void arr_esegui(void)
{
    int cosa = g_arr_cosa;

    arr_dico(cosa == EXOS_RB_RESTART ? "Sincronizzo i dischi e riavvio..."
                                     : "Sincronizzo i dischi e spengo...");
    log_seriale(cosa == EXOS_RB_RESTART ? "pm: riavvio, con la grafica accesa"
                                        : "pm: spengo, con la grafica accesa");
    reboot(cosa);

    /* ! BACK HERE ONLY IF THE KERNEL SAID NO: from ExWin, when the desktop
     * is not on a console of this machine. Said in a window: a menu that does
     * nothing looks broken. The programs are already closed — that part
     * cannot be undone, and the text says so. */
    arr_fine();
    log_seriale("pm: il kernel ha rifiutato");
    ex_dlg_avviso(cosa == EXOS_RB_RESTART ? "Riavvio" : "Spegnimento",
                  "I programmi sono stati chiusi, ma il sistema non si "
                  "riavvia ne' si spegne da qui.\n\n"
                  "Lo puo' chiedere root, oppure chi sta a una console di "
                  "questa macchina: da una sessione remota no.");
}

/* The windows of other programs still open, their titles into `nomi`. */
static int arr_restano(char *nomi, unsigned int max)
{
    ExWindowEntry   *v;
    int          n = ex_list_windows(0, 0), i, quante = 0;
    unsigned int io = (unsigned int)getpid();

    nomi[0] = '\0';
    v = (ExWindowEntry *)malloc((unsigned int)(n ? n : 1) * sizeof(ExWindowEntry));
    if (!v) return 0;
    n = ex_list_windows(v, n);
    for (i = 0; i < n; i++) {
        if (v[i].pid == io) continue;
        if (quante++) strncat(nomi, ", ", max - strlen(nomi) - 1);
        strncat(nomi, v[i].titolo, max - strlen(nomi) - 1);
    }
    free(v);
    return quante;
}

static void arr_controlla(void)
{
    char         nomi[160], t[240];
    unsigned int s;

    if (g_arr_cosa < 0 || !g_arr) return;
    if (arr_restano(nomi, sizeof(nomi)) == 0) { arr_esegui(); return; }

    s = (uptime_ms() - g_arr_da) / 1000;
    snprintf(t, sizeof(t), "Aspetto che si chiudano (%u s): %s", s, nomi);
    arr_dico(t);

    if (s >= ARR_ATTESA && !g_arr_pulsanti) {
        g_arr_pulsanti = 1;
        ex_create("button", "Procedi comunque", EX_CHILD,
                ARR_W - 300, ARR_H - 36, 150, 26, g_arr, ID_ARR_VAI, 0);
        ex_create("button", "Annulla", EX_CHILD,
                ARR_W - 140, ARR_H - 36, 120, 26, g_arr, ID_ARR_NO, 0);
        ex_default_proc(g_arr, EXM_PAINT, 0, 0);
        ex_update(g_arr);
    }
}

static long arr_proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    if (msg == EXM_TIMER) { arr_controlla(); return 0; }
    if (msg == EXM_COMMAND && wp == ID_ARR_VAI) { arr_esegui(); return 0; }
    if (msg == EXM_COMMAND && wp == ID_ARR_NO) {
        arr_fine();
        log_seriale("pm: arresto annullato");
        return 0;
    }
    if (msg == EXM_CLOSE) return 0;        /* no X: it is not a question */
    return ex_default_proc(f, msg, wp, lp);
}

static void arresta(int cosa)
{
    const char *titolo = cosa == EXOS_RB_RESTART ? "Riavvio" : "Spegnimento";

    if (g_arr_cosa >= 0) return;            /* one at a time */

    /* ! AT THE BOTTOM, ABOVE THE TASKBAR, NOT IN THE MIDDLE: the middle is
     * where the programs ask «save the changes?» — and that is exactly when
     * this window has something to say. Centred, it sat under the editor's
     * question and could not be seen (tried in QEMU, 26 September 2026). */
    g_arr = ex_create("window", titolo, EX_CAPTION | EX_BORDER | EX_TOPMOST,
                    ((int)g_sw - ARR_W) / 2, (int)g_sh - BARRA_H - ARR_H - 30,
                    ARR_W, ARR_H, 0, 0, arr_proc);
    if (!g_arr) {
        /* No window: do it the old way rather than not at all. */
        reboot(cosa);
        return;
    }
    g_arr_testo = ex_create("label", "", EX_CHILD, 16, 20, ARR_W - 32, 48,
                          g_arr, 0, 0);
    g_arr_cosa = cosa;
    g_arr_da   = uptime_ms();
    g_arr_pulsanti = 0;

    arr_dico("Chiedo ai programmi di chiudersi...");
    log_seriale(cosa == EXOS_RB_RESTART ? "pm: riavvio chiesto dal menu"
                                        : "pm: spegnimento chiesto dal menu");
    ex_close_others();
    ex_set_timer(g_arr, 1000);
}

/* =============================================================================
 * ASKED FIRST (voce 169, the user, 7 December 2026: "comunque e' necessaria
 * una conferma e almeno 3 secondi di attesa con un tasto annulla")
 *
 * Spegni, Riavvia and Esci no longer start at the click. With no program of
 * the user open: "Spegnimento tra 3 secondi..." counting down, Annulla and
 * "Spegni ora" (Invio / Esc); untouched, it goes by itself (the user's
 * choice: a countdown, not a second click). With programs open, they are
 * listed and nothing starts by itself: "Chiudi i programmi e spegni" sends
 * them the close of their X button, and each one asks "save?" itself (Glade
 * did, 7 December) - then arresta() waits for them as before.
 *
 * ! NOT "FILES OPEN": the kernel cannot tell (/proc/PID/fd has no path) and
 * it would not help - an editor does not keep its file open; only the
 * program knows what is unsaved, so the program is asked.
 * ============================================================================= */
#define CONF_W        460
#define CONF_H        150
#define CONF_SECONDI  3
#define CONF_ESCI     (-2)          /* the session, not the machine */
#define ID_CONF_VAI   122
#define ID_CONF_NO    123

static ExWindow g_conf = 0, g_conf_testo = 0;
static int      g_conf_cosa  = -1;  /* EXOS_RB_* or CONF_ESCI, -1 = none */
static int      g_conf_conto = 0;   /* seconds left; 0 = programs open, wait */

static void conf_fine(void)
{
    if (g_conf) ex_destroy(g_conf);
    g_conf = g_conf_testo = 0;
    g_conf_cosa = -1;
}

static void conf_vai(void)
{
    int cosa = g_conf_cosa;

    conf_fine();
    if (cosa == CONF_ESCI) {
        log_seriale("pm: spegnimento della scrivania chiesto dal menu");
        ex_shutdown_desktop();
    } else if (cosa >= 0) arresta(cosa);
}

static void conf_dico(void)
{
    char        t[320], nomi[160];
    const char *cosa = g_conf_cosa == EXOS_RB_RESTART ? "Riavvio"
                     : g_conf_cosa == CONF_ESCI ? "Uscita dalla sessione" : "Spegnimento";

    if (!g_conf) return;
    if (g_conf_conto > 0)
        snprintf(t, sizeof(t), "%s tra %d second%s...\n\nInvio per subito, Esc per annullare.",
                 cosa, g_conf_conto, g_conf_conto == 1 ? "o" : "i");
    else {
        (void)arr_restano(nomi, sizeof(nomi));
        snprintf(t, sizeof(t), "Programmi aperti: %s.\n\nVerranno chiusi: ognuno chiede se "
                 "salvare le modifiche.", nomi);
    }
    ex_set_text(g_conf_testo, t);
    ex_default_proc(g_conf, EXM_PAINT, 0, 0);
    ex_update(g_conf);
}

static long conf_proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    if (msg == EXM_TIMER) {
        char nomi[160];

        if (g_conf_conto <= 0) return 0;
        /* a program opened during the countdown: no longer by itself */
        if (arr_restano(nomi, sizeof(nomi)) > 0) g_conf_conto = 0;
        else if (--g_conf_conto == 0) { conf_vai(); return 0; }
        conf_dico();
        return 0;
    }
    if ((msg == EXM_COMMAND && wp == ID_CONF_VAI) || (msg == EXM_KEY && ((wp & KBD_KEY_MASK) == '\r' || (wp & KBD_KEY_MASK) == '\n'))) {
        conf_vai();
        return 0;
    }
    if ((msg == EXM_COMMAND && wp == ID_CONF_NO) || (msg == EXM_KEY && (wp & KBD_KEY_MASK) == 27u) ||
        msg == EXM_CLOSE) {
        conf_fine();
        log_seriale("pm: arresto annullato");
        return 0;
    }
    return ex_default_proc(f, msg, wp, lp);
}

static void conferma(int cosa)
{
    char        nomi[160];
    int         aperti;
    const char *titolo = cosa == EXOS_RB_RESTART ? "Riavvio"
                       : cosa == CONF_ESCI ? "Uscita" : "Spegnimento";
    const char *vai;

    if (g_conf || g_arr_cosa >= 0) return;          /* one at a time */
    aperti = arr_restano(nomi, sizeof(nomi));
    if (aperti)
        vai = cosa == EXOS_RB_RESTART ? "Chiudi i programmi e riavvia"
            : cosa == CONF_ESCI ? "Chiudi i programmi ed esci" : "Chiudi i programmi e spegni";
    else
        vai = cosa == EXOS_RB_RESTART ? "Riavvia ora" : cosa == CONF_ESCI ? "Esci ora" : "Spegni ora";

    g_conf = ex_create("window", titolo, EX_CAPTION | EX_BORDER | EX_CLOSEBOX | EX_TOPMOST,
                     ((int)g_sw - CONF_W) / 2, ((int)g_sh - CONF_H) / 2,
                     CONF_W, CONF_H, 0, 0, conf_proc);
    if (!g_conf) return;    /* no window, no question: nothing happens */
    g_conf_cosa  = cosa;
    g_conf_conto = aperti ? 0 : CONF_SECONDI;
    g_conf_testo = ex_create("label", "", EX_CHILD, 16, 16, CONF_W - 32, 64, g_conf, 0, 0);
    ex_create("button", vai, EX_CHILD, CONF_W - 380, CONF_H - 40, 240, 28, g_conf, ID_CONF_VAI, 0);
    ex_create("button", "Annulla", EX_CHILD, CONF_W - 130, CONF_H - 40, 114, 28, g_conf, ID_CONF_NO, 0);
    conf_dico();
    ex_set_timer(g_conf, 1000);
    log_seriale(cosa == EXOS_RB_RESTART ? "pm: riavvio chiesto, attendo conferma"
              : cosa == CONF_ESCI ? "pm: uscita chiesta, attendo conferma"
              : "pm: spegnimento chiesto, attendo conferma");
}

/* ! THE MENU'S ICONS ARE A CHOICE (pm 0.028, voce 80, the user, 7 November
 * 2026): «in a certain context» the plain list is right, so a checkbox in
 * Impostazioni > Scrivania turns them off; ON by default, a fresh install
 * shows them. Saved in pm.cfg as `icone_menu`. Off, the entries are drawn
 * with no icon at all - not a blank square where the icon would be. */
static int g_vedi_icone = 1;

/* =============================================================================
 * THE SCREEN SAVER (voce 116, the user, 23 November 2026)
 *
 * pm is there for the whole session, so pm counts: every 2 s, from the bar's
 * timer, attivita_da() (the kernel's time since the last key or mouse move,
 * the clock of dpms.drv too) against the minutes chosen; past them it starts
 * /exwin/bin/salvaschermo, which ends by itself at the first touch. The
 * window server is not involved.
 *
 * ! THE SCREEN GOES OFF THROUGH dpms.drv, which already does it per card
 * (nv50, vga): this panel only says after how long (-dopo:M now, -install M
 * at every boot). Only root may: anybody else is told so. "Non cambiare" is
 * the default because the panel cannot know what the service was told.
 * ============================================================================= */
static const char *const SS_TIPI[] = { "Nessuno", "Scritta", "Cerchio" };
static const unsigned int SS_MINUTI[] = { 1, 2, 3, 5, 10, 15, 20, 30, 60 };
static const int SCHERMO_MIN[] = { -1, 0, 5, 10, 15, 30, 60 };  /* -1 non cambiare, 0 mai */
#define SS_N_MINUTI   (sizeof(SS_MINUTI) / sizeof(SS_MINUTI[0]))
#define SCHERMO_N     (sizeof(SCHERMO_MIN) / sizeof(SCHERMO_MIN[0]))
static int          g_ss_tipo = 0;          /* index in SS_TIPI */
static unsigned int g_ss_minuti = 10;
static char         g_ss_testo[128] = "EX-OS";
static int          g_ss_pid = -1;
static ExWindow     g_ss_c_tipo = 0, g_ss_c_minuti = 0, g_ss_c_testo = 0,
                    g_ss_c_schermo = 0, g_ss_avviso = 0;
static void ss_avvia(void);

/* =============================================================================
 * IL MENU DALLA TASTIERA (9 ottobre 2026)
 *
 * Il tasto Windows o Ctrl+Esc lo aprono; le frecce su e giu' scelgono, la
 * freccia a destra (o Invio, o lo spazio) entra in un gruppo, quella a
 * sinistra o Esc ne esce, Invio o lo spazio avviano, Esc chiude.
 *
 * Le voci sono bottoni del toolkit, e «scelta» vuol dire «ha il fuoco»: cosi'
 * il riquadro lo disegna il toolkit, ed e' lo stesso che si vede col Tab.
 * Ogni livello tiene le sue righe nell'ordine in cui stanno sullo schermo
 * (voce 140: i gruppi dentro i gruppi aprono un livello in piu', di lato).
 * ============================================================================= */
static int liv_di(ExWindow f)
{
    int i;

    for (i = 0; i < g_liv_n; i++) if (g_liv[i].fin == f) return i;
    return -1;
}

static void liv_voce(Livello *L, ExWindow b, unsigned int id)
{
    if (L->n == L->posti) {
        int           np = L->posti ? L->posti * 2 : 16;
        ExWindow     *nv = (ExWindow *)realloc(L->voce, (size_t)np * sizeof(ExWindow));
        unsigned int *ni;

        if (!nv) return;
        L->voce = nv;
        ni = (unsigned int *)realloc(L->id, (size_t)np * sizeof(unsigned int));
        if (!ni) return;
        L->id = ni;
        L->posti = np;
    }
    L->voce[L->n] = b;
    L->id[L->n++] = id;
}

static Livello *liv_nuovo(ExWindow fin, ExAppNode *g, int y)
{
    Livello *L;

    if (g_liv_n == g_liv_posti) {
        int      np = g_liv_posti ? g_liv_posti * 2 : 4;
        Livello *nl = (Livello *)realloc(g_liv, (size_t)np * sizeof(Livello));

        if (!nl) return 0;
        g_liv = nl;
        g_liv_posti = np;
    }
    L = &g_liv[g_liv_n++];
    memset(L, 0, sizeof(*L));
    L->fin = fin;
    L->gruppo = g;
    L->y = y;
    return L;
}

/* Closes the levels from `da` on; 0 = the whole menu. ! A SIDE LIST GOES
 * WITH ITS PARENT: left on the screen it would belong to nothing, and still
 * start its programs. */
static void livelli_chiudi(int da)
{
    if (da < 0) da = 0;
    while (g_liv_n > da) {
        Livello *L = &g_liv[--g_liv_n];

        if (L->fin) ex_destroy(L->fin);
        free(L->voce);
        free(L->id);
        memset(L, 0, sizeof(*L));
    }
    if (da == 0) {
        g_menu = 0;
        g_da_tastiera = 0;
        g_nodi_n = 0;
    }
}

static void menu_chiudi(void)
{
    livelli_chiudi(0);
}

static unsigned int nodo_id(ExAppNode *n)
{
    if (g_nodi_n == g_nodi_posti) {
        unsigned int np = g_nodi_posti ? g_nodi_posti * 2 : 32;
        ExAppNode  **nn = (ExAppNode **)realloc(g_nodi, (size_t)np * sizeof(ExAppNode *));

        if (!nn) return 0;
        g_nodi = nn;
        g_nodi_posti = np;
    }
    g_nodi[g_nodi_n] = n;
    return ID_NODO + g_nodi_n++;
}

static ExAppNode *nodo_di(unsigned int id)
{
    return (id >= ID_NODO && id - ID_NODO < g_nodi_n) ? g_nodi[id - ID_NODO] : 0;
}

/* (0.032, voce 122) a "menuitem" of exwin.so: the icon in a square button
 * on the left, the name beside it, a triangle on the groups (EX_SUBMENU) */
static ExWindow crea_voce_st(const char *testo, int x, int y, int w, int h,
                             ExWindow padre, unsigned int id, unsigned int st)
{
    ExWindow b = ex_create("menuitem", testo, EX_CHILD | st, x, y, w, h, padre, id, 0);
    int      l = liv_di(padre);

    if (b && l >= 0) liv_voce(&g_liv[l], b, id);
    return b;
}

static ExWindow crea_voce(const char *testo, int x, int y, int w, int h,
                          ExWindow padre, unsigned int id)
{
    return crea_voce_st(testo, x, y, w, h, padre, id, 0);
}

/* One row of the tree: a group opens a list beside it, a program starts. */
static void voce_nodo(ExAppNode *c, ExWindow fin, int riga)
{
    unsigned int id = nodo_id(c);
    ExWindow     b;

    if (!id) return;
    b = crea_voce_st(c->name, 4, 4 + riga * VOCE_H, MENU_W - 8, VOCE_H - 2, fin, id,
                     c->group ? EX_SUBMENU : 0);
    if (b && g_vedi_icone) ex_set_icon(b, icona_nodo(c), ICONA_LATO);
}

static long menu_proc(ExWindow f, unsigned int msg, unsigned int wp, long lp);

/* Apre l'elenco di un gruppo ACCANTO alla sua voce, al livello `l`.
 *
 * ! SI APRE AL CLIC E NON AL PASSAGGIO DEL PUNTATORE (il server manda il
 * movimento solo a chi lo chiede), e STA ACCANTO, NON SOPRA: il menu resta
 * visibile, cosi' si vede DA DOVE si e' scesi - i menu a cascata di ogni
 * scrivania dal 1990 in poi. Un gruppo dentro un gruppo apre un elenco in
 * piu', di fianco al suo. */
static void gruppo_apri(ExAppNode *g, int l, int y_voce)
{
    ExAppNode *c;
    ExWindow   fin;
    int        n = 0, h, x, y, riga = 0;

    livelli_chiudi(l);
    for (c = g->first; c; c = c->next) n++;
    h = (n ? n : 1) * VOCE_H + 8;

    /* ! SI ALZA SE NON CI STA, invece di finire sotto il bordo dello schermo. */
    y = y_voce;
    if (y + h > (int)g_sh - BARRA_H) y = (int)g_sh - BARRA_H - h - 2;
    if (y < 0) y = 0;
    x = 4 + l * (MENU_W + 2);
    if (x + MENU_W > (int)g_sw) x = (int)g_sw - MENU_W;
    if (x < 0) x = 0;

    fin = ex_create("window", "", EX_BORDER | EX_TOPMOST, x, y, MENU_W, h, 0, 0, menu_proc);
    if (!fin) return;
    ex_track_mouse_hover(fin, 1);       /* the row under the pointer lights up */
    if (!liv_nuovo(fin, g, y)) { ex_destroy(fin); return; }
    if (!g->first)
        ex_create("label", "(vuoto)", EX_CHILD, 12, 8, MENU_W - 24, VOCE_H - 8, fin, 0, 0);
    for (c = g->first; c; c = c->next) voce_nodo(c, fin, riga++);
    ex_default_proc(fin, EXM_PAINT, 0, 0);
    ex_update(fin);
}

static void menu_apri(void)
{
    ExAppNode *c;
    int        righe = 0, riga = 0, h;

    if (g_menu) { menu_chiudi(); return; }   /* premuto due volte: si chiude */
    menu_rileggi();

    /* ! «ESCI» E «SPEGNI» CI SONO ANCHE SENZA APPLICAZIONI: un menu che si
     * rifiutasse di aprirsi perche' l'elenco e' vuoto lascerebbe senza modo
     * di uscire dalla grafica. Sei voci sotto la riga: Informazioni,
     * Impostazioni, Registro, Esci, Riavvia, Spegni. In cima le voci del
     * menu nell'ordine del file (voce 140): i gruppi aprono un elenco di
     * lato, i programmi partono. */
    for (c = g_am ? g_am->menu.first : 0; c; c = c->next) righe++;
    h = righe * VOCE_H + 8 + 6 * VOCE_H + 6;

    {
        int y = (int)g_sh - BARRA_H - h - 2;

        if (y < 0) y = 0;
        g_menu = ex_create("window", "", EX_BORDER | EX_TOPMOST,
                           4, y, MENU_W, h, 0, 0, menu_proc);
        if (!g_menu) return;
        ex_track_mouse_hover(g_menu, 1);    /* the row under the pointer lights up */
        if (!liv_nuovo(g_menu, g_am ? &g_am->menu : 0, y)) { ex_destroy(g_menu); g_menu = 0; return; }
    }
    for (c = g_am ? g_am->menu.first : 0; c; c = c->next) voce_nodo(c, g_menu, riga++);

    /* Una riga a separare le applicazioni da cio' che spegne le cose: sono
     * due categorie diverse, e un clic sbagliato costa molto di piu' da una
     * parte che dall'altra. */
    ex_create("separator", "", EX_CHILD,
            6, 6 + (int)riga * VOCE_H, MENU_W - 12, 2, g_menu, 0, 0);

    /* ! «INFORMAZIONI SU» STA CON LE COSE CHE SA FARE LA SCRIVANIA, sotto la
     * riga, e non fra le applicazioni: la scrivania non ha una barra dei menu
     * dove metterla — la sua barra e' quella delle finestre aperte — e questo
     * e' l'unico menu che ha. */
    crea_voce("Informazioni su",
            4, 10 + (int)riga * VOCE_H, MENU_W - 8, VOCE_H - 2,
            g_menu, ID_INFO);
    crea_voce("Impostazioni...",
            4, 10 + (int)(riga + 1) * VOCE_H, MENU_W - 8, VOCE_H - 2,
            g_menu, ID_IMPOST);
    /* The desktop's log (@EXWIN-LOG): with the things the desktop knows how
     * to do, before the ones that stop it. */
    crea_voce("Registro di sistema",
            4, 10 + (int)(riga + 2) * VOCE_H, MENU_W - 8, VOCE_H - 2,
            g_menu, ID_REGISTRO);
    crea_voce("Esci",
            4, 10 + (int)(riga + 3) * VOCE_H, MENU_W - 8, VOCE_H - 2,
            g_menu, ID_ESCI);
    /* ! «RIAVVIA» STA FRA «ESCI» E «SPEGNI», ed e' il posto giusto per due
     * ragioni. La prima e' l'ordine di gravita': si esce dalla scrivania, si
     * riavvia la macchina, si spegne la macchina — ogni voce costa piu' della
     * precedente, e chi sbaglia mira di una riga sbaglia di poco.
     *
     * La seconda e' che oggi «Esci» e «Riavvia» sono quasi la stessa cosa, e
     * si e' visto usandolo: uscendo dalla scrivania la scheda torna in modo
     * testo e `exwin` rifiuta di ripartire — la modalita' grafica la imposta
     * Stage 2 col BIOS, e da qui quella porta e' chiusa (vedi DIREZIONE.md).
     * Per rivedere la scrivania bisogna riavviare, e finche' e' cosi' quel
     * comando deve stare nel menu invece che in una console di testo che chi
     * e' nella grafica non sta guardando. */
    crea_voce("Riavvia",
            4, 10 + (int)(riga + 4) * VOCE_H, MENU_W - 8, VOCE_H - 2,
            g_menu, ID_RIAVVIA);
    crea_voce("Spegni",
            4, 10 + (int)(riga + 5) * VOCE_H, MENU_W - 8, VOCE_H - 2,
            g_menu, ID_SPEGNI);

    ex_default_proc(g_menu, EXM_PAINT, 0, 0);
}

/* =============================================================================
 * LE IMPOSTAZIONI — per ora una sola: la risoluzione
 *
 * ! IL MECCANISMO C'ERA GIA' TUTTO, e questa finestra non lo rifa': lo chiama.
 * `/dev/svga.drv <modo>` scrive due cose che devono restare d'accordo — la
 * voce `svga` in kernel.cfg, che e' la configurazione, e un byte dentro Stage
 * 2 marcato dalla firma 'SVGAMODE', che e' il recapito per chi si avvia prima
 * che esista un filesystem. Rifarlo qui vorrebbe dire una seconda verita'
 * accanto a quella vera.
 *
 * ! E IL NUOVO MODO ARRIVA AL RIAVVIO, non adesso: la modalita' video la
 * imposta Stage 2 con il BIOS, in modo reale, e quando la scrivania gira
 * quella porta e' chiusa da un pezzo. Dirlo e' meta' del lavoro — una finestra
 * che sembra non aver fatto niente e' peggio di una che non c'e'.
 * ========================================================================== */
static ExWindow g_impost = 0;
static ExWindow g_impost_sfondo = 0;  /* the label with the current image */

/* Defined with the desktop, further down (@PM-SFONDO). */
static void sfondo_scegli(void);
static void sfondo_niente(void);
static void sfondo_etichetta(void);
static void sfondo_modo(int modo);

/* How the image sits on the desktop: the word in pm.cfg, and the button. The
 * order is the toolkit's, EX_IMAGE_TOPLEFT..EX_IMAGE_TILE. */
static const char *const DISPOSIZIONI[4]   = { "angolo", "centro", "allarga", "ripeti" };
static const char *const DISPOSIZIONI_T[4] = { "Angolo", "Centro", "Allarga", "Ripeti" };
static int g_sfondo_modo = EX_IMAGE_TOPLEFT;


/* L'intro all'avvio: la variabile e chi la salva stanno piu' sotto, con lo
 * sfondo, nello stesso file di configurazione. */
static int      g_suono_avvio;
static int      sfondo_salva(void);
static ExWindow g_impost_suono = 0;

/* ! CHE COSA PARTE CON LA SCRIVANIA SI SCEGLIE (@AVVIO-SCRIVANIA, 10 ottobre
 * 2026). L'orologio e l'icona del volume erano fissi: l'utente vuole poterli
 * accendere e spegnere dal pannello, come il suono d'avvio. Stanno nello
 * stesso pm.cfg, per utente. L'icona del volume compare e sparisce subito;
 * l'orologio e' un processo a parte e vale dal prossimo avvio della
 * scrivania - e lo dice la finestra. */
static int      g_vedi_orologio = 1, g_vedi_volume = 1;
static ExWindow g_impost_orologio = 0, g_impost_volume = 0, g_impost_icone = 0;
/* (0.035, voce 139 D14) the pointer's size: 0 automatic (48 above 1600
 * pixels of width), 32, 48; `puntatore` in pm.cfg, sent to the server */
static ExWindow g_impost_punt = 0;
static int      g_punt_misura = 0;
static const char *const PUNT_VOCI[3] = {
    "Automatica (48 sopra i 1600 pixel)", "Normale (32 pixel)", "Grande (48 pixel)"
};
static const int PUNT_LATI[3] = { 0, 32, 48 };
static ExWindow g_barra_f = 0;      /* la barra, per ridisegnarla da qui */

/* =============================================================================
 * THE VIDEO TAB (@PANNELLO-VIDEO / @RISOLUZIONI, 17 October 2026)
 *
 * The user: the list of ALL the modes the card offers, not four buttons; a
 * Test button with 30 seconds to accept or cancel, and back to the old mode
 * without an answer; Apply to keep one. What cannot be done, said in the
 * plan of 9 October: the mode is set by Stage 2 through the BIOS before the
 * kernel runs, so a test is a REBOOT - `svga.drv -prova` keeps the old mode,
 * this desktop asks at the next start (video_prova_chiedi), and the guard
 * started by /boot/avvio.sh puts it back when nobody answers, the black
 * screen included. 16 and 256 colours are not offered: the window server
 * draws at 16, 24 and 32 bits only.
 * ============================================================================= */
#define IMP_W 470
#define IMP_H 480
#define SCH_MAX 32
#define PROVA_F "/boot/svgaprov.cfg"
#define VISTA_F "/boot/svgavist.cfg"

#define SCHEDE 4
static ExWindow g_sch[SCHEDE][SCH_MAX];
static int      g_sch_n[SCHEDE];
static ExWindow g_v_lista = 0;
static VideoModo g_v[64];
static int      g_v_n = 0, g_v_da_scheda = 0;

static void metti(int scheda, ExWindow c)
{
    /* ! A CONTROL LEFT OUT IS NEVER HIDDEN and sits over every tab: the
     * screen saver went past 16 in Scrivania and showed everywhere (pm
     * 0.031, 25 November 2026). Raise SCH_MAX, and say it in the log. */
    if (!c) return;
    if (g_sch_n[scheda] < SCH_MAX) g_sch[scheda][g_sch_n[scheda]++] = c;
    else log_seriale("pm: troppi controlli in una scheda di Impostazioni, alzare SCH_MAX");
}

static void scheda_mostra(int n)
{
    int k, i;

    for (k = 0; k < SCHEDE; k++)
        for (i = 0; i < g_sch_n[k]; i++) ex_set_visible(g_sch[k][i], k == n);
    if (g_impost) ex_default_proc(g_impost, EXM_PAINT, 0, 0);
}

/* =============================================================================
 * Applicazioni: which program opens which type of file or address (voce 109,
 * 21 November 2026). The user: a tab in Impostazioni where every type of file
 * and every protocol has its program, one by default, which the user changes.
 *
 * ! THE RULE STAYS IN THE TOOLKIT (ex_types, ex_type_set): the file manager
 * and the desktop open files with ex_open_file, which reads the same two
 * files. This tab only shows them and writes the choice, which counts at the
 * next double click, with no restart.
 * ============================================================================= */
static ExWindow g_a_gruppo = 0, g_a_lista = 0, g_a_avviso = 0;
static ExTipo  *g_tipi = 0;
static int      g_tipi_n = 0;
static int     *g_a_riga = 0;          /* row of the list -> index in g_tipi */
static int      g_a_righe = 0;

static void app_tipi_leggi(void)
{
    int n = ex_types(0, 0);

    free(g_tipi); free(g_a_riga);
    g_tipi = 0; g_a_riga = 0; g_tipi_n = g_a_righe = 0;
    if (n <= 0) return;
    g_tipi   = (ExTipo *)malloc((size_t)n * sizeof(ExTipo));
    g_a_riga = (int *)malloc((size_t)n * sizeof(int));
    if (!g_tipi || !g_a_riga) { free(g_tipi); free(g_a_riga); g_tipi = 0; g_a_riga = 0; return; }
    g_tipi_n = ex_types(g_tipi, n);
    if (g_tipi_n > n) g_tipi_n = n;       /* a type added in between: next time */
}

/* the program file is there, on the disk or on the CD */
static int app_c_e(const char *p)
{
    struct stat st;
    char        c[220];

    if (!p[0]) return 0;
    if (stat(p, &st) == 0 && S_ISREG(st.st_mode)) return 1;
    snprintf(c, sizeof(c), "/cdrom%s", p);
    return stat(c, &st) == 0 && S_ISREG(st.st_mode);
}

static void app_riga_testo(const ExTipo *t, char *r, unsigned int max)
{
    const char *p = t->scelto[0] ? t->scelto : t->predefinito, *b = strrchr(p, '/');
    size_t      l = strlen(t->tipo);
    char        nome[24];

    if (l && t->tipo[l - 1] == ':') snprintf(nome, sizeof(nome), "%s//", t->tipo);
    else if (!strcmp(t->tipo, "/")) snprintf(nome, sizeof(nome), "cartelle");   /* voce 118 */
    else snprintf(nome, sizeof(nome), ".%s", t->tipo);
    snprintf(r, max, "%-10s %s%s", nome, !p[0] ? "(nessun programma)" : b ? b + 1 : p,
             !p[0] ? "" : !app_c_e(p) ? "  (non installato)" : t->scelto[0] ? "  (scelto)" : "");
}

static void app_lista_fai(unsigned int tieni)
{
    const char *g;
    char        r[200];
    int         i;

    if (!g_a_lista || !g_a_gruppo) return;
    ex_list_clear(g_a_lista);
    g_a_righe = 0;
    g = ex_item_text(g_a_gruppo, ex_item_get_selected(g_a_gruppo));
    for (i = 0; g && i < g_tipi_n; i++) {
        if (strcmp(g_tipi[i].gruppo, g)) continue;
        app_riga_testo(&g_tipi[i], r, sizeof(r));
        ex_list_add(g_a_lista, r);
        /* (0.035, voce 145) the type's icon, the file manager's own */
        {
            size_t l = strlen(g_tipi[i].tipo);

            if (!strcmp(g_tipi[i].tipo, "/"))
                ex_list_set_icon(g_a_lista, (unsigned int)g_a_righe, ex_file_icon("", S_IFDIR, 16));
            else if (l && g_tipi[i].tipo[l - 1] != ':') {
                char n[24];

                snprintf(n, sizeof(n), "x.%s", g_tipi[i].tipo);
                ex_list_set_icon(g_a_lista, (unsigned int)g_a_righe, ex_file_icon(n, 0, 16));
            }
        }
        g_a_riga[g_a_righe++] = i;
    }
    if (g_a_righe) ex_list_select(g_a_lista, tieni < (unsigned int)g_a_righe ? tieni : 0);
    ex_default_proc(g_impost, EXM_PAINT, 0, 0);
}

static void app_gruppi_fai(void)
{
    int i, j;

    ex_items_clear(g_a_gruppo);
    for (i = 0; i < g_tipi_n; i++) {
        for (j = 0; j < i && strcmp(g_tipi[j].gruppo, g_tipi[i].gruppo); j++) ;
        if (j == i) ex_item_add(g_a_gruppo, g_tipi[i].gruppo);
    }
    ex_item_select(g_a_gruppo, 0);
}

static void app_dico(const char *t)
{
    if (g_a_avviso) ex_set_text(g_a_avviso, t);
    ex_default_proc(g_impost, EXM_PAINT, 0, 0);
}

/* Scegli il programma... (scegli = 1) or Predefinito (scegli = 0) */
static void app_cambia(int scegli)
{
    unsigned int s = ex_list_get_selected(g_a_lista);
    ExTipo      *t;
    char         perc[200], msg[160];

    if (s >= (unsigned int)g_a_righe) { app_dico("Scegli prima una riga."); return; }
    t = &g_tipi[g_a_riga[s]];
    if (scegli) {
        snprintf(perc, sizeof(perc), "%s", t->scelto[0] ? t->scelto : t->predefinito[0] ? t->predefinito : "/exwin/bin/");
        if (!ex_dlg_apri(perc, sizeof(perc))) { app_dico("Nessun cambiamento."); return; }
        if (!app_c_e(perc)) { app_dico("Quel programma non c'e'."); return; }
    } else if (!t->scelto[0]) { app_dico("E' gia' il programma predefinito."); return; }
    snprintf(msg, sizeof(msg), "%s%s: %s", t->tipo[strlen(t->tipo) - 1] == ':' || !strcmp(t->tipo, "/") ? "" : ".",
             !strcmp(t->tipo, "/") ? "cartelle" : t->tipo,
             scegli ? perc : "torna il predefinito");
    if (!ex_type_set(t->tipo, scegli ? perc : 0)) {
        app_dico("Non riesco a scrivere /boot/tipi.cfg.");
        return;
    }
    app_tipi_leggi();
    app_lista_fai(s);
    app_dico(msg);
}

/* =============================================================================
 * NUOVO TIPO (0.035, voce 145, D3; the user: "se un giorno ci fosse un nuovo
 * tipo si dovrebbe poter aggiungere dalla finestra opzioni tipi di file")
 *
 * Three questions: the extensions, the icon - picked from the icons of
 * /exwin/icon/tipi shown big, the list's icon view - and the program, which
 * may wait. The icon goes in /boot/tipi-icone.cfg (ex_file_icon_set), the
 * program in /boot/tipi.cfg (ex_type_set): the type shows among "Altri".
 * Both files are root's, as the programs' choices are.
 * ============================================================================= */
static int g_nt_fatto = 0;

static long nt_proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    if (msg == EXM_CLOSE) { g_nt_fatto = -1; return 0; }
    if (msg == EXM_COMMAND && wp == ID_NT_OK) { g_nt_fatto = 1; return 0; }
    if (msg == EXM_COMMAND && wp == ID_NT_NO) { g_nt_fatto = -1; return 0; }
    if (msg == EXM_COMMAND && wp == ID_NT_LISTA && EX_IS_OPEN(lp)) { g_nt_fatto = 1; return 0; }
    return ex_default_proc(f, msg, wp, lp);
}

/* the icons there are: "testo" for testo.ico, not the <name>16.ico */
static int nt_icone(char (*v)[32], int max)
{
    static const char *const dove[2] = { "/exwin/icon/tipi", "/cdrom/exwin/icon/tipi" };
    DirEntry e[8];
    int      d, n, k, start, quante = 0;

    for (d = 0; d < 2 && quante == 0; d++)
        for (start = 0; (n = listdir_from(dove[d], e, 8, start)) > 0; start += n) {
            for (k = 0; k < n && quante < max; k++) {
                size_t l = strlen(e[k].name);

                if (e[k].is_dir || l < 5 || l - 4 >= 32 || strcmp(e[k].name + l - 4, ".ico")) continue;
                if (l >= 6 && !strcmp(e[k].name + l - 6, "16.ico")) continue;
                memcpy(v[quante], e[k].name, l - 4);
                v[quante][l - 4] = '\0';
                quante++;
            }
            if (n < 8) break;
        }
    return quante;
}

static void app_nuovo_tipo(void)
{
    char        est[120], prog[200], msg[200], ic[32] = "";
    char        (*nomi)[32] = (char (*)[32])malloc(64 * 32);
    int         n, i, aggiunti = 0;
    ExWindow    f, l;
    ExMsg       m;
    char       *p, *t;

    if (!nomi) return;
    est[0] = '\0';
    if (!ex_dlg_chiedi("Nuovo tipo", "Le estensioni, separate da spazi (es. kra psd):", "Avanti",
                       est, sizeof(est)) || !est[0]) { free(nomi); return; }
    n = nt_icone(nomi, 64);
    if (n == 0) { app_dico("Non trovo le icone in /exwin/icon/tipi."); free(nomi); return; }

    f = ex_create("window", "Nuovo tipo: l'icona", EX_CAPTION | EX_BORDER | EX_CLOSEBOX,
                  EX_AUTO, EX_AUTO, 420, 330, 0, 0, nt_proc);
    if (!f) { free(nomi); return; }
    l = ex_create("list", "", EX_CHILD, 10, 10, 400, 236, f, ID_NT_LISTA, 0);
    ex_list_set_view(l, 48);
    for (i = 0; i < n; i++) {
        char perc[80];

        ex_list_add(l, nomi[i]);
        snprintf(perc, sizeof(perc), "/exwin/icon/tipi/%s.ico", nomi[i]);
        if (access(perc, F_OK) != 0)
            snprintf(perc, sizeof(perc), "/cdrom/exwin/icon/tipi/%s.ico", nomi[i]);
        ex_list_set_icon(l, (unsigned int)i, ex_icon_open(perc));
    }
    ex_create("label", "Doppio clic o Avanti sull'icona scelta.", EX_CHILD, 10, 254, 400, 18, f, 0, 0);
    ex_create("button", "Avanti",  EX_CHILD, 420 - 196, 282, 84, 28, f, ID_NT_OK, 0);
    ex_create("button", "Annulla", EX_CHILD, 420 - 104, 282, 84, 28, f, ID_NT_NO, 0);
    ex_set_focus(l);
    ex_default_proc(f, EXM_PAINT, 0, 0);
    ex_update(f);
    g_nt_fatto = 0;
    while (g_nt_fatto == 0 && ex_get_message(&m)) ex_dispatch(&m);
    if (g_nt_fatto == 1) {
        unsigned int s = ex_list_get_selected(l);

        if (s < (unsigned int)n) snprintf(ic, sizeof(ic), "%s", nomi[s]);
    }
    ex_destroy(f);
    free(nomi);
    if (!ic[0]) { app_dico("Nessun tipo aggiunto."); return; }

    prog[0] = '\0';
    {
        static const char *const voci[2] = { "Scegli...", "Per ora nessuno" };

        if (ex_dlg_scegli("Nuovo tipo", "Con che programma si aprono?", voci, 2) == 0) {
            snprintf(prog, sizeof(prog), "/exwin/bin/");
            if (!ex_dlg_apri(prog, sizeof(prog)) || !app_c_e(prog)) prog[0] = '\0';
        }
    }

    for (p = est; *p; ) {
        while (*p == ' ' || *p == '.' || *p == ',') p++;
        if (!*p) break;
        t = p;
        while (*p && *p != ' ' && *p != ',') { if (*p >= 'A' && *p <= 'Z') *p = (char)(*p + 32); p++; }
        if (*p) *p++ = '\0';
        if (strlen(t) >= 16 || strchr(t, '|') || strchr(t, '/')) continue;
        if (!ex_file_icon_set(t, ic)) {
            app_dico("Non riesco a scrivere /boot/tipi-icone.cfg (serve root).");
            return;
        }
        if (prog[0]) ex_type_set(t, prog);
        aggiunti++;
    }
    snprintf(msg, sizeof(msg), "%d tipi con l'icona \"%s\"%s%s.", aggiunti, ic,
             prog[0] ? ", aperti con " : ", senza programma", prog[0] ? prog : "");
    app_tipi_leggi();
    app_gruppi_fai();
    app_lista_fai(0);
    app_dico(msg);
}

/* The entries of the list: the card's modes, sorted, one per size and
 * colour count (24 and 32 bits are the same "16 milioni" to whoever
 * chooses: Stage 2 takes the deeper), then "testo". Without the card's list
 * (the machine started in text mode) the four of always. */
/* (0.040, voce 184) the card's driver offers its modes and changes them
 * while the desktop runs ("video", drivers/accel/video_proto.h): its name
 * ("bga", "nv50") and its list; 0 = no such driver, the old way. */
static char g_v_driver[16];

static int video_driver_mio(const IpcMessage *m, void *dato)
{
    if (m->tipo == VID_MSG_MODI_R && m->sender_pid == *(unsigned int *)dato) return IPC_MIO;
    return IPC_ALTRUI;
}

static int video_dal_driver(VideoModo *m, int max)
{
    static VidModi r;               /* 1.2 KB: not on pm's stack */
    VidChiediModi  q;
    IpcMessage     meta;
    int            pid = ipc_lookup(VID_SERVIZIO), n = 0;
    unsigned int   chi, i;

    g_v_driver[0] = 0;
    if (pid <= 0) return 0;
    chi = (unsigned int)pid;
    q.da = 0;
    do {
        memset(&r, 0, sizeof(r));
        if (ipc_send(chi, VID_MSG_MODI, &q, sizeof(q)) < 0 ||
            ipc_scegli(video_driver_mio, &chi, &meta, &r, sizeof(r), 2000) < 0) return 0;
        for (i = 0; i < r.n && n < max; i++) {
            memset(&m[n], 0, sizeof(m[n]));
            m[n].larghezza = r.modi[i].larghezza;
            m[n].altezza   = r.modi[i].altezza;
            m[n].bit       = r.modi[i].bit;
            n++;
        }
        q.da += r.n;
    } while (r.n > 0 && q.da < r.totale && n < max);
    memcpy(g_v_driver, r.nome, sizeof(g_v_driver) - 1);
    g_v_driver[sizeof(g_v_driver) - 1] = 0;
    return n;
}

static int video_lista_fai(void)
{
    VideoModo m[64];
    int       n = video_dal_driver(m, 64), i, j, k = 0;

    if (n <= 0) n = video_modi(m, 64);
    g_v_da_scheda = n > 0;
    if (n <= 0) {
        static const unsigned short d[3][2] = { { 640, 480 }, { 800, 600 }, { 1024, 768 } };

        for (i = 0; i < 3; i++) {
            g_v[k].larghezza = d[i][0]; g_v[k].altezza = d[i][1]; g_v[k].bit = 32; k++;
        }
    } else {
        if (n > 64) n = 64;
        for (i = 0; i < n; i++) {
            int profondo = m[i].bit != 16, doppio = 0;

            for (j = 0; j < k; j++)
                if (g_v[j].larghezza == m[i].larghezza && g_v[j].altezza == m[i].altezza &&
                    (g_v[j].bit != 16) == profondo) {
                    doppio = 1;
                    /* the deeper of 24 and 32: svga.drv's VESA list has
                     * 24 first, and the desktop went to 24 bit */
                    if (m[i].bit > g_v[j].bit) g_v[j] = m[i];
                }
            if (doppio || k >= 63) continue;
            g_v[k++] = m[i];
        }
        for (i = 1; i < k; i++) {
            VideoModo t = g_v[i];

            j = i - 1;
            while (j >= 0 && ((unsigned)g_v[j].larghezza * g_v[j].altezza >
                              (unsigned)t.larghezza * t.altezza ||
                              ((unsigned)g_v[j].larghezza * g_v[j].altezza ==
                               (unsigned)t.larghezza * t.altezza && g_v[j].bit > t.bit))) {
                g_v[j + 1] = g_v[j];
                j--;
            }
            g_v[j + 1] = t;
        }
    }
    memset(&g_v[k], 0, sizeof(g_v[k]));       /* "testo" */
    return k + 1;
}

/* Runs svga.drv with these arguments and waits: its exit code, or -1. */
/* =============================================================================
 * come_root: a program that writes the system's files (svga.drv into
 * /boot/stage2.bin and kernel.cfg, dpms.drv), launched as root as sudo does
 * (25 November 2026, the user: the desktop runs as graziano since kernel
 * 0.359, and "1280x1024 non e' stato impostato" with "accesso negato").
 *
 * ! THE PASSWORD IS YOURS if /boot/amministratori names you, root's
 * otherwise, and ONLY THE KERNEL decides (diventa_root, the same call as
 * sudo). pm is root for the length of one spawn: the child inherits it and
 * pm goes straight back to its user. pm has no threads, so nobody else runs
 * as root in between; if going back fails pm ends - a desktop left as root
 * would be worse than no desktop.
 *
 * Gives the program's exit code, or COME_ROOT_NO (cancelled, wrong password,
 * too many tries: already told to the user), or -1 if it does not start.
 * ============================================================================= */
#define COME_ROOT_NO  (-2)

/* pm becomes root asking the password: 0 = root now (the caller spawns and
 * calls torna_utente at once), COME_ROOT_NO = cancelled or refused, already
 * told. solo_amm (0.036, voce 152, the user: "senza privilegi apparira' il
 * messaggio che l'utente non ha privilegi root"): only a user named in
 * /boot/amministratori is asked, with his own password; otherwise, as sudo,
 * root's password is accepted too. */
static int chiedi_root(const char *cosa, int solo_amm)
{
    char         chi[64], pass[128], dom[200];
    unsigned int io = (unsigned int)getuid();
    int          rc, i, amm;

    amm = nome_utente(io, chi, sizeof(chi)) && exuser_e_amministratore(0, chi);
    if (!amm && solo_amm) {
        snprintf(dom, sizeof(dom), "L'utente %s non ha i privilegi di root: %s "
                 "lo puo' fare solo un amministratore (/boot/amministratori).",
                 nome_utente(io, chi, sizeof(chi)) ? chi : "di adesso", cosa);
        ex_dlg_avviso("Serve root", dom);
        return COME_ROOT_NO;
    }
    if (!amm) strcpy(chi, "root");
    /* the why goes in the title: the question is one line of 396 pixels */
    snprintf(dom, sizeof(dom), "Serve root. Password di %s:", chi);
    if (!ex_dlg_password(cosa, dom, "Va bene", pass, sizeof(pass)))
        return COME_ROOT_NO;
    rc = diventa_root(chi, pass);
    for (i = 0; i < (int)sizeof(pass); i++) pass[i] = '\0';
    if (rc != 0) {
        /* ! which of the two went wrong is not said, as in sudo */
        ex_dlg_avviso("Serve root", rc == -EAGAIN
                      ? "Troppi tentativi sbagliati: riprova fra qualche minuto."
                      : solo_amm ? "Password sbagliata."
                                 : "Password sbagliata, o non sei fra gli amministratori "
                                   "(/boot/amministratori).");
        return COME_ROOT_NO;
    }
    return 0;
}

static void torna_utente(unsigned int io)
{
    if (setuid(io) != 0) {
        log_seriale("pm: non riesco a tornare all'utente dopo root: esco");
        exit(1);
    }
}

static int come_root(char **av, const char *cosa)
{
    unsigned int io = (unsigned int)getuid();
    int          pid, st = 0;

    if (io != 0 && chiedi_root(cosa, 0) != 0) return COME_ROOT_NO;
    pid = spawn_ex(av[0], av, environ, 0, 0);
    if (io != 0) torna_utente(io);
    if (pid < 0) return -1;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);   /* D44 */
}

static int svga_lancia(char **av)
{
    return come_root(av, "Cambiare la risoluzione");
}

/* -----------------------------------------------------------------------------
 * (0.040, voce 184) THE MODE NOW, through the card's driver: no reboot.
 * --------------------------------------------------------------------------- */
static ExWindow g_pv = 0, g_pv_conto = 0;
static int      g_pv_resto = 30, g_pv_vivo = 0;
static unsigned int g_pv_w, g_pv_h, g_pv_bit;      /* the mode to go back to */
static char     g_pv_nome[24];                     /* the one being tried */
static long prova_proc(ExWindow f, unsigned int msg, unsigned int wp, long lp);

static const char *video_perche(int e)
{
    switch (e) {
    case -EINVAL:    return "la scheda non ha questo modo";
    case -EBUSY:     return "il kernel e' piu' vecchio della 0.392: serve il riavvio";
    case -ENOENT:    return "il driver della scheda non cambia il modo dal vivo";
    case -ENOSYS:    return "il server a finestre e' piu' vecchio della 0.032";
    case -EPERM:     return "il driver non accetta la richiesta da questo utente";
    case -ETIMEDOUT: return "il driver non ha risposto";
    default:         return "errore della scheda";
    }
}

/* for every boot: the driver writes its line in /boot/avvio.sh, as root */
static void video_ricorda(const char *nome)
{
    char  prog[48], m[256];
    char *av[4];
    int   rc;

    snprintf(prog, sizeof(prog), "/dev/%s.drv", g_v_driver);
    av[0] = prog; av[1] = (char *)"-install"; av[2] = (char *)nome; av[3] = 0;
    rc = come_root(av, "Tenere il modo video a ogni avvio");
    if (rc == 0) return;
    snprintf(m, sizeof(m), "Lo schermo resta a %s fino allo spegnimento, ma non e' "
             "stato scritto per i prossimi avvii%s.", nome,
             rc == COME_ROOT_NO ? " (serve root)" : " (il motivo e' sulla console di testo)");
    ex_dlg_avviso("Video", m);
}

static void video_vivo(unsigned int s, int prova)
{
    VideoInfo v;
    char      m[200];
    int       e;

    memset(&v, 0, sizeof(v));
    video_info(&v);
    snprintf(g_pv_nome, sizeof(g_pv_nome), "%ux%u", g_v[s].larghezza, g_v[s].altezza);
    e = ex_screen_set_mode(g_v[s].larghezza, g_v[s].altezza, g_v[s].bit, 0);
    if (e != 0) {
        snprintf(m, sizeof(m), "%s non e' stato impostato: %s.", g_pv_nome, video_perche(e));
        ex_dlg_avviso("Video", m);
        return;
    }
    if (!prova) { video_ricorda(g_pv_nome); return; }

    /* ! THE OLD MODE COMES BACK BY ITSELF: a screen that the monitor does
     * not show cannot be answered */
    g_pv_w = v.larghezza; g_pv_h = v.altezza; g_pv_bit = v.bit;
    g_pv_vivo = 1;
    if (g_pv) ex_destroy(g_pv);
    {
        unsigned int sw = 0, sh = 0;
        char         t[96];
        ExWindow     b;

        ex_screen_size(&sw, &sh);
        g_pv = ex_create("window", "Nuovo modo video", EX_CAPTION | EX_BORDER | EX_TOPMOST,
                         ((int)sw - 380) / 2, ((int)sh - 150) / 2, 380, 150, 0, 0, prova_proc);
        if (!g_pv) { ex_screen_set_mode(g_pv_w, g_pv_h, g_pv_bit, 0); g_pv_vivo = 0; return; }
        snprintf(t, sizeof(t), "Prova: %s. Si vede bene?", g_pv_nome);
        ex_create("label", t, EX_CHILD, 12, 12, 356, 18, g_pv, 0, 0);
        g_pv_resto = 15;
        g_pv_conto = ex_create("label", "Senza risposta torna il modo di prima fra 15 s.",
                               EX_CHILD, 12, 36, 356, 18, g_pv, 0, 0);
        b = ex_create("button", "Tieni questo modo", EX_CHILD, 12, 80, 170, 30, g_pv, ID_P_TIENI, 0);
        ex_create("button", "Torna a prima", EX_CHILD, 198, 80, 170, 30, g_pv, ID_P_TORNA, 0);
        if (b) ex_set_focus(b);
        ex_default_proc(g_pv, EXM_PAINT, 0, 0);
        ex_set_timer(g_pv, 1000);
    }
}

static void video_scegli(int prova)
{
    unsigned int s = ex_list_get_selected(g_v_lista);
    char         nome[24], m[320];
    char        *av[6];
    int          n = 0, rc;

    if (s >= (unsigned int)g_v_n) {
        ex_dlg_avviso("Video", "Scegli prima un modo dalla lista.");
        return;
    }
    if (g_v[s].larghezza == 0) strcpy(nome, "testo");
    else snprintf(nome, sizeof(nome), "%ux%u", g_v[s].larghezza, g_v[s].altezza);

    /* the card's driver changes it now; text mode still goes through Stage 2 */
    if (g_v_driver[0] && g_v[s].larghezza != 0) { video_vivo(s, prova); return; }

    if (prova) {
        if (g_v[s].larghezza == 0) {
            ex_dlg_avviso("Video", "Il modo testo spegne la grafica: la scrivania non "
                          "potrebbe chiedere conferma. Si sceglie con Applica.");
            return;
        }
        snprintf(m, sizeof(m), "La macchina si riavvia adesso in %s, %s.\n\n"
                 "Se si vede bene, conferma entro 30 secondi. Se lo schermo resta nero "
                 "non toccare niente: torna da solo il modo di prima.", nome,
                 g_v[s].bit == 16 ? "65 mila colori" : "16 milioni di colori");
        if (!ex_dlg_conferma("Prova del modo video", m, "Riavvia e prova", "Annulla")) return;
    }

    av[n++] = (char *)"/dev/svga.drv";
    if (prova) av[n++] = (char *)"-prova";
    av[n++] = nome;
    if (g_v[s].bit == 16) av[n++] = (char *)"-16";
    av[n] = 0;
    rc = svga_lancia(av);

    if (rc == COME_ROOT_NO) return;
    /* ! THE REASON IS NOT GUESSED: the commonest is not the card but a
     * system running from CD, where LOADER.BIN cannot be rewritten. */
    if (rc != 0) {
        snprintf(m, sizeof(m), "%s non e' stato impostato.\n\n"
                 "Da CD non si puo': il file di avvio e' in sola lettura. Su un "
                 "sistema installato, il motivo esatto e' sulla console di testo.", nome);
        ex_dlg_avviso("Video", m);
        return;
    }
    if (prova) { arresta(EXOS_RB_RESTART); return; }
    snprintf(m, sizeof(m), "Risoluzione impostata su %s.\n\n"
             "Arriva al PROSSIMO RIAVVIO: il modo video lo sceglie l'avvio, "
             "prima che esista la scrivania.", nome);
    ex_dlg_avviso("Video", m);
}

/* -----------------------------------------------------------------------------
 * After a trial reboot: 30 seconds to keep the new mode
 * --------------------------------------------------------------------------- */
static void prova_finisci(int tieni)
{
    char *av[3];

    ex_set_timer(g_pv, 0);
    if (g_pv_vivo) {                    /* (0.040) a live trial */
        ex_destroy(g_pv);
        g_pv = 0;
        g_pv_vivo = 0;
        if (tieni) video_ricorda(g_pv_nome);
        else ex_screen_set_mode(g_pv_w, g_pv_h, g_pv_bit, 0);
        if (g_impost) ex_default_proc(g_impost, EXM_PAINT, 0, 0);
        return;
    }
    av[0] = (char *)"/dev/svga.drv";
    av[1] = (char *)(tieni ? "-conferma" : "-annulla");
    av[2] = 0;
    svga_lancia(av);
    ex_destroy(g_pv);
    g_pv = 0;
    if (!tieni) arresta(EXOS_RB_RESTART);
}

static long prova_proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    if (msg == EXM_TIMER) {
        char t[64];

        if (--g_pv_resto <= 0) { prova_finisci(0); return 0; }
        snprintf(t, sizeof(t), "Senza risposta torna il modo di prima fra %d s.", g_pv_resto);
        ex_set_text(g_pv_conto, t);
        return 0;
    }
    if (msg == EXM_COMMAND && wp == ID_P_TIENI) { prova_finisci(1); return 0; }
    if (msg == EXM_COMMAND && wp == ID_P_TORNA) { prova_finisci(0); return 0; }
    if (msg == EXM_CLOSE) { prova_finisci(0); return 0; }
    return ex_default_proc(f, msg, wp, lp);
}

static void video_prova_chiedi(void)
{
    char         riga[96], nuovo[32] = "", t[96];
    unsigned int sw = 0, sh = 0;
    FILE        *f;
    int          fd;

    if (access(PROVA_F, F_OK) != 0) return;
    /* the guard in avvio.sh now leaves the decision to this window */
    fd = open(VISTA_F, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) { write(fd, "vista\n", 6); close(fd); }

    f = fopen(PROVA_F, "r");
    if (f) {
        while (fgets(riga, sizeof(riga), f)) {
            if (strncmp(riga, "nuovo", 5) == 0 && strchr(riga, '=')) {
                char *v = strchr(riga, '=') + 1;
                size_t l;

                while (*v == ' ') v++;
                strncpy(nuovo, v, sizeof(nuovo) - 1);
                l = strlen(nuovo);
                while (l > 0 && (nuovo[l - 1] == '\n' || nuovo[l - 1] == '\r')) nuovo[--l] = 0;
            }
        }
        fclose(f);
    }
    ex_screen_size(&sw, &sh);
    g_pv = ex_create("window", "Nuovo modo video", EX_CAPTION | EX_BORDER | EX_TOPMOST,
                     ((int)sw - 380) / 2, ((int)sh - 150) / 2, 380, 150, 0, 0, prova_proc);
    if (!g_pv) { prova_finisci(1); return; }
    snprintf(t, sizeof(t), "Prova: %ux%u. Si vede bene?", sw, sh);
    ex_create("label", t, EX_CHILD, 12, 12, 356, 18, g_pv, 0, 0);
    g_pv_resto = 30;
    g_pv_conto = ex_create("label", "Senza risposta torna il modo di prima fra 30 s.",
                           EX_CHILD, 12, 36, 356, 18, g_pv, 0, 0);
    {
        ExWindow b = ex_create("button", "Tieni questo modo", EX_CHILD, 12, 80, 170, 30,
                               g_pv, ID_P_TIENI, 0);

        ex_create("button", "Torna a prima", EX_CHILD, 198, 80, 170, 30, g_pv, ID_P_TORNA, 0);
        /* Enter keeps it: whoever sees the screen can answer from the keyboard */
        if (b) ex_set_focus(b);
    }
    ex_default_proc(g_pv, EXM_PAINT, 0, 0);
    ex_set_timer(g_pv, 1000);
}

/* Prova: the saver chosen, now (Nessuno -> Cerchio, to see one). Applica:
 * saved in pm.cfg, and the screen's minutes to dpms.drv. */
static void ss_applica(int prova)
{
    const char *t;
    unsigned int k;

    if (!g_impost || !g_ss_c_tipo) return;
    g_ss_tipo = (int)ex_item_get_selected(g_ss_c_tipo);
    if (g_ss_tipo < 0 || g_ss_tipo > 2) g_ss_tipo = 0;
    k = ex_item_get_selected(g_ss_c_minuti);
    if (k < SS_N_MINUTI) g_ss_minuti = SS_MINUTI[k];
    t = ex_get_text(g_ss_c_testo);
    snprintf(g_ss_testo, sizeof(g_ss_testo), "%s", (t && t[0]) ? t : "EX-OS");

    if (prova) {
        int vero = g_ss_tipo;

        if (g_ss_tipo == 0) g_ss_tipo = 2;
        ss_avvia();
        g_ss_tipo = vero;
        return;
    }
    if (!sfondo_salva()) {
        ex_set_text(g_ss_avviso, "Non riesco a salvare in ~/.exwin/config/pm.cfg.");
        return;
    }
    k = ex_item_get_selected(g_ss_c_schermo);
    if (k > 0 && k < SCHERMO_N) {
        char  m[16], a1[24], cmd[96], *av[4];
        int   st;

        snprintf(m, sizeof(m), "%d", SCHERMO_MIN[k]);
        snprintf(a1, sizeof(a1), "-dopo:%d", SCHERMO_MIN[k]);
        /* -dopo now and -install (or -remove for "Mai") for every boot,
         * in one go as root: the second writes the start-up file */
        av[0] = (char *)"/bin/sh"; av[1] = (char *)"-c"; av[3] = 0;
        snprintf(cmd, sizeof(cmd), "/dev/dpms.drv %s && /dev/dpms.drv %s %s", a1,
                 SCHERMO_MIN[k] ? "-install" : "-remove", SCHERMO_MIN[k] ? m : "");
        av[2] = cmd;
        st = come_root(av, "Spegnere lo schermo");
        if (st == COME_ROOT_NO) { ex_set_text(g_ss_avviso, "Salvato, lo schermo no."); return; }
        if (st != 0) {
            ex_set_text(g_ss_avviso, "Salvato. Lo schermo: dpms.drv non risponde.");
            return;
        }
    }
    ex_set_text(g_ss_avviso, "Salvato.");
}

static long impost_proc(ExWindow f, unsigned int msg,
                        unsigned int wp, long lp)
{
    if (msg == EXM_CLOSE) {
        ex_destroy(f);
        g_impost = g_impost_sfondo = g_impost_suono = g_impost_orologio = g_impost_volume = 0;
        g_impost_icone = g_impost_punt = 0;
        g_a_gruppo = g_a_lista = g_a_avviso = 0;
        g_ss_c_tipo = g_ss_c_minuti = g_ss_c_testo = g_ss_c_schermo = g_ss_avviso = 0;
        free(g_tipi); free(g_a_riga); g_tipi = 0; g_a_riga = 0; g_tipi_n = g_a_righe = 0;
        return 0;
    }

    if (msg == EXM_COMMAND && (wp == ID_VEDI_OROLOGIO || wp == ID_VEDI_VOLUME)) {
        g_vedi_orologio = ex_is_checked(g_impost_orologio);
        g_vedi_volume   = ex_is_checked(g_impost_volume);
        if (!sfondo_salva()) log_seriale("pm: non riesco a salvare che cosa parte con la scrivania");
        if (g_barra_f) ex_default_proc(g_barra_f, EXM_PAINT, 0, 0);     /* l'icona, subito */
        return 0;
    }

    /* ! L'INTRO SI SPEGNE DA QUI, non scrivendo un file a mano (10 ottobre
     * 2026). L'utente: «va bene le prime volte, poi diventa pesante». Vale
     * dal prossimo avvio della scrivania e si salva subito. */
    if (msg == EXM_COMMAND && wp == ID_SUONO_AVVIO) {
        g_suono_avvio = ex_is_checked(g_impost_suono);
        if (!sfondo_salva()) log_seriale("pm: non riesco a salvare la scelta del suono d'avvio");
        return 0;
    }

    /* (0.035) the pointer's size: at once on the screen, saved at once */
    if (msg == EXM_COMMAND && wp == ID_PUNT_MISURA && g_impost_punt) {
        int k = ex_item_get_selected(g_impost_punt);

        if (k >= 0 && k < 3 && PUNT_LATI[k] != g_punt_misura) {
            g_punt_misura = PUNT_LATI[k];
            ex_pointer_size(g_punt_misura);
            if (!sfondo_salva()) log_seriale("pm: non riesco a salvare la misura del puntatore");
        }
        return 0;
    }

    /* the menu's icons: from the next opening of the menu, saved at once */
    if (msg == EXM_COMMAND && wp == ID_VEDI_ICONE) {
        g_vedi_icone = ex_is_checked(g_impost_icone);
        if (!sfondo_salva()) log_seriale("pm: non riesco a salvare la scelta delle icone del menu");
        return 0;
    }

    if (msg == EXM_COMMAND && (wp == ID_SS_PROVA || wp == ID_SS_APPLICA)) {
        ss_applica(wp == ID_SS_PROVA);
        return 0;
    }
    if (msg == EXM_COMMAND && wp == ID_SFONDO_SCEGLI) { sfondo_scegli(); return 0; }
    if (msg == EXM_COMMAND && wp == ID_SFONDO_NIENTE) { sfondo_niente(); return 0; }
    if (msg == EXM_COMMAND && wp >= ID_SFONDO_MODO && wp < ID_SFONDO_MODO + 4) {
        sfondo_modo((int)(wp - ID_SFONDO_MODO));
        return 0;
    }

    if (msg == EXM_COMMAND && wp == ID_IMP_SCHEDE) { scheda_mostra((int)lp); return 0; }
    if (msg == EXM_COMMAND && wp == ID_A_GRUPPO) { app_lista_fai(0); return 0; }
    if (msg == EXM_COMMAND && wp == ID_A_NUOVO) { app_nuovo_tipo(); return 0; }
    if (msg == EXM_COMMAND && (wp == ID_A_SCEGLI || wp == ID_A_PREDEF)) {
        app_cambia(wp == ID_A_SCEGLI);
        return 0;
    }
    if (msg == EXM_COMMAND && wp == ID_GESTISCI) { gest_apri(); return 0; }
    if (msg == EXM_COMMAND && (wp == ID_V_PROVA || wp == ID_V_APPLICA)) {
        video_scegli(wp == ID_V_PROVA);
        return 0;
    }
    return ex_default_proc(f, msg, wp, lp);
}

static void impostazioni_apri(void)
{
    unsigned int sw = 0, sh = 0;
    char         t[96];
    int          i, adesso16 = 0;
    ExWindow     c;

    /* Gia' aperta: si rimette davanti facendola rivedere. */
    if (g_impost) { ex_show(g_impost, 1); return; }

    g_impost = ex_create("window", "Impostazioni",
                       EX_CAPTION | EX_BORDER | EX_CLOSEBOX,
                       EX_AUTO, EX_AUTO, IMP_W, IMP_H, 0, 0, impost_proc);
    if (!g_impost) return;
    memset(g_sch_n, 0, sizeof(g_sch_n));

    /* ! THE PANEL HAS TABS (@PANNELLO-VIDEO, 17 October 2026): it had grown to
     * a column of everything. Video, Scrivania, Sistema; each control
     * belongs to one and is shown or hidden with it. */
    /* ! PLAIN TABS, NOT ex_items_as_tabs: that is for documents, and put a
     * red X on every tab of a panel nobody closes (the user, 25/11/2026) */
    c = ex_create("tab", "", EX_CHILD, 8, 6, IMP_W - 16, 24, g_impost, ID_IMP_SCHEDE, 0);
    ex_item_add(c, "Video");
    ex_item_add(c, "Scrivania");
    ex_item_add(c, "Sistema");
    ex_item_add(c, "Applicazioni");

    /* --- Video ------------------------------------------------------------ */
    ex_screen_size(&sw, &sh);
    {
        VideoInfo v;

        memset(&v, 0, sizeof(v));
        video_info(&v);
        adesso16 = v.bit == 16;
        sprintf(t, "Adesso: %ux%u, %s", sw, sh,
                v.bit == 16 ? "65 mila colori (16 bit)" : "16 milioni di colori");
    }
    metti(0, ex_create("label", t, EX_CHILD, 12, 40, IMP_W - 24, 18, g_impost, 0, 0));

    /* Which card and which screen (kernel 0.267, @SCHEDA-VIDEO): the user
     * asked to see them here. The screen's native resolution comes from its
     * EDID and may be missing from the card's modes (the NVIDIA laptop:
     * 1366x768 panel, 1280x720 at most from the BIOS) - then it is said. */
    {
        VideoScheda  sc;
        VideoSchermo sm;
        char         a[160], b[160];

        if (video_scheda(&sc) == 1) {
            snprintf(a, sizeof(a), "Scheda: %s%s%s", sc.fornitore[0] ? sc.fornitore : sc.oem,
                     sc.prodotto[0] ? " - " : "", sc.prodotto);
            if (video_schermo(&sc, &sm) && sm.larghezza)
                snprintf(b, sizeof(b), "Schermo: %s%s%s, nativo %ux%u", sm.nome,
                         sm.nome[0] ? " " : "", sm.fabbricante, sm.larghezza, sm.altezza);
            else
                snprintf(b, sizeof(b), "Schermo: il BIOS non ne sa leggere i dati (EDID)");
        } else {
            snprintf(a, sizeof(a), "Scheda: non letta all'avvio");
            b[0] = 0;
        }
        metti(0, ex_create("label", a, EX_CHILD, 12, 58, IMP_W - 24, 18, g_impost, 0, 0));
        metti(0, ex_create("label", b, EX_CHILD, 12, 76, IMP_W - 24, 18, g_impost, 0, 0));
    }

    g_v_n = video_lista_fai();
    metti(0, ex_create("label", g_v_da_scheda ? "I modi della scheda:" :
                       "I modi di sempre (la lista della scheda arriva",
                       EX_CHILD, 12, 98, IMP_W - 24, 18, g_impost, 0, 0));
    if (!g_v_da_scheda)
        metti(0, ex_create("label", "dopo un avvio in grafica):", EX_CHILD,
                           12, 116, IMP_W - 24, 18, g_impost, 0, 0));
    g_v_lista = ex_create("list", "", EX_CHILD, 12, g_v_da_scheda ? 118 : 136, IMP_W - 24,
                          g_v_da_scheda ? 100 : 82, g_impost, ID_V_LISTA, 0);
    metti(0, g_v_lista);
    for (i = 0; i < g_v_n; i++) {
        char r[64];

        if (g_v[i].larghezza == 0) snprintf(r, sizeof(r), "testo (niente grafica)");
        else snprintf(r, sizeof(r), "%ux%u   %s%s", g_v[i].larghezza, g_v[i].altezza,
                      g_v[i].bit == 16 ? "65 mila colori" : "16 milioni di colori",
                      g_v[i].larghezza == sw && g_v[i].altezza == sh &&
                      (g_v[i].bit == 16) == adesso16 ? "  (adesso)" : "");
        /* ! ex_list_add, NOT ex_item_add: that one is for tabs and combo
         * boxes, and on a list it adds nothing and says nothing - the panel
         * read «I modi della scheda:» over an empty box (22 October 2026). */
        ex_list_add(g_v_lista, r);
    }
    /* (voce 184) the mode now chosen and in sight: with svga.drv's whole
     * VESA list (320x200 first) the box showed six rows from the top and
     * 800x600, 1024x768 were below its edge */
    for (i = 0; i < g_v_n; i++)
        if (g_v[i].larghezza == sw && g_v[i].altezza == sh && (g_v[i].bit == 16) == adesso16) {
            /* the list scrolls only as far as the chosen row: a row three
             * below first, so the bigger modes show under the current one */
            ex_list_select(g_v_lista, (unsigned int)(i + 3 < g_v_n ? i + 3 : g_v_n - 1));
            ex_list_select(g_v_lista, (unsigned int)i);
            break;
        }
    metti(0, ex_create("button", "Prova...", EX_CHILD, 12, 224, 150, 26, g_impost, ID_V_PROVA, 0));
    metti(0, ex_create("button", "Applica", EX_CHILD, IMP_W - 162, 224, 150, 26,
                       g_impost, ID_V_APPLICA, 0));
    if (g_v_driver[0]) {                /* (0.040) the driver changes it now */
        metti(0, ex_create("label", "Prova passa subito al modo scelto e chiede conferma:",
                           EX_CHILD, 12, 254, IMP_W - 24, 16, g_impost, 0, 0));
        metti(0, ex_create("label", "senza risposta in 15 s torna quello di prima.", EX_CHILD,
                           12, 270, IMP_W - 24, 16, g_impost, 0, 0));
        metti(0, ex_create("label", "Applica: subito e a ogni avvio, senza prova.", EX_CHILD,
                           12, 286, IMP_W - 24, 16, g_impost, 0, 0));
    } else {
        metti(0, ex_create("label", "Prova riavvia nel modo scelto e chiede conferma:", EX_CHILD,
                           12, 254, IMP_W - 24, 16, g_impost, 0, 0));
        metti(0, ex_create("label", "senza risposta in 30 s torna quello di prima.", EX_CHILD,
                           12, 270, IMP_W - 24, 16, g_impost, 0, 0));
        metti(0, ex_create("label", "Applica: dal prossimo avvio, senza prova.", EX_CHILD,
                           12, 286, IMP_W - 24, 16, g_impost, 0, 0));
    }

    /* the screen saver and the screen (voce 116): in Video, under a line
     * (the user, 25 November 2026: modes above, screen saver below) */
    metti(0, ex_create("separator", "", EX_CHILD, 12, 310, IMP_W - 24, 2, g_impost, 0, 0));
    metti(0, ex_create("label", "Salvaschermo:", EX_CHILD, 12, 324, 150, 18, g_impost, 0, 0));
    g_ss_c_tipo = ex_create("combo", "", EX_CHILD, 164, 322, 110, 22, g_impost, ID_SS_TIPO, 0);
    metti(0, g_ss_c_tipo);
    for (i = 0; i < 3; i++) ex_item_add(g_ss_c_tipo, SS_TIPI[i]);
    ex_item_select(g_ss_c_tipo, (unsigned int)g_ss_tipo);
    metti(0, ex_create("label", "dopo", EX_CHILD, 282, 324, 36, 18, g_impost, 0, 0));
    g_ss_c_minuti = ex_create("combo", "", EX_CHILD, 322, 322, 64, 22, g_impost, ID_SS_MINUTI, 0);
    metti(0, g_ss_c_minuti);
    for (i = 0; i < (int)SS_N_MINUTI; i++) {
        sprintf(t, "%u", SS_MINUTI[i]);
        ex_item_add(g_ss_c_minuti, t);
        if (SS_MINUTI[i] == g_ss_minuti) ex_item_select(g_ss_c_minuti, (unsigned int)i);
    }
    metti(0, ex_create("label", "minuti", EX_CHILD, 394, 324, 56, 18, g_impost, 0, 0));
    metti(0, ex_create("label", "Scritta:", EX_CHILD, 12, 352, 150, 18, g_impost, 0, 0));
    g_ss_c_testo = ex_create("textbox", g_ss_testo, EX_CHILD, 164, 350, IMP_W - 176, 22,
                             g_impost, 0, 0);
    metti(0, g_ss_c_testo);
    metti(0, ex_create("label", "Spegni lo schermo:", EX_CHILD, 12, 380, 150, 18, g_impost, 0, 0));
    g_ss_c_schermo = ex_create("combo", "", EX_CHILD, 164, 378, 160, 22, g_impost, ID_SS_SCHERMO, 0);
    metti(0, g_ss_c_schermo);
    for (i = 0; i < (int)SCHERMO_N; i++) {
        if (SCHERMO_MIN[i] < 0) strcpy(t, "Non cambiare");
        else if (SCHERMO_MIN[i] == 0) strcpy(t, "Mai");
        else sprintf(t, "dopo %d minuti", SCHERMO_MIN[i]);
        ex_item_add(g_ss_c_schermo, t);
    }
    ex_item_select(g_ss_c_schermo, 0);
    metti(0, ex_create("button", "Prova", EX_CHILD, 12, 408, 150, 26, g_impost, ID_SS_PROVA, 0));
    metti(0, ex_create("button", "Applica", EX_CHILD, IMP_W - 162, 408, 150, 26,
                       g_impost, ID_SS_APPLICA, 0));
    g_ss_avviso = ex_create("label", "", EX_CHILD, 12, 438, IMP_W - 24, 16, g_impost, 0, 0);
    metti(0, g_ss_avviso);
    metti(0, ex_create("label", "Si ferma al primo tasto o movimento del mouse.", EX_CHILD,
                       12, 456, IMP_W - 24, 16, g_impost, 0, 0));

    /* --- Scrivania: the desktop image (@PM-SFONDO) ---------------------------- */
    g_impost_sfondo = ex_create("label", "", EX_CHILD, 12, 44, IMP_W - 24, 18, g_impost, 0, 0);
    metti(1, g_impost_sfondo);
    sfondo_etichetta();
    metti(1, ex_create("button", "Scegli...", EX_CHILD, 12, 72, 150, 28,
                       g_impost, ID_SFONDO_SCEGLI, 0));
    metti(1, ex_create("button", "Nessuno", EX_CHILD, IMP_W - 162, 72, 150, 28,
                       g_impost, ID_SFONDO_NIENTE, 0));
    for (i = 0; i < 4; i++)
        metti(1, ex_create("button", DISPOSIZIONI_T[i], EX_CHILD, 12 + i * 79, 110, 74, 28,
                           g_impost, (unsigned int)(ID_SFONDO_MODO + i), 0));
    g_impost_icone = ex_create("checkbox", "Icone accanto alle voci del menu", EX_CHILD,
                               12, 156, IMP_W - 24, 20, g_impost, ID_VEDI_ICONE, 0);
    metti(1, g_impost_icone);
    ex_set_checked(g_impost_icone, g_vedi_icone);
    metti(1, ex_create("label", "Puntatore del mouse:", EX_CHILD, 12, 192, 160, 18, g_impost, 0, 0));
    g_impost_punt = ex_create("combo", "", EX_CHILD, 176, 190, IMP_W - 188, 22, g_impost,
                              ID_PUNT_MISURA, 0);
    metti(1, g_impost_punt);
    for (i = 0; i < 3; i++) {
        ex_item_add(g_impost_punt, PUNT_VOCI[i]);
        if (PUNT_LATI[i] == g_punt_misura) ex_item_select(g_impost_punt, (unsigned int)i);
    }

    /* --- Sistema: the start-up sound and what starts with the desktop -------- */
    g_impost_suono = ex_create("checkbox", "Suono all'avvio della scrivania", EX_CHILD,
                               12, 44, IMP_W - 24, 20, g_impost, ID_SUONO_AVVIO, 0);
    metti(2, g_impost_suono);
    ex_set_checked(g_impost_suono, g_suono_avvio);
    g_impost_orologio = ex_create("checkbox", "Orologio nella barra", EX_CHILD,
                                  12, 68, IMP_W - 24, 20, g_impost, ID_VEDI_OROLOGIO, 0);
    metti(2, g_impost_orologio);
    ex_set_checked(g_impost_orologio, g_vedi_orologio);
    g_impost_volume = ex_create("checkbox", "Icona del volume nella barra", EX_CHILD,
                                12, 92, IMP_W - 24, 20, g_impost, ID_VEDI_VOLUME, 0);
    metti(2, g_impost_volume);
    ex_set_checked(g_impost_volume, g_vedi_volume);
    metti(2, ex_create("label", "L'orologio: dal prossimo avvio della scrivania.", EX_CHILD,
                       12, 118, IMP_W - 24, 16, g_impost, 0, 0));
    /* ! THE MENU'S EDITOR LIVES HERE (pm 0.028, voce 80, the user, 7 November
     * 2026): it was «Applicazioni...» in the start menu, among the things
     * the desktop does; there «Applicazioni...» is now the GROUP of the
     * everyday programs, and choosing what the menu holds is a setting. */
    metti(2, ex_create("button", "Applicazioni del menu...", EX_CHILD, 12, 148, 220, 28,
                       g_impost, ID_GESTISCI, 0));
    metti(2, ex_create("label", "Aggiungi e togli le voci del menu di avvio.", EX_CHILD,
                       12, 180, IMP_W - 24, 16, g_impost, 0, 0));

    /* --- Applicazioni: the program of every type (voce 109) ----------------- */
    metti(3, ex_create("label", "Con che programma si apre ogni tipo di file e indirizzo.",
                       EX_CHILD, 12, 40, IMP_W - 24, 18, g_impost, 0, 0));
    metti(3, ex_create("label", "Tipo:", EX_CHILD, 12, 66, 48, 18, g_impost, 0, 0));
    g_a_gruppo = ex_create("combo", "", EX_CHILD, 64, 64, 220, 22, g_impost, ID_A_GRUPPO, 0);
    metti(3, g_a_gruppo);
    g_a_lista = ex_create("list", "", EX_CHILD, 12, 94, IMP_W - 24, 200, g_impost, ID_A_LISTA, 0);
    metti(3, g_a_lista);
    metti(3, ex_create("button", "Scegli il programma...", EX_CHILD, 12, 302, 200, 28,
                       g_impost, ID_A_SCEGLI, 0));
    metti(3, ex_create("button", "Predefinito", EX_CHILD, IMP_W - 162, 302, 150, 28,
                       g_impost, ID_A_PREDEF, 0));
    metti(3, ex_create("button", "Nuovo tipo...", EX_CHILD, 12, 336, 200, 28,
                       g_impost, ID_A_NUOVO, 0));
    g_a_avviso = ex_create("label", "Vale subito, per il file manager e la scrivania.", EX_CHILD,
                           12, 374, IMP_W - 24, 16, g_impost, 0, 0);
    metti(3, g_a_avviso);
    metti(3, ex_create("label", "Indirizzi (http, ftp, smb): per ora solo la scelta;", EX_CHILD,
                       12, 394, IMP_W - 24, 16, g_impost, 0, 0));
    metti(3, ex_create("label", "i programmi li apriranno in una prossima versione.", EX_CHILD,
                       12, 410, IMP_W - 24, 16, g_impost, 0, 0));
    app_tipi_leggi();
    if (g_a_gruppo) app_gruppi_fai();
    app_lista_fai(0);

    scheda_mostra(0);
    ex_default_proc(g_impost, EXM_PAINT, 0, 0);
}

static void avvia(ExAppNode *a)
{
    char *argv[2];

    if (!a || a->group || !a->path) return;
    argv[0] = percorso_vero(a->path);
    argv[1] = 0;
    if (!argv[0]) return;

    /* @AVVISO-MEMORIA: la soglia sta un decimo sotto quel che la voce chiede,
     * perche' una macchina «da 2 GB» ne dichiara qualcuno in meno. Chi e'
     * stato avvisato qui non deve esserlo una seconda volta dal programma:
     * glielo dice EXWIN_RAM_DETTO. */
    if (a->ram) {
        MemInfo mi;

        if (meminfo(&mi) == 0 && mi.total_kb / 1024u < a->ram - a->ram / 10u) {
            char t[280];

            snprintf(t, sizeof(t), "Questa macchina ha %u MB di memoria. %s ne vuole almeno "
                     "%u: con meno parte, ma e' lento e puo' fermarsi.",
                     mi.total_kb / 1024u, a->name, a->ram);
            if (!ex_dlg_conferma("Memoria", t, "Avvia lo stesso", "Annulla")) { free(argv[0]); return; }
            setenv("EXWIN_RAM_DETTO", "1", 1);
        }
    }

    /* ! SE NON PARTE SI DICE, e non si resta zitti: un menu in cui premere una
     * voce non fa niente e non spiega niente e' peggio di un menu senza quella
     * voce. Il messaggio va sulla seriale perche' qui non c'e' un terminale a
     * cui dirlo — la scrivania e' l'unica cosa a video. */
    /* ! L'AMBIENTE SI PASSA ANCHE QUI, ed e' l'ultimo anello: `envp` nullo
     * vuol dire ambiente VUOTO. Un'applicazione avviata dal menu deve sapere
     * dov'e' la casa di chi l'ha premuta, o si tiene i suoi file dove capita. */
    /* A big program goes through the waiting box (ex_spawn_program,
     * @ATTESA-CARICAMENTO): the person sees at once that the click worked. */
    /* (0.036, voce 152) <root=1>: the password first, pm root for the length
     * of the spawn as come_root does, back to the user before anything else */
    if (a->root && getuid() != 0) {
        unsigned int io = (unsigned int)getuid();
        char         cosa[200];
        int          pid;

        snprintf(cosa, sizeof(cosa), "Avviare %s", a->name);
        if (chiedi_root(cosa, 1) != 0) { unsetenv("EXWIN_RAM_DETTO"); free(argv[0]); return; }
        pid = spawn_ex(argv[0], argv, environ, 0, 0);
        torna_utente(io);
        if (pid < 0) {
            char m[160];
            snprintf(m, sizeof(m), "pm: non riesco ad avviare %s da root", argv[0]);
            log_seriale(m);
        }
        unsetenv("EXWIN_RAM_DETTO");
        free(argv[0]);
        return;
    }
    if (ex_spawn_program(argv[0], argv, strrchr(a->name, '/') ?
                         strrchr(a->name, '/') + 1 : a->name) < 0) {
        char m[160];
        sprintf(m, "pm: non riesco ad avviare %s", argv[0]);
        log_seriale(m);
    }
    unsetenv("EXWIN_RAM_DETTO");
    free(argv[0]);
}

/* Puts the focus on the chosen row of level l. */
static void voce_scegli(int l)
{
    Livello *L;

    if (l < 0 || l >= g_liv_n) return;
    L = &g_liv[l];
    if (L->n > 0) ex_set_focus(L->voce[L->sel]);
    ex_activate(L->fin);
    ex_default_proc(L->fin, EXM_PAINT, 0, 0);
    ex_update(L->fin);
}

static long menu_proc(ExWindow f, unsigned int msg, unsigned int wp, long lp);

/* A key for the menu: it goes to the deepest level that has rows. 1 if it
 * was ours. */
static int menu_tasto(unsigned int tasto)
{
    unsigned int k = tasto & KBD_KEY_MASK;
    int          l = g_liv_n - 1;
    Livello     *L;

    if (!g_menu || l < 0) return 0;
    while (l > 0 && g_liv[l].n == 0) l--;     /* an empty group: its parent */
    L = &g_liv[l];
    if (L->n == 0) return 0;

    if (k == KBD_K_DOWN || k == KBD_K_UP) {
        L->sel = (L->sel + (k == KBD_K_DOWN ? 1 : -1) + L->n) % L->n;
        voce_scegli(l);
        return 1;
    }
    if (k == 27u || (l > 0 && k == KBD_K_LEFT)) {
        if (l > 0) { livelli_chiudi(l); voce_scegli(l - 1); }
        else menu_chiudi();
        return 1;
    }
    if (k == '\n' || k == '\r' || k == ' ' || k == KBD_K_RIGHT) {
        unsigned int id = L->id[L->sel];
        ExAppNode   *n = nodo_di(id);
        int          gruppo = n && n->group;

        if (k == KBD_K_RIGHT && !gruppo) return 1;   /* a destra non c'e' niente */
        if (gruppo && g_liv_n > l + 1 && g_liv[l + 1].gruppo == n) {
            if (g_liv[l + 1].n) { g_liv[l + 1].sel = 0; voce_scegli(l + 1); }
            return 1;                                 /* e' gia' aperto: ci si entra */
        }
        menu_proc(L->fin, EXM_COMMAND, id, 0);
        if (gruppo && g_liv_n > l + 1 && g_liv[l + 1].n) { g_liv[l + 1].sel = 0; voce_scegli(l + 1); }
        return 1;
    }
    return 0;
}

static long menu_proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    if (msg == EXM_KEY && menu_tasto(wp)) return 0;

    /* ! THE POINTER CHOOSES AS THE ARROWS DO (0.037, the user, 3 December
     * 2026: "il mouse dovrebbe mostrare la voce selezionata quando si sposta
     * su ogni riga della tendina aperta, come avviene usando i tasti
     * freccia"). EXM_MOUSE_OVER comes once per row reached; the row becomes
     * the level's choice, so the arrows go on from where the pointer is. */
    if (msg == EXM_MOUSE_OVER) {
        int l = liv_di(f), r;

        if (l < 0) return EX_NO_REDRAW;
        for (r = 0; r < g_liv[l].n; r++)
            if (g_liv[l].id[r] == wp) break;
        if (r >= g_liv[l].n || (r == g_liv[l].sel && ex_get_focus(f) == g_liv[l].voce[r]))
            return EX_NO_REDRAW;
        g_liv[l].sel = r;
        voce_scegli(l);
        return EX_NO_REDRAW;
    }
    if (msg == EXM_MOUSE_ENTER || msg == EXM_MOUSE_LEAVE) return EX_NO_REDRAW;

    if (msg == EXM_COMMAND) {
        /* ! UNA CATEGORIA NON CHIUDE IL MENU, LO ALLARGA, ed e' l'unica voce
         * che si comporta cosi'. Tutte le altre fanno qualcosa e se ne vanno;
         * questa apre l'elenco accanto, e il menu deve restare per far vedere
         * da dove si e' scesi. Per questo il controllo sta PRIMA della
         * chiusura, invece che fra le altre voci. */
        ExAppNode *scelto = nodo_di(wp);

        if (scelto && scelto->group) {
            int l = liv_di(f), r;

            if (l < 0) return 0;
            /* Premuto due volte: si richiude, come il pulsante «Avvio». */
            if (g_liv_n > l + 1 && g_liv[l + 1].gruppo == scelto) { livelli_chiudi(l + 1); return 0; }
            for (r = 0; r < g_liv[l].n; r++) if (g_liv[l].id[r] == wp) break;
            gruppo_apri(scelto, l + 1, g_liv[l].y + 4 + r * VOCE_H);
            return 0;
        }

        menu_chiudi();

        /* =================================================================
         * ! «ESCI» SPEGNE LA SCRIVANIA INTERA, dal 25 agosto 2026.
         *
         * Qui c'era scritto il contrario, e la ragione non era sciocca: il
         * server e' di chi lo ha avviato e potrebbe avere altre finestre
         * aperte, quindi chiuderlo da qui sembrava portarsi via il lavoro di
         * qualcun altro. In pratica lasciava una macchina con la grafica
         * accesa e NESSUNO dentro: per spegnerla davvero bisognava sapere
         * cosa uccidere, e chi non lo sapeva restava con uno schermo che non
         * rispondeva piu' a niente.
         *
         * ! ALLE APPLICAZIONI SI CHIEDE, NON LE SI UCCIDE: il server manda a
         * ognuna la stessa chiusura della crocetta e aspetta. Chi ha da
         * salvare fa in tempo; il server rimette il modo testo e muore.
         *
         * ! E NON SI CHIAMA ex_quit() DOPO. Il server sta per mandare a QUESTA
         * finestra la sua chiusura, come a tutte le altre: uscire subito
         * vorrebbe dire sparire prima di aver ricevuto il messaggio che si e'
         * appena chiesto di ricevere.
         * ================================================================= */
        if (wp == ID_ESCI) { conferma(CONF_ESCI); return 0; }      /* voce 169 */

        /* =================================================================
         * ! RIAVVIA E' «ESCI» PIU' UNA COSA, E L'ORDINE E' TUTTO.
         *
         * Non si chiama reboot() qui. Qui si chiede alla scrivania di
         * spegnersi — esattamente come «Esci» — e ci si SEGNA che dopo si
         * riavvia: il riavvio vero lo fa main(), quando il ciclo dei messaggi
         * e' finito.
         *
         * Il perche' e' che ex_shutdown_desktop() e' un messaggio, non una
         * chiamata: manda WIN_MSG_SPEGNI e torna subito. E' il SERVER a fare
         * il lavoro — chiede a ogni applicazione la stessa chiusura della
         * crocetta, le aspetta, rimette il modo testo e muore. Riavviando su
         * questa riga si porterebbe via un editor con del testo non salvato
         * mentre gli si sta ancora chiedendo se ha finito, e il riavvio dal
         * menu lo si chiede proprio quando si sta ancora lavorando.
         *
         * ! E SI RIAVVIA CON LO SCHERMO GIA' RIMESSO A TESTO, che e' l'altra
         * meta' del regalo: cosi' se il riavvio venisse rifiutato — capita a
         * chi non e' root da una sessione remota — si resta davanti a una
         * console leggibile invece che a uno schermo grafico senza piu'
         * nessuno dentro.
         * ================================================================= */
        /* ! SINCE 26 SEPTEMBER 2026 THE GRAPHICS STAYS ON UNTIL THE END: see
         * arresta(). What is written above about «Esci» first and reboot
         * after was the reason the reboot scrolled text (@GRAFICA-MODALE). */
        if (wp == ID_RIAVVIA) { conferma(EXOS_RB_RESTART); return 0; }

        /* ! SPEGNERE SINCRONIZZA I DISCHI, e lo fa il kernel: qui si chiede e
         * basta. Se rende, vuol dire che ha rifiutato — e allora si dice,
         * invece di lasciare una scrivania che sembra aver ignorato il
         * comando. */
        if (wp == ID_SPEGNI) { conferma(EXOS_RB_POWEROFF); return 0; }

        if (wp == ID_REGISTRO) { registro_apri(); return 0; }

        if (wp == ID_IMPOST) {
            impostazioni_apri();
            return 0;
        }

        if (wp == ID_INFO) {
            char t[512];

            exinfo_testo(t, sizeof(t), "Scrivania", VERSIONE_APP,
                         "La scrivania di EX-OS: la barra delle finestre, il "
                         "menu di avvio e l'elenco delle applicazioni.  Le "
                         "applicazioni sono processi a se': se una muore, la "
                         "scrivania resta.");
            ex_dlg_avviso("Informazioni su", t);
            return 0;
        }

        /* Here only what is not a fixed entry: a program of the menu, whose
         * node was taken before the menu closed (nodo_di). */
        if (scelto) avvia(scelto);
        return 0;
    }
    return ex_default_proc(f, msg, wp, lp);
}

/* =============================================================================
 * THE OPEN PROGRAMS ON THE TASKBAR (@FIN-ICONA, 26 September 2026)
 *
 * One entry per open window, minimized or not: the taskbar shows what is
 * running and switches between programs. A click on an entry restores it if
 * minimized and brings it to the front.
 *
 * ! THE LIST IS THE SERVER'S, and arrives by itself as EXM_WINDOW_LIST every
 * time it changes (ex_track_windows). Nothing here is remembered between
 * two lists except the icons, so a program that dies while minimized
 * cannot leave an entry behind.
 *
 * ! THE ICON COMES FROM THE PROGRAM'S NAME: the pid in the list gives the
 * process name (procinfo), and the name finds the line of
 * applicazioni.txt whose path ends with it. A program that is not in the
 * menu shows its title without an icon — the second of the two roads in
 * @FIN-ICONA: it costs no new message, and is wrong only for programs the
 * menu does not know.
 *
 * ! WHEN THEY DO NOT FIT, ENTRIES SHRINK TO THE ICON ALONE, as in Windows 95:
 * that is where the icon is worth more than the title. Past that, the last
 * ones are not shown (sixteen windows at 640 pixels).
 * ============================================================================= */
#define VB_X0        76         /* after «Avvio» */
#define VB_OROLOGIO 232         /* the clock, a process of its own, the volume and WiFi icons */
#define VB_VOL_W     24         /* the volume icon, just left of the clock (178 pixels) */
#define VB_VOL_X    ((int)g_sw - 178 - VB_VOL_W - 2)
#define VB_WIFI_W    24         /* the WiFi icon, just left of the volume (@WIFI) */
#define VB_WIFI_X   (VB_VOL_X - VB_WIFI_W - 2)
#define VB_MAX_W    160
#define VB_MIN_W     28
#define VB_ICONA     16

typedef struct {
    ExWindowEntry v;
    ExIcon   ic;
    int       x, w;
} VoceBarra;

/* ! AS MANY BUTTONS AS WINDOWS (pm 0.025): the server and the toolkit have
 * no fixed number of windows any more, and 16 here would be the same limit
 * again. The array grows by doubling; those that do not fit on the bar are
 * kept with w = 0, as before. */
static VoceBarra *g_vb = 0;
static int        g_vb_n = 0, g_vb_posti = 0;

/* (pm 0.039) an entry asking for attention (EX_WE_ATTENTION) blinks: the
 * taskbar's timer goes to VB_LAMPO_MS while one does, and what it did every
 * WIFI_GIRO_MS still goes at that pace */
#define VB_LAMPO_MS  500
#define WIFI_GIRO_MS 2000
static int g_vb_lampo = 0, g_vb_veloce = 0, g_vb_giri = 0;

static int vb_attenzione(void)
{
    int i;

    for (i = 0; i < g_vb_n; i++)
        if ((g_vb[i].v.stato & EX_WE_ATTENTION) && !(g_vb[i].v.stato & EX_WE_FOCUSED)) return 1;
    return 0;
}

/* The last path component, without the directories. */
static const char *base_di(const char *p)
{
    const char *b = p;

    for (; *p; p++) if (*p == '/') b = p + 1;
    return b;
}

/* The first program of the menu (then of the hidden ones) whose path - or
 * its last component, if `base` - is `chi`: its icon. */
static ExIcon icona_in(ExAppNode *in, const char *chi, int base)
{
    ExAppNode *c;
    ExIcon     ic;

    for (c = in->first; c; c = c->next) {
        if (c->group) { if ((ic = icona_in(c, chi, base)) != 0) return ic; continue; }
        if (c->path && strcmp(base ? base_di(c->path) : c->path, chi) == 0) {
            ic = icona_nodo(c);
            if (ic) return ic;
        }
    }
    return 0;
}

static ExIcon icona_cerca(const char *chi, int base)
{
    ExIcon ic;

    if (!g_am || !chi || !chi[0]) return 0;
    ic = icona_in(&g_am->menu, chi, base);
    return ic ? ic : icona_in(&g_am->hidden, chi, base);
}

/* =============================================================================
 * PROGRAMS THAT START BY THEMSELVES (voce 140, the user, 30/11/2026):
 * <autostart> when the desktop is ready, <autostart=30> 30 seconds after; as
 * many as wanted, in the menu or hidden, in the order of the file. It takes
 * the place of the old single "@avvio". The delays are checked by the bar's
 * timer (every 2 s), so a delay is late by 2 s at most.
 *
 * ! IF IT DOES NOT START IT IS SAID: nobody asked for it at that moment, and
 * failing in silence would look like the line was never read.
 * ============================================================================= */
typedef struct { char *path; unsigned int quando; } Avvio;
static Avvio       *g_avvii = 0;
static unsigned int g_avvii_n = 0, g_avvii_posti = 0;

static void avvio_ora(const char *path)
{
    char *av[2], msg[300];

    av[0] = percorso_vero(path);
    av[1] = 0;
    if (!av[0]) return;
    if (ex_spawn_program(av[0], av, 0) < 0) {
        snprintf(msg, sizeof(msg), "pm: avvio automatico fallito: %s", av[0]);
        log_seriale(msg);
        printf("%s\n", msg);
    } else {
        snprintf(msg, sizeof(msg), "pm: avvio automatico: %s", av[0]);
        log_seriale(msg);
        printf("%s\n", msg);
    }
    free(av[0]);
}

static void avvii_raccogli(ExAppNode *in, unsigned int ora)
{
    ExAppNode *c;

    for (c = in->first; c; c = c->next) {
        if (c->group) { avvii_raccogli(c, ora); continue; }
        if (c->autostart < 0 || !c->path) continue;
        if (c->autostart == 0) { avvio_ora(c->path); continue; }
        if (g_avvii_n == g_avvii_posti) {
            unsigned int np = g_avvii_posti ? g_avvii_posti * 2 : 8;
            Avvio       *na = (Avvio *)realloc(g_avvii, np * sizeof(Avvio));

            if (!na) continue;
            g_avvii = na;
            g_avvii_posti = np;
        }
        g_avvii[g_avvii_n].path = strdup(c->path);
        g_avvii[g_avvii_n].quando = ora + (unsigned int)c->autostart * 1000u;
        if (g_avvii[g_avvii_n].path) g_avvii_n++;
    }
}

static void avvii_prepara(void)
{
    unsigned int ora = uptime_ms();

    if (!g_am) return;
    avvii_raccogli(&g_am->menu, ora);
    avvii_raccogli(&g_am->hidden, ora);
}

/* From the bar's timer: the delayed ones whose time came, in order. */
static void avvii_controlla(void)
{
    unsigned int i = 0, ora = uptime_ms();

    while (i < g_avvii_n) {
        if ((int)(ora - g_avvii[i].quando) < 0) { i++; continue; }
        avvio_ora(g_avvii[i].path);
        free(g_avvii[i].path);
        memmove(&g_avvii[i], &g_avvii[i + 1], (g_avvii_n - i - 1) * sizeof(Avvio));
        g_avvii_n--;
    }
}

static ExIcon icona_del_pid(unsigned int pid)
{
    ProcInfo     pi[PROCINFO_MAX_BATCH];
    unsigned int start = 0, i;
    int          n;
    const char  *nome = 0;

    while (!nome && (n = procinfo(pi, PROCINFO_MAX_BATCH, start)) > 0) {
        for (i = 0; i < (unsigned int)n; i++)
            if (pi[i].pid == pid) { nome = base_di(pi[i].name); break; }
        start += (unsigned int)n;
        if (nome) {
            /* pi is overwritten by the next call: keep the name. */
            static char tieni[PROCINFO_NAME_MAX];
            strncpy(tieni, nome, sizeof(tieni) - 1);
            tieni[sizeof(tieni) - 1] = '\0';
            nome = tieni;
        }
    }
    if (!nome || !nome[0]) return 0;

    return icona_cerca(nome, 1);
}

static void vb_disponi(void)
{
    int x1 = (int)g_sw - VB_OROLOGIO, spazio = x1 - VB_X0, w, i, quanti;

    if (g_vb_n == 0 || spazio <= 0) return;
    w = spazio / g_vb_n;
    if (w > VB_MAX_W) w = VB_MAX_W;
    if (w < VB_MIN_W) w = VB_MIN_W;
    quanti = spazio / w;

    for (i = 0; i < g_vb_n; i++) {
        g_vb[i].x = VB_X0 + i * w;
        g_vb[i].w = (i < quanti) ? w - 2 : 0;      /* 0 = not shown */
    }
}

static void vb_leggi(void)
{
    ExWindowEntry *v;
    int            n = ex_list_windows(0, 0), i;

    if (n > g_vb_posti) {
        int        posti = g_vb_posti ? g_vb_posti : 16;
        VoceBarra *nuovo;

        while (posti < n) posti *= 2;
        nuovo = (VoceBarra *)realloc(g_vb, (unsigned int)posti * sizeof(VoceBarra));
        if (!nuovo) return;             /* the bar stays as it was */
        g_vb = nuovo;
        g_vb_posti = posti;
    }
    v = (ExWindowEntry *)malloc((unsigned int)(n ? n : 1) * sizeof(ExWindowEntry));
    if (!v) return;
    n = ex_list_windows(v, n);
    for (i = 0; i < n; i++) {
        g_vb[i].v  = v[i];
        g_vb[i].ic = icona_del_pid(v[i].pid);
    }
    free(v);
    g_vb_n = n;
    vb_disponi();
}

static void vb_disegna(ExWindow f)
{
    int x1 = (int)g_sw - VB_OROLOGIO, i;
    int y = 2, h = BARRA_H - 4;

    ex_fill_rect(f, VB_X0, 0, x1 - VB_X0, BARRA_H, ex_tema_colore(EX_TC_FONDO));

    for (i = 0; i < g_vb_n; i++) {
        VoceBarra *b = &g_vb[i];
        int        tx = b->x + 4, spazio, n;
        char       t[48];
        unsigned int ridotta = b->v.stato & EX_WE_MINIMIZED;
        int          lampo;

        if (b->w <= 0) continue;

        /* ! THE ONE WITH THE FOCUS IS PRESSED IN, the others stick out: the
         * rule of the toolkit — what sticks out can be pressed. */
        lampo = g_vb_lampo && (b->v.stato & EX_WE_ATTENTION) && !(b->v.stato & EX_WE_FOCUSED);
        ex_fill_rect(f, b->x, y, b->w, h, ex_tema_colore(lampo ? EX_TC_ACCENTO : EX_TC_FONDO));
        if ((b->v.stato & EX_WE_FOCUSED) && !ridotta) ex_draw_sunken(f, b->x, y, b->w, h);
        else                                       ex_draw_raised(f, b->x, y, b->w, h);

        if (b->ic) {
            ex_icon_draw(f, b->ic, tx, y + (h - VB_ICONA) / 2, VB_ICONA, ex_tema_colore(EX_TC_FONDO));
            tx += VB_ICONA + 4;
        }

        /* The title, cut to what fits: the system font is 8 pixels wide. */
        spazio = b->x + b->w - 4 - tx;
        n = spazio / 8;
        if (n <= 0) continue;
        if (n > (int)sizeof(t) - 1) n = (int)sizeof(t) - 1;
        strncpy(t, b->v.titolo, (size_t)n);
        t[n] = '\0';
        /* A minimized one is written in grey: it is there, but not on screen. */
        ex_draw_text(f, tx, y + (h - 16) / 2, t, lampo ? ex_tema_colore(EX_TC_ACCENTO_TESTO) :
                     ridotta ? 0x00606060 : EX_BLACK);
    }
}

/* the pace of the taskbar's timer: fast only while something blinks */
static void vb_ritmo(ExWindow f)
{
    int serve = vb_attenzione();

    if (serve && !g_vb_veloce) { g_vb_veloce = 1; g_vb_giri = 0; ex_set_timer(f, VB_LAMPO_MS); }
    if (!serve && g_vb_veloce) { g_vb_veloce = 0; g_vb_lampo = 0; ex_set_timer(f, WIFI_GIRO_MS); }
}

/* =============================================================================
 * L'icona del volume, accanto all'orologio (10 ottobre 2026)
 *
 * Un altoparlante disegnato a rettangoli, in un pulsante della barra. Un clic
 * apre il pannello dei volumi (/exwin/bin/exvolume), che si mette da solo li'
 * sopra; se e' gia' aperto non se ne apre un altro. Chiesta dall'utente.
 *
 * ! IL PANNELLO E' UN PROGRAMMA A PARTE, come l'orologio, e per la stessa
 * ragione: la scrivania non deve sapere niente di schede audio, e chi vuole
 * lo apre anche dal menu o da una console.
 * ========================================================================== */
static int g_vol_pid = -1;

static void vol_disegna(ExWindow f)
{
    int x = VB_VOL_X, y = 2, h = BARRA_H - 4, ax = x + 4, ay = y + 4, k;

    ex_fill_rect(f, x, y, VB_VOL_W, h, ex_tema_colore(EX_TC_FONDO));
    if (!g_vedi_volume) return;         /* spenta dal pannello: resta il grigio */
    ex_draw_raised(f, x, y, VB_VOL_W, h);
    ex_fill_rect(f, ax, ay + 5, 4, 6, EX_BLACK);                    /* il corpo */
    for (k = 0; k < 5; k++)                                         /* il cono */
        ex_fill_rect(f, ax + 4 + k, ay + 4 - k, 1, 8 + 2 * k, EX_BLACK);
    ex_fill_rect(f, ax + 11, ay + 5, 1, 6, EX_BLACK);               /* le onde */
    ex_fill_rect(f, ax + 13, ay + 3, 1, 10, EX_BLACK);
    ex_fill_rect(f, ax + 15, ay + 1, 1, 14, EX_BLACK);
}

static int vol_sotto(int x, int y)
{
    return g_vedi_volume && y >= 2 && y < BARRA_H - 2 && x >= VB_VOL_X && x < VB_VOL_X + VB_VOL_W;
}

/* /bin/cattura, with Stamp. A press while one is still working is ignored:
 * with the same second in the name it would only make a copy. */
static int g_foto_pid = -1;

static void foto_apri(int fuoco)
{
    char *av[3];
    int   stato = 0;

    if (g_foto_pid > 0 && waitpid(g_foto_pid, &stato, WNOHANG) == 0) return;
    av[0] = (char *)"/bin/cattura";
    av[1] = fuoco ? (char *)"-f" : 0;
    av[2] = 0;
    g_foto_pid = spawn_ex(av[0], av, environ, 0, 0);
    if (g_foto_pid < 0) ex_dlg_avviso("Scrivania", "Il programma cattura non parte.");
}

/* ! A PICTURE THAT WAS NOT SAVED MUST SAY SO: pressed Stamp and heard nothing
 * is what success looks like too. */
static void foto_controlla(void)
{
    int stato = 0;

    if (g_foto_pid <= 0 || waitpid(g_foto_pid, &stato, WNOHANG) == 0) return;
    g_foto_pid = -1;
    if (stato != 0) ex_dlg_avviso("Scrivania", "La schermata non e' stata salvata.");
}

/* ! EVERY CHILD THAT ENDS IS COLLECTED HERE (pm 0.027, 6/11/2026). The
 * programs started from the menu and the desktop (ex_spawn_program, exilla's
 * launcher, exvolume) were never waited for: on the laptop `ps` showed
 * /exwin/app/exilla/exilla and exvolume as zombies under pm long after they
 * ended, one more for every launch, for the whole session. Every 2 s, from
 * the bar's timer. cattura is the one whose exit code matters: it gets it
 * here. exvolume and exwifi need nothing: once collected, their own
 * waitpid(WNOHANG) says -1, which they already read as "closed". */
static void ss_avvia(void)
{
    char *av[4];

    if (g_ss_pid > 0) return;
    av[0] = (char *)"/exwin/bin/salvaschermo";
    av[1] = (char *)(g_ss_tipo == 1 ? "scritta" : "cerchio");
    av[2] = g_ss_testo;
    av[3] = 0;
    g_ss_pid = spawn_ex(av[0], av, environ, 0, 0);
    if (g_ss_pid < 0) {
        av[0] = (char *)"/cdrom/exwin/bin/salvaschermo";
        g_ss_pid = spawn_ex(av[0], av, environ, 0, 0);
    }
    if (g_ss_pid < 0) log_seriale("pm: il salvaschermo non parte");
}

/* every 2 s from the bar: nobody there for long enough -> the saver */
static void ss_controlla(void)
{
    int fermo;

    if (g_ss_tipo == 0 || g_ss_pid > 0) return;
    fermo = attivita_da();
    if (fermo >= 0 && (unsigned int)fermo >= g_ss_minuti * 60000u) ss_avvia();
}

static void raccogli_figli(void)
{
    int pid, stato;

    for (;;) {
        stato = 0;
        pid = waitpid(-1, &stato, WNOHANG);
        if (pid <= 0) break;
        if (pid == g_ss_pid) g_ss_pid = -1;
        if (pid == g_foto_pid) {
            g_foto_pid = -1;
            if (stato != 0) ex_dlg_avviso("Scrivania", "La schermata non e' stata salvata.");
        }
    }
}

static void vol_apri(void)
{
    static const char *const dove[] = { "/exwin/bin/exvolume", "/cdrom/exwin/bin/exvolume" };
    int k, stato = 0;

    /* Gia' aperto: waitpid senza aspettare dice 0 finche' il processo vive. */
    if (g_vol_pid > 0 && waitpid(g_vol_pid, &stato, WNOHANG) == 0) return;
    g_vol_pid = -1;
    for (k = 0; k < 2 && g_vol_pid < 0; k++) {
        char *av[2];

        av[0] = (char *)dove[k];
        av[1] = 0;
        g_vol_pid = spawn_ex(av[0], av, environ, 0, 0);
    }
    if (g_vol_pid < 0) log_seriale("pm: il pannello dei volumi (exvolume) non parte");
}

/* =============================================================================
 * The WiFi icon, next to the volume (@WIFI, 2026-10-14)
 *
 * Asked by the user: the radio's signal, GRAY with an X when not connected,
 * GREEN when connected; a click opens the panel (/exwin/bin/exwifi); every
 * change shows a small box next to the icon that goes away by itself.
 *
 * ! pm ASKS, IT IS NOT TOLD. wifid could push events, but the ExWin message
 * pump throws away whatever does not come from the window server (lib/exwin,
 * filtro_finestra). So every two seconds pm asks wifid its state, with a short
 * wait of its own, and notices the changes itself.
 *
 * The icon is there only if the machine has a WiFi driver ("wifi0") or a
 * wifid: a desktop without a radio does not get an icon that never turns
 * green. If the driver is there and no wifid runs, pm starts one - as the
 * user of this session: that is the user's own WiFi manager, which is what the
 * user asked for when root's start-up connection is off.
 * ========================================================================== */
/* WIFI_GIRO_MS, the taskbar's timer: defined with the taskbar's blinking */
#define AVVISO_GIRI       3            /* the box stays for 3 rounds: 6 seconds */
#define EX_GREEN_WIFI  0x0030A040

static int        g_wifi_c_e = 0;      /* draw the icon at all            */
static int        g_wifi_stato = -1;   /* WIFI_STATO_* last seen, -1 none  */
static int        g_wifi_dbm = -100;
static char       g_wifi_ssid[WIFI_SSID_MAX];
static int        g_wifi_pid = -1;     /* the panel                        */
static ExWindow   g_avviso = 0;
static int        g_avviso_giri = 0;

static void wifi_disegna(ExWindow f)
{
    int x = VB_WIFI_X, y = 2, h = BARRA_H - 4, k, livelli, colore;

    ex_fill_rect(f, x, y, VB_WIFI_W, h, ex_tema_colore(EX_TC_FONDO));
    if (!g_wifi_c_e) return;
    ex_draw_raised(f, x, y, VB_WIFI_W, h);
    if (g_wifi_stato == WIFI_STATO_CONNESSA) {
        livelli = (g_wifi_dbm + 100) / 12;          /* -50 dBm or better: four bars */
        if (livelli < 1) livelli = 1;
        if (livelli > 4) livelli = 4;
        colore = EX_GREEN_WIFI;
    } else {
        livelli = 4;
        colore = EX_DARK_GRAY;
    }
    for (k = 0; k < 4; k++)                         /* four rising bars */
        ex_fill_rect(f, x + 4 + k * 4, y + h - 5 - (k + 1) * 3, 3, (k + 1) * 3,
                     k < livelli ? colore : EX_DARK_GRAY);
    if (g_wifi_stato != WIFI_STATO_CONNESSA) {      /* the X */
        for (k = 0; k < 7; k++) {
            ex_fill_rect(f, x + 12 + k, y + 3 + k, 2, 1, EX_BLACK);
            ex_fill_rect(f, x + 18 - k, y + 3 + k, 2, 1, EX_BLACK);
        }
    }
}

static int wifi_sotto(int x, int y)
{
    return g_wifi_c_e && y >= 2 && y < BARRA_H - 2 && x >= VB_WIFI_X && x < VB_WIFI_X + VB_WIFI_W;
}

static void wifi_apri(void)
{
    static const char *const dove[] = { "/exwin/bin/exwifi", "/cdrom/exwin/bin/exwifi" };
    int k, stato = 0;

    if (g_wifi_pid > 0 && waitpid(g_wifi_pid, &stato, WNOHANG) == 0) return;
    g_wifi_pid = -1;
    for (k = 0; k < 2 && g_wifi_pid < 0; k++) {
        char *av[2];

        av[0] = (char *)dove[k];
        av[1] = 0;
        g_wifi_pid = spawn_ex(av[0], av, environ, 0, 0);
    }
    if (g_wifi_pid < 0) log_seriale("pm: il pannello WiFi (exwifi) non parte");
}

/* The box next to the icon: a small window above the bar, closed after a few
 * seconds by the same timer that asks wifid. */
static void avviso(const char *testo)
{
    int w = 12 + ex_text_width(EX_FONT_SYSTEM, testo), x;

    if (w > 400) w = 400;
    x = VB_WIFI_X + VB_WIFI_W - w;
    if (x < 2) x = 2;
    if (g_avviso) { ex_destroy(g_avviso); g_avviso = 0; }
    g_avviso = ex_create("window", "", EX_BORDER | EX_TOPMOST,
                         x, (int)g_sh - BARRA_H - 26, w, 24, 0, 0, 0);
    if (!g_avviso) return;
    ex_create("label", testo, EX_CHILD, 4, 3, w - 8, 18, g_avviso, 0, 0);
    /* ex_update only presents the buffer: with no procedure of its own the
     * box is painted by the base here, or it shows up empty and grey. */
    ex_default_proc(g_avviso, EXM_PAINT, 0, 0);
    ex_update(g_avviso);
    g_avviso_giri = AVVISO_GIRI;
}

typedef struct { int pid; } WifidAtteso;

static int filtro_wifid(const IpcMessage *m, void *d)
{
    const WifidAtteso *x = (const WifidAtteso *)d;

    if ((int)m->sender_pid != x->pid) return IPC_ALTRUI;
    return m->tipo == WIFID_MSG_STATO_R ? IPC_MIO : IPC_BUTTA;
}

/* Every WIFI_GIRO_MS: is there a radio, what does wifid say, what changed */
static void wifi_controlla(ExWindow barra)
{
    int        pid = ipc_lookup(WIFID_SERVIZIO), prima_c_e = g_wifi_c_e, prima = g_wifi_stato;
    WifidStato s;
    unsigned char buf[IPC_MSG_MAX_DATA];
    IpcMessage meta;
    WifidAtteso x;
    char       t[96];

    if (g_avviso && --g_avviso_giri <= 0) { ex_destroy(g_avviso); g_avviso = 0; }

    if (pid <= 0) {
        if (ipc_lookup(WIFI_SERVIZIO_0) > 0) {
            char *av[2] = { "/bin/wifid", 0 };

            spawn_ex(av[0], av, environ, 0, 0);     /* the user's own manager */
        }
        g_wifi_c_e = ipc_lookup(WIFI_SERVIZIO_0) > 0;
        g_wifi_stato = -1;
    } else {
        x.pid = pid;
        if (ipc_send((unsigned int)pid, WIFID_MSG_STATO, 0, 0) == 0 &&
            ipc_scegli(filtro_wifid, &x, &meta, buf, sizeof(buf), 300) >= 0 &&
            meta.len >= sizeof(s)) {
            memcpy(&s, buf, sizeof(s));
            g_wifi_c_e = s.scheda;
            g_wifi_stato = s.scheda ? s.radio.stato : -1;
            g_wifi_dbm = s.radio.potenza;
            if (g_wifi_stato == WIFI_STATO_CONNESSA) {
                if (prima != WIFI_STATO_CONNESSA || strcmp(g_wifi_ssid, s.radio.ssid) != 0) {
                    snprintf(t, sizeof(t), "WiFi: connesso a %s", s.radio.ssid);
                    if (prima != -1 || prima_c_e) avviso(t);
                }
                strncpy(g_wifi_ssid, s.radio.ssid, sizeof(g_wifi_ssid) - 1);
            } else if (prima == WIFI_STATO_CONNESSA) {
                snprintf(t, sizeof(t), "WiFi: %s %s", g_wifi_ssid,
                         g_wifi_stato == WIFI_STATO_CADUTA ? "persa" : "staccata");
                avviso(t);
            }
        }
    }
    if (g_wifi_c_e != prima_c_e || g_wifi_stato != prima) {
        wifi_disegna(barra);
        ex_update(barra);
    }
}

static int vb_sotto(int x, int y)
{
    int i;

    if (y < 2 || y >= BARRA_H - 2) return -1;
    for (i = 0; i < g_vb_n; i++)
        if (g_vb[i].w > 0 && x >= g_vb[i].x && x < g_vb[i].x + g_vb[i].w) return i;
    return -1;
}

/* -----------------------------------------------------------------------------
 * La barra
 * --------------------------------------------------------------------------- */
static long barra_proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    if (msg == EXM_COMMAND && wp == ID_AVVIO) { menu_apri(); return 0; }
    if (msg == EXM_SCREEN) { schermo_cambiato(lp); return 0; }

    /* Ctrl+Alt+Canc (@TASTI-SISTEMA): the three roads, and «Annulla» last —
     * Enter pressed without reading must do nothing. A second Ctrl+Alt+Canc
     * within five seconds restarts from the window server, even while this
     * question is open. */
    /* Il tasto Windows o Ctrl+Esc: il menu, con la prima voce gia' scelta
     * perche' chi l'ha aperto coi tasti continuera' coi tasti. Premuto di
     * nuovo, lo chiude. */
    if (msg == EXM_SYSTEM && wp == 1) {
        menu_apri();
        if (g_menu) { g_da_tastiera = 1; g_liv[0].sel = 0; voce_scegli(0); }
        return 0;
    }

    /* Stamp and Alt+Stamp: the picture is taken by a program of its own, so
     * the desktop does not stop while the PNG is compressed. */
    if (msg == EXM_SYSTEM && (wp == 2 || wp == 3)) {
        foto_apri(wp == 3);
        return 0;
    }

    if (msg == EXM_SYSTEM) {
        /* ! SHORT CAPTIONS: four buttons share the dialog's 420 pixels, and
         * «Esci dalla sessione» pushed «Annulla» out of it. The words go in
         * the question instead. */
        static const char *const voci[4] = {
            "Riavvia", "Esci", "Spegni", "Annulla"
        };
        int r = ex_dlg_scegli("Ctrl+Alt+Canc",
                              "Riavviare il sistema, uscire dalla sessione "
                              "grafica o spegnere? Ctrl+Alt+Canc di nuovo "
                              "entro 5 secondi riavvia subito.", voci, 4);

        if (r == 0) arresta(EXOS_RB_RESTART);
        else if (r == 1) { log_seriale("pm: uscita dalla sessione (Ctrl+Alt+Canc)");
                           ex_shutdown_desktop(); }
        else if (r == 2) arresta(EXOS_RB_POWEROFF);
        return 0;
    }

    if (msg == EXM_TIMER) {
        if (g_vb_veloce) {
            g_vb_lampo = !g_vb_lampo;
            vb_disegna(f);
            ex_update(f);
            if (++g_vb_giri % (WIFI_GIRO_MS / VB_LAMPO_MS) != 0) return EX_NO_REDRAW;
        }
        foto_controlla(); raccogli_figli(); wifi_controlla(f); ss_controlla();
        avvii_controlla();
        return 0;
    }

    if (msg == EXM_WINDOW_LIST) {
        vb_leggi();
        vb_ritmo(f);
        vb_disegna(f);
        vol_disegna(f);
        wifi_disegna(f);
        ex_update(f);
        arr_controlla();            /* a shutdown in progress watches it too */
        return 0;
    }

    if (msg == EXM_MOUSE_DOWN) {
        int i = vb_sotto(EX_X(lp), EX_Y(lp));

        if (i >= 0) { ex_activate_window_id(g_vb[i].v.id); return 0; }
        if (vol_sotto(EX_X(lp), EX_Y(lp))) { vol_apri(); return 0; }
        if (wifi_sotto(EX_X(lp), EX_Y(lp))) { wifi_apri(); return 0; }
    }

    if (msg == EXM_PAINT) {
        long r = ex_default_proc(f, msg, wp, lp);

        vb_disegna(f);
        vol_disegna(f);
        wifi_disegna(f);
        ex_update(f);
        return r;
    }
    return ex_default_proc(f, msg, wp, lp);
}

/* -----------------------------------------------------------------------------
 * La scrivania si ridisegna da se'
 *
 * ! SENZA UNA PROCEDURA, IL RIDISEGNO DI DEFAULT LA RIEMPIE DI GRIGIO. Fino al
 * 18 agosto 2026 la scrivania si creava con `0` al posto della procedura, e il
 * colore e l'immagine si mettevano UNA VOLTA subito dopo. Poi bastava un clic
 * sullo sfondo — che fa riordinare le finestre e quindi chiedere un ridisegno —
 * perche' ex_default_proc ripulisse tutto col grigio di una finestra vuota:
 * la scrivania si cancellava, immagine compresa, e non tornava piu'.
 *
 * ! DISEGNARE UNA VOLTA VA BENE FINCHE' NESSUNO CHIEDE DI RIDISEGNARE, ed e' la
 * forma piu' facile di questo errore: funziona perfettamente finche' non si
 * tocca niente. Chi possiede dei pixel deve saperli rifare su richiesta.
 *
 * ! E SI RILEGGE IL FILE OGNI VOLTA, che e' il prezzo dichiarato: tenere
 * l'immagine decodificata vorrebbe dire una copia da 1,8 MB in un processo che
 * la usa quando lo scoprono. Succede quando la scrivania viene scoperta, non a
 * ogni fotogramma.
 *
 * Rende 0 se c'era un'immagine e non si e' potuta leggere.
 * --------------------------------------------------------------------------- */
static ExWindow  g_scr = 0;
static const char *g_sfondo = 0;

/* L'intro all'avvio della scrivania (9 ottobre 2026): 1 = si suona. Si spegne
 * con  suono_avvio = no  in pm.cfg. */
static int g_suono_avvio = 1;      /* declared above, with the Settings window */

static void desk_disegna(void);      /* the icons: see @PM-DESKTOP below */

static void desk_disponi(void);
static int  scrivania_disegna(void);

/* (0.040, voce 184) EXM_SCREEN, to the desktop and to the bar, in either
 * order: the second finds g_sw already right and only redraws. */
static void schermo_cambiato(long lp)
{
    unsigned int w = (unsigned int)EX_X(lp), h = (unsigned int)EX_Y(lp);

    if (w == 0 || h == 0) ex_screen_size(&w, &h);
    g_sw = w;
    g_sh = h;
    if (g_menu) menu_chiudi();          /* it was placed for the old screen */
    desk_disponi();
    if (g_scr) { scrivania_disegna(); ex_update(g_scr); }
    if (g_barra) { vb_disponi(); ex_default_proc(g_barra, EXM_PAINT, 0, 0); }
}

static int scrivania_disegna(void)
{
    int ok = 1;

    if (!g_scr) return 1;

    ex_fill_rect(g_scr, 0, 0, (int)g_sw, (int)g_sh - BARRA_H, EX_DESKTOP_COLOR);
    if (g_sfondo &&
        !ex_draw_image_mode(g_scr, g_sfondo, 0, 0, (int)g_sw,
                             (int)g_sh - BARRA_H, g_sfondo_modo, EX_DESKTOP_COLOR))
        ok = 0;
    desk_disegna();
    return ok;
}

/* =============================================================================
 * THE DESKTOP'S ICONS (@PM-DESKTOP and @PM-UNITA, 27 September 2026)
 *
 * On the left, in columns from the top: what is in the profile's «desktop»
 * directory — $HOME/desktop, /root/desktop for root — files, directories and
 * links to programs. On the right, one column: the mounted drives (CD, USB
 * sticks, floppies, disks). Click selects; double click opens:
 *
 *     a drive or a directory   the file manager, INSIDE it
 *     a link (.lnk)            the program it names
 *     a file                   by its extension: the editor, Archivi, the
 *                              browser; anything else, the file manager on
 *                              the desktop directory
 *
 * ! A LINK IS A SMALL TEXT FILE, «nome.lnk»: EX-OS has no symbolic links on
 * FAT, and a text file anyone can write by hand is the simplest thing that
 * works everywhere:
 *
 *     percorso = /exwin/bin/exeditor    (required)
 *     nome     = Editor                 (optional: the caption)
 *     icona    = /exwin/icon/...ico     (optional: otherwise the program's
 *                                        own, from applicazioni.txt)
 *
 * ! THE DRIVES ARE READ FROM THE KERNEL'S MOUNT TABLE (mountinfo), and the
 * list is looked at again every DESK_GIRO ms: a CD put in, a stick mounted
 * by automount (started by /boot/avvio.sh) appear on their own. Nothing is
 * redrawn when nothing changed — a signature of names says so.
 *
 * ! WHERE THERE IS NO ICON FILE, A PICTOGRAM IS DRAWN: /exwin/icon/tipi/ is
 * still empty, and a desktop cannot show nothing. The day the drawings exist
 * (cartella.ico, file.ico...), they win.
 * ============================================================================= */
#define DESK_MAX    48
#define DESK_CELLA  76          /* one icon with its caption */
#define DESK_ICONA  32
#define DESK_GIRO   2000

enum { DV_CARTELLA, DV_FILE, DV_LNK, DV_CD, DV_FLOPPY, DV_USB, DV_DISCO };

typedef struct {
    char    nome[40];           /* the caption */
    char    perc[160];          /* what it is: file, directory, mount point */
    char    apri[160];          /* for a link: the program */
    int     tipo;               /* DV_* */
    int     cartella_lnk;       /* a link whose `percorso` is a directory */
    ExIcon ic;                 /* 0 = draw the pictogram */
    int     x, y;
} VoceDesk;

static VoceDesk     g_dv[DESK_MAX];
static int          g_dv_n = 0;
static int          g_dv_sel = -1;
static unsigned int g_dv_firma = 0;
static char         g_desk_dir[160];

/* =============================================================================
 * THE PROFILE'S OWN FOLDERS (30 September 2026, asked by the user)
 *
 * Documents, Images and Media are made inside the profile, and each gets a
 * link on the desktop, so they open with a double click.
 *
 * ! THE LINK IS MADE ONLY WITH THE FOLDER, the first time. mkdir fails when
 * the folder is already there, and then nothing is written: a link the user
 * has taken away does not come back at every start.
 *
 * ! AND FROM THE DESKTOP ONLY THE LINK GOES AWAY: the folder is in the
 * profile, not on the desktop, and "Cancella" on its link says so
 * (desk_cancella_voce). Losing one's documents to a click on an icon is not
 * a thing a desktop should allow.
 * ============================================================================= */
static const char *const CARTELLE_PROFILO[] = { "Documents", "Images", "Media", 0 };

static void desk_cartelle_profilo(const char *casa)
{
    int i;

    for (i = 0; CARTELLE_PROFILO[i]; i++) {
        char dir[200], lnk[240], riga[260];
        int  fd;

        snprintf(dir, sizeof(dir), "%s/%s", casa, CARTELLE_PROFILO[i]);
        if (mkdir(dir, 0755) != 0) continue;            /* already there */
        snprintf(lnk, sizeof(lnk), "%s/%s.lnk", g_desk_dir, CARTELLE_PROFILO[i]);
        fd = open(lnk, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd < 0) continue;
        snprintf(riga, sizeof(riga), "# collegamento\npercorso = %s\nnome = %s\n",
                 dir, CARTELLE_PROFILO[i]);
        (void)write(fd, riga, strlen(riga));
        close(fd);
    }
}

static void desk_dir_trova(void)
{
    const char *casa = getenv("HOME");

    if (!casa || !casa[0] || strcmp(casa, "/") == 0)
        casa = (getuid() == 0) ? "/root" : "";
    snprintf(g_desk_dir, sizeof(g_desk_dir), "%s/desktop", casa);
    /* Made if missing, so there is a place to put things: on a read-only
     * system it simply fails, and the desktop shows the drives only. */
    if (casa[0]) mkdir(casa, 0700);
    mkdir(g_desk_dir, 0755);
    if (casa[0]) desk_cartelle_profilo(casa);
}

static unsigned int desk_firma_agg(unsigned int h, const char *s)
{
    while (*s) h = (h ^ (unsigned char)*s++) * 16777619u;
    return (h ^ '|') * 16777619u;
}

/* The program's icon from the menu, matching the path. */
static ExIcon desk_icona_app(const char *prog)
{
    return icona_cerca(prog, 0);
}

static void desk_lnk_leggi(VoceDesk *v)
{
    char buf[512], *riga, *dopo;
    int  fd = open(v->perc, O_RDONLY, 0), n;

    v->apri[0] = '\0';
    if (fd < 0) return;
    n = (int)read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0) return;
    buf[n] = '\0';
    for (riga = buf; riga && *riga; riga = dopo) {
        char *ug, *val, *e;

        dopo = strchr(riga, '\n');
        if (dopo) *dopo++ = '\0';
        ug = strchr(riga, '=');
        if (!ug || riga[0] == '#') continue;
        *ug = '\0';
        val = ug + 1;
        while (*val == ' ' || *val == '\t') val++;
        e = val + strlen(val);
        while (e > val && (e[-1] == ' ' || e[-1] == '\r')) *--e = '\0';
        e = riga + strlen(riga);
        while (e > riga && e[-1] == ' ') *--e = '\0';

        if (strcmp(riga, "percorso") == 0) {
            strncpy(v->apri, val, sizeof(v->apri) - 1);
            v->apri[sizeof(v->apri) - 1] = '\0';
        } else if (strcmp(riga, "nome") == 0 && val[0]) {
            strncpy(v->nome, val, sizeof(v->nome) - 1);
            v->nome[sizeof(v->nome) - 1] = '\0';
        } else if (strcmp(riga, "icona") == 0 && val[0]) {
            v->ic = ex_icon_open(val);
        }
    }
    if (!v->ic && v->apri[0]) v->ic = desk_icona_app(v->apri);
    {
        struct stat st;
        v->cartella_lnk = (v->apri[0] && stat(v->apri, &st) == 0 && S_ISDIR(st.st_mode));
    }
}

static int desk_tipo_unita(const MountInfo *m)
{
    const char *d = m->dev, *p = m->punto;

    if (strstr(d, "cd") || strstr(d, "atapi") || strstr(p, "cdrom")) return DV_CD;
    if (d[0] == 'f' && d[1] == 'd') return DV_FLOPPY;
    if (strstr(d, "usb") || strstr(p, "USB") || strstr(p, "usb")) return DV_USB;
    return DV_DISCO;
}

/* Reads drives and the desktop directory; returns the signature. With
 * `tieni` the entries are kept, otherwise only the signature is computed. */
static unsigned int desk_leggi(int tieni)
{
    MountInfo    mi[8];
    unsigned int h = 2166136261u, start = 0;
    int          n, i, k = 0;
    DIR         *d;

    if (tieni) g_dv_n = 0;

    /* The drives: everything mounted except the root. */
    while ((n = mountinfo(mi, 8, start)) > 0) {
        for (i = 0; i < n; i++) {
            const char *nome;

            if (strcmp(mi[i].punto, "/") == 0) continue;
            h = desk_firma_agg(h, mi[i].punto);
            if (!tieni || g_dv_n >= DESK_MAX) continue;
            nome = strrchr(mi[i].punto, '/');
            nome = (nome && nome[1]) ? nome + 1 : mi[i].punto;
            memset(&g_dv[g_dv_n], 0, sizeof(VoceDesk));
            strncpy(g_dv[g_dv_n].nome, nome, sizeof(g_dv[0].nome) - 1);
            strncpy(g_dv[g_dv_n].perc, mi[i].punto, sizeof(g_dv[0].perc) - 1);
            g_dv[g_dv_n].tipo = desk_tipo_unita(&mi[i]);
            g_dv_n++;
            k++;
        }
        start += (unsigned int)n;
        if (n < 8) break;
    }

    /* The profile's desktop directory. */
    d = opendir(g_desk_dir);
    if (d) {
        struct dirent *e;

        while ((e = readdir(d)) != 0) {
            VoceDesk *v;
            size_t    l;

            if (e->d_name[0] == '.') continue;          /* . .. and hidden */
            h = desk_firma_agg(h, e->d_name);
            if (!tieni || g_dv_n >= DESK_MAX) continue;
            v = &g_dv[g_dv_n];
            memset(v, 0, sizeof(*v));
            strncpy(v->nome, e->d_name, sizeof(v->nome) - 1);
            snprintf(v->perc, sizeof(v->perc), "%s/%s", g_desk_dir, e->d_name);
            l = strlen(v->nome);
            if (e->d_type == DT_DIR) {
                v->tipo = DV_CARTELLA;
            } else if (l > 4 && strcmp(v->nome + l - 4, ".lnk") == 0) {
                v->tipo = DV_LNK;
                v->nome[l - 4] = '\0';                  /* the caption */
                desk_lnk_leggi(v);
            } else {
                v->tipo = DV_FILE;
            }
            g_dv_n++;
        }
        closedir(d);
    }
    (void)k;
    return h;
}

/* Drives on the right, one column; desktop entries on the left, columns
 * filled from the top. */
static void desk_disponi(void)
{
    int alto = (int)g_sh - BARRA_H, ya = 8, xs = 8, ys = 8, i;

    for (i = 0; i < g_dv_n; i++) {
        VoceDesk *v = &g_dv[i];

        if (v->tipo >= DV_CD) {
            v->x = (int)g_sw - DESK_CELLA - 8;
            v->y = ya;
            ya += DESK_CELLA;
        } else {
            if (ys + DESK_CELLA > alto) { ys = 8; xs += DESK_CELLA; }
            v->x = xs;
            v->y = ys;
            ys += DESK_CELLA;
        }
    }
}

static void desk_cerchio(int cx, int cy, int r, unsigned int c)
{
    int dy;

    for (dy = -r; dy <= r; dy++) {
        int dx = 0;
        while ((dx + 1) * (dx + 1) + dy * dy <= r * r) dx++;
        ex_fill_rect(g_scr, cx - dx, cy + dy, 2 * dx + 1, 1, c);
    }
}

/* The pictograms, 32x32, for what has no icon file. */
#define DV_LNK_CARTELLA 100     /* only for drawing: a link to a folder */
static void desk_pittogramma(int tipo, int x, int y)
{
    switch (tipo) {
    case DV_LNK_CARTELLA:       /* the folder, with the little arrow box */
        ex_fill_rect(g_scr, x + 2, y + 6, 12, 4, 0x00D0A030);
        ex_fill_rect(g_scr, x + 2, y + 9, 28, 19, 0x00E8C050);
        ex_draw_raised(g_scr, x + 2, y + 9, 28, 19);
        ex_fill_rect(g_scr, x + 4, y + 20, 10, 10, EX_WHITE);
        ex_draw_rect(g_scr, x + 4, y + 20, 10, 10, EX_BLACK);
        ex_fill_rect(g_scr, x + 7, y + 23, 5, 2, EX_BLUE);
        ex_fill_rect(g_scr, x + 10, y + 23, 2, 5, EX_BLUE);
        break;
    case DV_CARTELLA:
        ex_fill_rect(g_scr, x + 2, y + 6, 12, 4, 0x00D0A030);
        ex_fill_rect(g_scr, x + 2, y + 9, 28, 19, 0x00E8C050);
        ex_draw_raised(g_scr, x + 2, y + 9, 28, 19);
        break;
    case DV_LNK:
    case DV_FILE:
        ex_fill_rect(g_scr, x + 6, y + 2, 20, 28, EX_WHITE);
        ex_draw_rect(g_scr, x + 6, y + 2, 20, 28, EX_BLACK);
        ex_fill_rect(g_scr, x + 9, y + 9, 14, 1, 0x00808080);
        ex_fill_rect(g_scr, x + 9, y + 13, 14, 1, 0x00808080);
        ex_fill_rect(g_scr, x + 9, y + 17, 10, 1, 0x00808080);
        if (tipo == DV_LNK) {                   /* the little arrow box */
            ex_fill_rect(g_scr, x + 4, y + 20, 10, 10, EX_WHITE);
            ex_draw_rect(g_scr, x + 4, y + 20, 10, 10, EX_BLACK);
            ex_fill_rect(g_scr, x + 7, y + 23, 5, 2, EX_BLUE);
            ex_fill_rect(g_scr, x + 10, y + 23, 2, 5, EX_BLUE);
        }
        break;
    case DV_CD:
        desk_cerchio(x + 16, y + 16, 14, 0x00C0C0C8);
        desk_cerchio(x + 16, y + 16, 12, 0x00E0E0F0);
        desk_cerchio(x + 16, y + 16, 4, 0x00606060);
        desk_cerchio(x + 16, y + 16, 2, EX_DESKTOP_COLOR);
        break;
    case DV_FLOPPY:
        ex_fill_rect(g_scr, x + 3, y + 3, 26, 26, 0x00303050);
        ex_fill_rect(g_scr, x + 9, y + 3, 14, 9, 0x00B0B0B0);
        ex_fill_rect(g_scr, x + 7, y + 17, 18, 12, EX_WHITE);
        break;
    case DV_USB:
        ex_fill_rect(g_scr, x + 10, y + 2, 12, 8, 0x00B0B0B0);
        ex_fill_rect(g_scr, x + 8, y + 10, 16, 20, 0x00303030);
        ex_fill_rect(g_scr, x + 14, y + 14, 4, 4, 0x0040C040);
        break;
    default:                                    /* DV_DISCO */
        ex_fill_rect(g_scr, x + 1, y + 8, 30, 18, 0x00909090);
        ex_draw_raised(g_scr, x + 1, y + 8, 30, 18);
        ex_fill_rect(g_scr, x + 24, y + 20, 4, 3, 0x0040C040);
        break;
    }
}

static void desk_disegna(void)
{
    int i;

    for (i = 0; i < g_dv_n; i++) {
        VoceDesk *v = &g_dv[i];
        int       ix = v->x + (DESK_CELLA - DESK_ICONA) / 2, iy = v->y + 4;
        char      t[12];
        int       l, tx;

        if (v->ic) ex_icon_draw(g_scr, v->ic, ix, iy, DESK_ICONA, EX_DESKTOP_COLOR);
        else       desk_pittogramma(v->cartella_lnk ? DV_LNK_CARTELLA : v->tipo, ix, iy);

        /* The caption, cut to nine characters with «~», white on a dark
         * shadow so it reads on any image; blue when selected. */
        strncpy(t, v->nome, 9);
        t[9] = '\0';
        if (strlen(v->nome) > 9) t[8] = '~';
        l = (int)strlen(t);
        tx = v->x + (DESK_CELLA - l * 8) / 2;
        if (i == g_dv_sel) ex_fill_rect(g_scr, tx - 2, iy + DESK_ICONA + 2, l * 8 + 4, 18, EX_BLUE);
        else               ex_draw_text(g_scr, tx + 1, iy + DESK_ICONA + 4, t, EX_BLACK);
        ex_draw_text(g_scr, tx, iy + DESK_ICONA + 3, t, EX_WHITE);
    }
}

static int desk_sotto(int x, int y)
{
    int i;

    for (i = 0; i < g_dv_n; i++)
        if (x >= g_dv[i].x && x < g_dv[i].x + DESK_CELLA &&
            y >= g_dv[i].y && y < g_dv[i].y + DESK_CELLA) return i;
    return -1;
}

/* Starts a program of ExWin with one argument; from the CD the programs live
 * under /cdrom, as the menu's do. */
static void desk_lancia(const char *prog, const char *arg)
{
    char  p[200];
    char *av[3];
    struct stat st;

    strncpy(p, prog, sizeof(p) - 1);
    p[sizeof(p) - 1] = '\0';
    if (stat(p, &st) != 0 && strncmp(prog, "/exwin/", 7) == 0)
        snprintf(p, sizeof(p), "/cdrom%s", prog);
    av[0] = p;
    av[1] = (char *)arg;
    av[2] = 0;
    if (spawn_ex(av[0], av, environ, 0, 0) < 0) {
        char m[260];
        snprintf(m, sizeof(m), "Non riesco ad avviare %s.", prog);
        ex_dlg_avviso("Scrivania", m);
    }
}

static void desk_apri(int i)
{
    VoceDesk   *v = &g_dv[i];
    const char *e;

    switch (v->tipo) {
    case DV_LNK:
        /* A link to a folder opens it in the file manager, as the folder
         * itself would; to a program, runs it. */
        if (v->cartella_lnk) { desk_lancia("/exwin/bin/filemgr", v->apri); return; }
        if (v->apri[0]) desk_lancia(v->apri, 0);
        else ex_dlg_avviso("Scrivania", "Il collegamento non dice che cosa "
                           "aprire: manca la riga \"percorso = ...\".");
        return;
    case DV_FILE:
        /* ! LE ASSOCIAZIONI SONO QUELLE DI tipi.txt (29 settembre 2026,
         * @ASSOCIAZIONI): qui c'era un elenco suo, diverso — le immagini col
         * navigatore — e un file sconosciuto apriva il file manager. */
        (void)e;
        {
            char prog[200];
            if (ex_open_file(v->perc, prog, sizeof(prog)) < 0) {
                char m[260];
                snprintf(m, sizeof(m), "Non riesco ad avviare %s.", prog);
                ex_dlg_avviso("Scrivania", m);
            }
        }
        return;
    default:                    /* a directory or a drive: the file manager */
        desk_lancia("/exwin/bin/filemgr", v->perc);
        return;
    }
}

/* Every DESK_GIRO ms: anything new? Read again and redraw only then. */
static void desk_controlla(int forza)
{
    unsigned int f = desk_leggi(0);

    if (!forza && f == g_dv_firma) return;
    g_dv_firma = desk_leggi(1);
    if (g_dv_sel >= g_dv_n) g_dv_sel = -1;
    desk_disponi();
    if (g_scr) { scrivania_disegna(); ex_update(g_scr); }
}



/* =============================================================================
 * THE RIGHT BUTTON ON THE DESKTOP (29 September 2026, @DESK-MENU)
 *
 * Asked for: create, rename, delete and copy folders and files from the
 * desktop. Everything happens in the desktop directory ($HOME/desktop); the
 * drives only offer "Apri", since renaming or deleting a mount point from
 * here is never what was meant.
 *
 * ! THE CLIPBOARD IS THIS PROCESS'S, one path at a time: Copia or Taglia
 * remember it, Incolla puts it on the desktop. A pasted name that is already
 * there becomes "copia di NAME" rather than overwriting it - the VFS
 * truncates on open, and what is lost that way does not come back.
 * ============================================================================= */
#define DESK_PROF   16          /* nesting a copy or a delete goes down to */

static char g_dv_app[160] = "";         /* the path copied or cut, "" = none */
static int  g_dv_taglia = 0;

static int desk_e_dir(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

static int desk_copia_file(const char *da, const char *a)
{
    static char buf[4096];
    int fa, fb, n;

    fa = open(da, O_RDONLY, 0);
    if (fa < 0) return -1;
    fb = open(a, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fb < 0) { close(fa); return -1; }
    while ((n = (int)read(fa, buf, sizeof(buf))) > 0)
        if ((int)write(fb, buf, (unsigned int)n) != n) { n = -1; break; }
    close(fa);
    close(fb);
    return n < 0 ? -1 : 0;
}

/* Copies a file or a whole directory; 0 = done. */
static int desk_copia(const char *da, const char *a, int giu)
{
    DIR           *d;
    struct dirent *e;
    int            r = 0;

    if (!desk_e_dir(da)) return desk_copia_file(da, a);
    if (giu > DESK_PROF) return -1;
    /* ! NOT INTO ITSELF: a folder pasted inside its own subtree would copy
     * forever, each level holding the one before. */
    if (strncmp(a, da, strlen(da)) == 0 && a[strlen(da)] == '/') return -1;
    if (mkdir(a, 0755) < 0 && errno != EEXIST) return -1;
    d = opendir(da);
    if (!d) return -1;
    while (r == 0 && (e = readdir(d)) != 0) {
        char s[200], t[200];

        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        snprintf(s, sizeof(s), "%s/%s", da, e->d_name);
        snprintf(t, sizeof(t), "%s/%s", a, e->d_name);
        r = desk_copia(s, t, giu + 1);
    }
    closedir(d);
    return r;
}

/* Deletes a file or a whole directory; 0 = done. The directory is read again
 * from the start after every removal: readdir over a directory being emptied
 * is not something to trust. */
static int desk_cancella(const char *p, int giu)
{
    struct stat st;

    /* ! lstat (kernel 0.382): a link to a folder goes as a link; with stat
     * the delete went into the target through it and emptied it */
    if (lstat(p, &st) != 0 || !S_ISDIR(st.st_mode)) return unlink(p) == 0 ? 0 : -1;
    if (giu > DESK_PROF) return -1;
    for (;;) {
        DIR           *d = opendir(p);
        struct dirent *e;
        char           s[200];
        int            trovato = 0;

        if (!d) return -1;
        while ((e = readdir(d)) != 0) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            snprintf(s, sizeof(s), "%s/%s", p, e->d_name);
            trovato = 1;
            break;
        }
        closedir(d);
        if (!trovato) break;
        if (desk_cancella(s, giu + 1) != 0) return -1;
    }
    return rmdir(p) == 0 ? 0 : -1;
}

static const char *desk_base(const char *p)
{
    const char *u = strrchr(p, '/');
    return u ? u + 1 : p;
}

/* The name as typed, checked: not empty, no "/", not taken. */
static int desk_nome_nuovo(const char *titolo, const char *domanda,
                           const char *ok, char *nome, unsigned int max,
                           char *perc, unsigned int pmax)
{
    if (!ex_dlg_chiedi(titolo, domanda, ok, nome, max) || !nome[0]) return 0;
    if (strchr(nome, '/') || !strcmp(nome, ".") || !strcmp(nome, "..")) {
        ex_dlg_avviso(titolo, "Un nome non contiene \"/\" e non e' \".\" "
                      "ne' \"..\".");
        return 0;
    }
    snprintf(perc, pmax, "%s/%s", g_desk_dir, nome);
    if (access(perc, 0) == 0) {
        char m[160];
        snprintf(m, sizeof(m), "%s esiste gia' sulla scrivania.", nome);
        ex_dlg_avviso(titolo, m);
        return 0;
    }
    return 1;
}

static void desk_errore(const char *titolo, const char *cosa)
{
    char m[260];
    snprintf(m, sizeof(m), "%s: %s.", cosa, strerror(errno));
    ex_dlg_avviso(titolo, m);
}

static void desk_nuovo(int cartella)
{
    char nome[40] = "", p[200];
    int  fd;

    if (!desk_nome_nuovo(cartella ? "Nuova cartella" : "Nuovo file",
                         "Il nome:", "Crea", nome, sizeof(nome), p, sizeof(p)))
        return;
    if (cartella) {
        if (mkdir(p, 0755) < 0) desk_errore("Nuova cartella", nome);
        return;
    }
    fd = open(p, O_WRONLY | O_CREAT, 0644);
    if (fd < 0) desk_errore("Nuovo file", nome);
    else close(fd);
}

static void desk_rinomina(VoceDesk *v)
{
    char nome[40], p[200], domanda[80];

    strncpy(nome, desk_base(v->perc), sizeof(nome) - 1);
    nome[sizeof(nome) - 1] = '\0';
    snprintf(domanda, sizeof(domanda), "Il nome nuovo di %s:", nome);
    if (!desk_nome_nuovo("Rinomina", domanda, "Rinomina", nome, sizeof(nome),
                         p, sizeof(p)))
        return;
    if (rename(v->perc, p) != 0) desk_errore("Rinomina", v->nome);
}

static void desk_cancella_voce(VoceDesk *v)
{
    char m[200];
    int  dir = desk_e_dir(v->perc);

    /* ! A LINK IS REMOVED, NEVER WHAT IT POINTS TO — and for a folder that
     * matters enough to be said: desk_cancella gets the .lnk file only. */
    if (v->tipo == DV_LNK && v->cartella_lnk) {
        char mm[400];
        snprintf(mm, sizeof(mm), "Tolgo dalla scrivania il collegamento a %s?\n\n"
                 "La cartella NON si cancella: resta in %s con tutto quello che "
                 "contiene. Se vuoi cancellarla, fallo dal file manager.",
                 v->nome, v->apri);
        if (!ex_dlg_conferma("Togli il collegamento", mm, "Togli", "Annulla")) return;
        if (desk_cancella(v->perc, 0) != 0) desk_errore("Togli il collegamento", v->nome);
        return;
    }
    snprintf(m, sizeof(m), dir ? "Cancello la cartella %s e tutto quello che "
             "contiene?" : "Cancello %s?", desk_base(v->perc));
    if (!ex_dlg_conferma("Cancella", m, "Cancella", "Annulla")) return;
    if (desk_cancella(v->perc, 0) != 0) desk_errore("Cancella", v->nome);
    if (!strcmp(g_dv_app, v->perc)) g_dv_app[0] = '\0';
}

static void desk_incolla(void)
{
    char a[200];
    const char *b;
    int  k;

    if (!g_dv_app[0]) {
        ex_dlg_avviso("Incolla", "Non c'e' niente da incollare: prima Copia "
                      "o Taglia.");
        return;
    }
    if (access(g_dv_app, 0) != 0) {
        ex_dlg_avviso("Incolla", "Quello che era stato copiato non c'e' piu'.");
        g_dv_app[0] = '\0';
        return;
    }
    b = desk_base(g_dv_app);
    snprintf(a, sizeof(a), "%s/%s", g_desk_dir, b);
    if (!strcmp(a, g_dv_app) && g_dv_taglia) { g_dv_app[0] = '\0'; return; }
    for (k = 1; access(a, 0) == 0 && k < 100; k++) {
        if (k == 1) snprintf(a, sizeof(a), "%s/copia di %s", g_desk_dir, b);
        else        snprintf(a, sizeof(a), "%s/copia %d di %s", g_desk_dir, k, b);
    }
    if (access(a, 0) == 0) { ex_dlg_avviso("Incolla", "Troppe copie."); return; }

    /* Cut: a rename when it can (same drive), otherwise copy and delete. */
    if (g_dv_taglia && rename(g_dv_app, a) == 0) { g_dv_app[0] = '\0'; return; }
    if (desk_copia(g_dv_app, a, 0) != 0) {
        desk_errore("Incolla", b);
        return;
    }
    if (g_dv_taglia) {
        if (desk_cancella(g_dv_app, 0) != 0) desk_errore("Taglia", b);
        g_dv_app[0] = '\0';
    }
}

static void desk_menu(ExWindow f, int x, int y)
{
    static const char *const VUOTO[] = { "Nuova cartella", "Nuovo file",
                                         "-", "Incolla" };
    static const char *const VOCE[]  = { "Apri", "-", "Rinomina", "Copia",
                                         "Taglia", "Cancella", "-",
                                         "Nuova cartella", "Nuovo file",
                                         "Incolla" };
    static const char *const UNITA[] = { "Apri" };
    int       i = desk_sotto(x, y), k;
    VoceDesk *v;

    if (i != g_dv_sel) { g_dv_sel = i; scrivania_disegna(); ex_update(f); }
    if (i < 0) {
        k = ex_popup_menu(f, x, y, VUOTO, 4);
        if (k == 0) desk_nuovo(1);
        else if (k == 1) desk_nuovo(0);
        else if (k == 3) desk_incolla();
    } else if (g_dv[i].tipo >= DV_CD) {
        if (ex_popup_menu(f, x, y, UNITA, 1) == 0) desk_apri(i);
        return;
    } else {
        v = &g_dv[i];
        k = ex_popup_menu(f, x, y, VOCE, 10);
        switch (k) {
        case 0: desk_apri(i); return;
        case 2: desk_rinomina(v); break;
        case 3:
        case 4:
            strncpy(g_dv_app, v->perc, sizeof(g_dv_app) - 1);
            g_dv_app[sizeof(g_dv_app) - 1] = '\0';
            g_dv_taglia = (k == 4);
            return;
        case 5: desk_cancella_voce(v); break;
        case 7: desk_nuovo(1); break;
        case 8: desk_nuovo(0); break;
        case 9: desk_incolla(); break;
        default: return;
        }
    }
    desk_controlla(1);          /* what changed shows at once, not in 2 s */
}
static long scr_proc(ExWindow f, unsigned int msg, unsigned int wp, long lp)
{
    /* ! E SI MANDA AL SERVER SUBITO. Disegnare riempie la zona condivisa; e'
     * ex_update che dice al server di ricomporla. Senza, la scrivania
     * sarebbe giusta nella memoria del processo e grigia sullo schermo — che
     * e' esattamente il difetto di prima, con una causa in piu' da cercare. */
    if (msg == EXM_PAINT) { scrivania_disegna(); ex_update(f); return 0; }

    /* (0.040, voce 184) the screen changed mode: the server has already sized
     * this window and the bar; the icons are laid again by the new size */
    if (msg == EXM_SCREEN) { schermo_cambiato(lp); return 0; }

    /* The icons (@PM-DESKTOP, @PM-UNITA): a click selects, a double click
     * opens, and the clock looks for new drives and files. */
    /* ! NOT 0: that makes the toolkit redraw the whole desktop, 800x572,
     * every DESK_GIRO ms even when nothing changed. desk_controlla draws by
     * itself when something did. */
    if (msg == EXM_TIMER) { desk_controlla(0); return EX_NO_REDRAW; }
    /* ! A CLICK ON THE DESKTOP CLOSES THE START MENU (pm 0.028, voce 80, the
     * user): the menu is a window of its own, TOPMOST, and stayed open over
     * a desktop that was being used. Then the click does what it does. */
    if ((msg == EXM_MOUSE_DOWN || msg == EXM_DOUBLE_CLICK || msg == EXM_RIGHT_CLICK) && g_menu)
        menu_chiudi();
    if (msg == EXM_MOUSE_DOWN || msg == EXM_DOUBLE_CLICK) {
        int i = desk_sotto(EX_X(lp), EX_Y(lp));

        if (i != g_dv_sel) {
            g_dv_sel = i;
            scrivania_disegna();
            ex_update(f);
        }
        if (msg == EXM_DOUBLE_CLICK && i >= 0) desk_apri(i);
        return 0;
    }
    if (msg == EXM_RIGHT_CLICK) { desk_menu(f, EX_X(lp), EX_Y(lp)); return 0; }
    return ex_default_proc(f, msg, wp, lp);
}

/* =============================================================================
 * THE DESKTOP IMAGE, CHOSEN FROM THE SETTINGS (@PM-SFONDO, 27 September 2026)
 *
 * Saved in the PROFILE of whoever is logged in — $HOME/.exwin/config/pm.cfg,
 * so /root/.exwin/config/pm.cfg for root and /home/<utente>/.exwin/config/
 * pm.cfg for a user (asked on 27 September 2026: one desktop per person, not
 * one per machine). Read at start unless `pm -s FILE` says otherwise.
 * Applied at once: the desktop is repainted.
 *
 * ! AN IMAGE THAT DOES NOT LOAD IS NOT KEPT: the desktop goes back to the one
 * before and says so. Saved anyway, the next start would open on a grey
 * desktop and nobody would know why.
 * ============================================================================= */
static char g_sfondo_buf[160];

/* The profile: $HOME, as login sets it. Without login (the live CD) HOME is
 * «/», and then root's profile is /root. Fills `dir` with .../.exwin/config
 * and `cfg` with the file; `crea` makes the directories on the way. */
static void profilo_cfg(char *dir, char *cfg, unsigned int max, int crea)
{
    const char *casa = getenv("HOME");
    char        t[160];

    if (!casa || !casa[0] || strcmp(casa, "/") == 0)
        casa = (getuid() == 0) ? "/root" : "/";
    if (crea) {
        mkdir(casa, 0700);
        snprintf(t, sizeof(t), "%s/.exwin", strcmp(casa, "/") ? casa : "");
        mkdir(t, 0755);
    }
    snprintf(dir, max, "%s/.exwin/config", strcmp(casa, "/") ? casa : "");
    if (crea) mkdir(dir, 0755);
    snprintf(cfg, max, "%s/pm.cfg", dir);
}

/* The value of `chiave` in a pm.cfg read into buf: only at the start of a
 * line and followed by spaces or '=', so salvaschermo does not find
 * salvaschermo_minuti. NULL if missing; the value runs to the end of line. */
static char *cfg_valore(char *buf, const char *chiave)
{
    size_t n = strlen(chiave);
    char  *p = buf;

    while ((p = strstr(p, chiave)) != 0) {
        char *q = p + n;

        if ((p == buf || p[-1] == '\n') && (*q == ' ' || *q == '\t' || *q == '=')) {
            while (*q == ' ' || *q == '\t') q++;
            if (*q != '=') { p = q; continue; }
            for (q++; *q == ' ' || *q == '\t'; q++) ;
            return q;
        }
        p = q;
    }
    return 0;
}

static void sfondo_leggi_cfg(void)
{
    char buf[1024], *p, *e, dir[160], cfg[160];
    int  fd, n;

    profilo_cfg(dir, cfg, sizeof(cfg), 0);
    fd = open(cfg, O_RDONLY, 0);

    if (fd < 0) return;
    n = (int)read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0) return;
    buf[n] = '\0';
    if ((p = strstr(buf, "disposizione")) && (p = strchr(p, '='))) {
        int k;
        for (p++; *p == ' ' || *p == '\t'; p++) ;
        for (k = 0; k < 4; k++)
            if (!strncmp(p, DISPOSIZIONI[k], strlen(DISPOSIZIONI[k])))
                g_sfondo_modo = k;
    }
    /* suono_avvio = no  spegne l'intro: e' l'unico modo, per ora, e sta nel
     * profilo di chi e' entrato. Qualunque altra cosa la lascia accesa. */
    if ((p = strstr(buf, "suono_avvio")) && (p = strchr(p, '='))) {
        for (p++; *p == ' ' || *p == '\t'; p++) ;
        g_suono_avvio = !(p[0] == 'n' && p[1] == 'o');
    }
    if ((p = strstr(buf, "orologio")) && (p = strchr(p, '='))) {
        for (p++; *p == ' ' || *p == '\t'; p++) ;
        g_vedi_orologio = !(p[0] == 'n' && p[1] == 'o');
    }
    if ((p = strstr(buf, "icona_volume")) && (p = strchr(p, '='))) {
        for (p++; *p == ' ' || *p == '\t'; p++) ;
        g_vedi_volume = !(p[0] == 'n' && p[1] == 'o');
    }
    /* the screen saver (voce 116): missing = none, 10 minutes, "EX-OS" */
    if ((p = cfg_valore(buf, "salvaschermo")) != 0) {
        int k;
        for (k = 0; k < 3; k++)
            if (!strncmp(p, SS_TIPI[k], strlen(SS_TIPI[k]))) g_ss_tipo = k;
    }
    if ((p = cfg_valore(buf, "salvaschermo_minuti")) != 0 && *p >= '1' && *p <= '9')
        g_ss_minuti = (unsigned int)atoi(p);
    if ((p = cfg_valore(buf, "salvaschermo_scritta")) != 0) {
        size_t k = 0;
        while (p[k] && p[k] != '\n' && p[k] != '\r' && k + 1 < sizeof(g_ss_testo)) {
            g_ss_testo[k] = p[k];
            k++;
        }
        g_ss_testo[k] = '\0';
        if (k == 0) strcpy(g_ss_testo, "EX-OS");
    }
    /* (0.035) missing = automatic */
    if ((p = cfg_valore(buf, "puntatore")) != 0) {
        int v = atoi(p);
        g_punt_misura = (v == 32 || v == 48) ? v : 0;
    }
    /* missing (a pm.cfg written before 0.028) = on, as on a fresh install */
    if ((p = strstr(buf, "icone_menu")) && (p = strchr(p, '='))) {
        for (p++; *p == ' ' || *p == '\t'; p++) ;
        g_vedi_icone = !(p[0] == 'n' && p[1] == 'o');
    }
    p = strstr(buf, "sfondo");
    if (!p || !(p = strchr(p, '='))) return;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    e = p;
    while (*e && *e != '\n' && *e != '\r') e++;
    while (e > p && e[-1] == ' ') e--;
    if (e == p || (size_t)(e - p) >= sizeof(g_sfondo_buf)) return;
    memcpy(g_sfondo_buf, p, (size_t)(e - p));
    g_sfondo_buf[e - p] = '\0';
    g_sfondo = g_sfondo_buf;
}

static int sfondo_salva(void)
{
    char t[720], dir[160], cfg[160];
    int  fd, n;
    struct stat st;

    profilo_cfg(dir, cfg, sizeof(cfg), 1);
    if (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode)) return 0;
    fd = open(cfg, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return 0;
    n = snprintf(t, sizeof(t), "# pm: la scrivania. Lo riscrive Impostazioni.\n"
                               "sfondo = %s\ndisposizione = %s\nsuono_avvio = %s\n"
                               "orologio = %s\nicona_volume = %s\nicone_menu = %s\n"
                               "salvaschermo = %s\nsalvaschermo_minuti = %u\n"
                               "salvaschermo_scritta = %s\npuntatore = %s\n",
                 g_sfondo ? g_sfondo : "", DISPOSIZIONI[g_sfondo_modo],
                 g_suono_avvio ? "si" : "no", g_vedi_orologio ? "si" : "no",
                 g_vedi_volume ? "si" : "no", g_vedi_icone ? "si" : "no",
                 SS_TIPI[g_ss_tipo], g_ss_minuti, g_ss_testo,
                 g_punt_misura == 48 ? "48" : g_punt_misura == 32 ? "32" : "auto");
    if (write(fd, t, (unsigned int)n) != n) { close(fd); return 0; }
    close(fd);
    return 1;
}

static void sfondo_etichetta(void)
{
    char t[200];

    if (!g_impost_sfondo) return;
    snprintf(t, sizeof(t), "Sfondo (%s): %s", DISPOSIZIONI[g_sfondo_modo],
             g_sfondo ? g_sfondo : "(nessuno)");
    ex_set_text(g_impost_sfondo, t);
    ex_default_proc(g_impost, EXM_PAINT, 0, 0);
}

static void sfondo_applica(const char *nuovo)
{
    const char *prima = g_sfondo;
    static char vecchio[160];

    if (prima) { strncpy(vecchio, prima, sizeof(vecchio) - 1); vecchio[sizeof(vecchio) - 1] = '\0'; }
    if (nuovo) {
        strncpy(g_sfondo_buf, nuovo, sizeof(g_sfondo_buf) - 1);
        g_sfondo_buf[sizeof(g_sfondo_buf) - 1] = '\0';
        g_sfondo = g_sfondo_buf;
    } else {
        g_sfondo = 0;
    }

    if (!scrivania_disegna()) {
        char m[240];
        snprintf(m, sizeof(m), "%s non si legge come immagine: resta lo "
                               "sfondo di prima.", nuovo);
        ex_dlg_avviso("Sfondo", m);
        if (prima) { strcpy(g_sfondo_buf, vecchio); g_sfondo = g_sfondo_buf; }
        else       g_sfondo = 0;
        scrivania_disegna();
    }
    ex_update(g_scr);
    sfondo_etichetta();

    if (!sfondo_salva()) {
        char dir[160], cfg[160], m[300];
        profilo_cfg(dir, cfg, sizeof(cfg), 0);
        snprintf(m, sizeof(m), "Lo sfondo vale adesso, ma non riesco a scrivere "
                 "%s (sistema in sola lettura?): al prossimo avvio torna quello "
                 "di prima.", cfg);
        ex_dlg_avviso("Sfondo", m);
    }
}

static void sfondo_scegli(void)
{
    char p[160];

    strncpy(p, g_sfondo ? g_sfondo : "/", sizeof(p) - 1);
    p[sizeof(p) - 1] = '\0';
    if (!ex_dlg_apri(p, sizeof(p))) return;
    sfondo_applica(p);
}

static void sfondo_niente(void) { sfondo_applica(0); }

/* Angolo, Centro, Allarga, Ripeti: the same image, laid out again. */
static void sfondo_modo(int modo)
{
    g_sfondo_modo = modo;
    scrivania_disegna();
    ex_update(g_scr);
    sfondo_etichetta();
    if (!sfondo_salva())
        ex_dlg_avviso("Sfondo", "La disposizione vale adesso, ma pm.cfg non si "
                      "scrive (sistema in sola lettura?).");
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
    ExMsg m;
    const char *sfondo = 0;
    char        sfondo_ass[512];
    int i;

    for (i = 1; i < argc; i++)
        if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) sfondo = argv[++i];

    /* (0.033) every program of the menu, of the desktop and of the file
     * types starts in the user's profile: pm's folder is theirs, also when
     * pm is started by hand from somewhere else */
    sfondo = assoluto(sfondo, sfondo_ass, sizeof(sfondo_ass));
    if (chdir(casa_utente()) != 0) log_seriale("pm: non entro nella cartella dell'utente");

    ex_screen_size(&g_sw, &g_sh);
    if (g_sw == 0) {
        printf("pm: il server a finestre non risponde, o lo schermo e' in testo\n");
        return 1;
    }

    /* ! SI CERCA IN DUE POSTI, E L'ORDINE CONTA. Su un sistema installato
     * l'albero sta in /exwin; avviando dal CD sta sotto /cdrom, perche' il
     * kernel monta il lettore come radice solo quando non c'e' il floppy.
     * Cercare solo il primo vorrebbe dire una scrivania senza applicazioni
     * ogni volta che si prova il CD — e il menu vuoto non dice perche'. */
    elenco_carica();

    /* La scrivania: una finestra come le altre, con lo stile che la tiene
     * sotto. E' il motivo per cui uno sfondo non e' un caso a parte. */
    {
        ExWindow scr = ex_create("window", "", EX_BACKGROUND,
                                 0, 0, (int)g_sw, (int)g_sh - BARRA_H,
                                 0, 0, scr_proc);
        if (!scr) {
            /* ! IL CONSIGLIO E' «exwin», NON IL DRIVER A MANO, e la
             * differenza non e' comodita': wserver.drv avviato cosi' nasce
             * sulla console della shell e le contende la tastiera. E' exwin
             * che lo fa ripartire su una console sua. Un messaggio che
             * suggerisce il comando sbagliato costa piu' di un messaggio che
             * non dice niente. */
            printf("pm: il server a finestre non risponde.\n");
            printf("    Avvialo con:  exwin\n");
            return 1;
        }
        g_scr = scr;
        g_sfondo = sfondo;
        if (!g_sfondo) sfondo_leggi_cfg();     /* -s wins over the saved one */
        ex_pointer_size(g_punt_misura);         /* (0.035) the user's, or automatic */
        desk_dir_trova();
        desk_controlla(1);
        ex_set_timer(scr, DESK_GIRO);

        if (!scrivania_disegna()) {
            char msg[160];
            snprintf(msg, sizeof(msg), "pm: %s: formato non riconosciuto",
                     g_sfondo ? g_sfondo : "?");
            log_seriale(msg);
        }
        ex_update(scr);
    }

    g_barra = ex_create("window", "", EX_TOPMOST,
                      0, (int)g_sh - BARRA_H, (int)g_sw, BARRA_H,
                      0, 0, barra_proc);
    if (!g_barra) return 1;
    ex_set_timer(g_barra, WIFI_GIRO_MS);       /* the WiFi icon asks wifid (@WIFI) */

    ex_create("button", "Avvio", EX_CHILD, 2, 2, 70, BARRA_H - 4,
            g_barra, ID_AVVIO, 0);

    /* From now on the server tells the taskbar which windows are open. */
    ex_track_windows(g_barra);
    g_barra_f = g_barra;
    /* =====================================================================
     * ! L'ANGOLO DESTRO E' DELL'OROLOGIO, e l'orologio e' un PROCESSO A
     * PARTE. Qui c'era la scritta «EX-OS», che non diceva niente che non si
     * sapesse gia'. La data e l'ora invece cambiano da sole, e devono farlo
     * qualunque cosa stia facendo il program manager: dentro di lui si
     * aggiornerebbero solo quando lui ha tempo.
     *
     * ! LO AVVIA LA SCRIVANIA PERCHE' E' ARREDAMENTO, non un'applicazione:
     * sta nella barra come il pulsante «Avvio», e nessuno dovrebbe doverlo
     * avviare a mano. Non passa dall'elenco delle applicazioni proprio per
     * questo — non e' una cosa che si sceglie.
     *
     * ! E SE NON PARTE RESTA LA SCRITTA. Un angolo vuoto non direbbe se
     * l'orologio manca o se e' l'ora a non funzionare; «EX-OS» al suo posto
     * dice che la barra e' quella di sempre e che l'orologio non c'e'.
     * ===================================================================== */
    {
        static const char *const dove[] = {
            "/exwin/bin/orologio",
            "/cdrom/exwin/bin/orologio"
        };
        int partito = 0, k;

        /* (spento dal pannello: l'angolo resta vuoto, e non e' un guasto) */
        if (!g_vedi_orologio) partito = 1;

        for (k = 0; k < 2 && !partito; k++) {
            char *av[2];

            av[0] = (char *)dove[k];
            av[1] = 0;
            if (spawn_ex(av[0], av, environ, 0, 0) >= 0) partito = 1;
        }

        if (!partito) {
            log_seriale("pm: l'orologio non parte, resta la scritta");
            ex_create("label", "EX-OS", EX_CHILD, (int)g_sw - 56, 6, 50, 16,
                    g_barra, 0, 0);
        }
    }

    ex_default_proc(g_barra, EXM_PAINT, 0, 0);

    printf("pm: scrivania attiva, %u applicazioni nel menu\n", g_am ? ex_appmenu_count(&g_am->menu) : 0u);

    /* A video mode on trial (svga.drv -prova): 30 seconds to keep it. */
    video_prova_chiedi();

    /* I volumi scelti l'ultima volta: il driver audio non li ricorda da un
     * avvio all'altro, li rimette `exvolume -applica` leggendo il file di chi
     * usa la macchina. Se non c'e' la scheda, o il file, non fa niente. */
    {
        static const char *const dove[] = { "/exwin/bin/exvolume", "/cdrom/exwin/bin/exvolume" };
        int k, partito = 0;

        for (k = 0; k < 2 && !partito; k++) {
            char *av[3];

            av[0] = (char *)dove[k];
            av[1] = (char *)"-applica";
            av[2] = 0;
            if (spawn_ex(av[0], av, environ, 0, 0) >= 0) partito = 1;
        }
    }

    /* L'intro. La suona un altro processo (exsuono_avvia_file), quindi la
     * scrivania non aspetta e non ne risente; se la scheda audio non c'e', o
     * il file, non succede niente. */
    if (g_suono_avvio) {
        static const char *const intro[] = {
            "/exwin/sound/intro_exos_benvenuto10s.wav",
            "/cdrom/exwin/sound/intro_exos_benvenuto10s.wav"
        };

        if (exsuono_avvia_file(intro[0]) <= 0) (void)exsuono_avvia_file(intro[1]);
    }

    /* =====================================================================
     * ! L'AVVIO AUTOMATICO PARTE QUANDO LA SCRIVANIA E' PRONTA, NON PRIMA.
     * Un programma grafico avviato mentre la barra e la scrivania non
     * esistono ancora chiederebbe una finestra a un server che non ha
     * nessuno sotto: nel migliore dei casi nasce dietro la scrivania, nel
     * peggiore non nasce e non si capisce perche'. Qui sopra c'e' gia'
     * tutto, e la riga dopo entra nel ciclo dei messaggi.
     *
     * ! E SE NON PARTE SI DICE. E' l'unico programma che nessuno ha chiesto
     * esplicitamente in quel momento: se fallisse in silenzio, chi lo ha
     * configurato penserebbe che la direttiva non sia stata nemmeno letta.
     * ===================================================================== */
    avvii_prepara();

    while (ex_get_message(&m)) ex_dispatch(&m);

    /* =========================================================================
     * ! QUI LA NOSTRA FINESTRA E' CHIUSA, MA IL SERVER STA ANCORA LAVORANDO.
     *
     * Il ciclo dei messaggi finisce appena arriva a NOI la chiusura, e il
     * server la manda a tutte le finestre insieme: quando usciamo di li' le
     * altre applicazioni possono avere ancora qualche decimo di secondo per
     * salvare, e la scheda video e' ancora in grafica. Riavviare adesso
     * sarebbe riavviare in mezzo al lavoro che si e' appena chiesto di fare.
     *
     * ! COSA SI ASPETTA E' UN FATTO, NON UN TEMPO. Il kernel sa chi tiene la
     * console della grafica, e il server la lascia — console_grafica(2) — solo
     * dopo aver rimesso il modo testo. La domanda «c'e' ancora una grafica?»
     * ha quindi una risposta esatta, e si aspetta quella. E' la stessa attesa
     * che fa `exwin --attendi`, per la stessa ragione.
     *
     * ! CON UN TETTO, PERO'. Un server bloccato non deve poter tenere in
     * ostaggio un riavvio gia' chiesto: dopo il tempo si va avanti lo stesso.
     * ======================================================================= */
    if (g_riavvia) {
        int giri;

        for (giri = 0; giri < 100 && console_grafica(0) >= 0; giri++)
            usleep(50000);

        /* ! E ADESSO LO SCHERMO E' GIA' TESTO, che e' l'altra meta' del
         * regalo: se il riavvio venisse rifiutato — capita a chi non e' root
         * da una sessione remota — si resta davanti a una console leggibile
         * invece che a uno schermo grafico senza piu' nessuno dentro.
         *
         * ! SINCRONIZZARE I DISCHI LO FA IL KERNEL: qui si chiede e basta. Se
         * reboot() rende, ha rifiutato. */
        log_seriale("pm: la scrivania e' uscita, riavvio la macchina");
        reboot(EXOS_RB_RESTART);
        log_seriale("pm: il kernel ha rifiutato il riavvio");
        printf("pm: il sistema non si riavvia da qui.\n");
        printf("    Lo puo' chiedere root, oppure chi sta a una console di\n");
        printf("    questa macchina: da una sessione remota no.\n");
        return 1;
    }
    return 0;
}
