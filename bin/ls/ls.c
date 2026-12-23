/* =============================================================================
 * bin/ls/ls.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Elenca il contenuto di una directory.
 *
 *   ls              la directory corrente
 *   ls /bin         una directory qualunque
 *   ls -mc /bin     a colonne
 *   ls -s /bin      solo nome e dimensione, senza interrogare i file
 *   ls -md -p /bin  dettagliato, una pagina per volta
 *
 * -----------------------------------------------------------------------------
 * ! DAL 16 SETTEMBRE 2026 `ls` NUDO DICE ANCHE QUANDO E CHE COSA
 *
 * Prima stampava due cose: il nome e la dimensione. La data c'era gia' — ma
 * solo con `-d`, `-md` o `-l`, cioe' solo per chi sapeva che esistevano; e il
 * tipo si deduceva dalla barra finale del nome, che e' una convenzione che
 * bisogna conoscere. Le due domande piu' comuni davanti a un elenco di file
 * sono «di quando e'?» e «e' una cartella?», e per tutt'e due la risposta era
 * a portata di un'opzione che nessuno batte.
 *
 * Adesso il modo senza opzioni e' quello dettagliato, con una colonna che dice
 * <DIR> o <FILE> a lettere, e il vecchio comportamento sta sotto `-s`.
 *
 * ! E COSTA UNA stat() PER VOCE, che prima il modo nudo non faceva. Su un
 * floppy si sente, ed e' esattamente per questo che `-s` esiste e non e' un
 * ripiego: e' il modo da usare quando si vuole solo sapere quali nomi ci sono,
 * su un disco lento o su una directory molto grande.
 *
 * ! LA DATA E' QUELLA DI MODIFICA, e non c'e' quella di creazione. Non e' una
 * scelta: la voce di directory che i tre filesystem consegnano al VFS ha UNA
 * coppia data/ora (vedi Stat in libc.h, st_date e st_time), e `struct stat`
 * infatti pone st_ctime e st_atime uguali a st_mtime, dichiarandolo. Mostrare
 * la stessa data sotto due intestazioni diverse sarebbe peggio che mostrarne
 * una sola.
 *
 * -----------------------------------------------------------------------------
 * ! `-d` QUI NON E' IL `-d` DI POSIX
 *
 * Su Unix `ls -d` significa «mostra la directory, non il suo contenuto».
 * Qui significa «mostra i dettagli»: dimensione, data e ora. E' la scelta
 * di questo progetto, e viene detta nell'aiuto perche' chi arriva da Unix
 * si aspetta l'altra cosa e non deve scoprirlo per tentativi.
 *
 * -----------------------------------------------------------------------------
 * ! COSA VUOL DIRE "NASCOSTO" QUI
 *
 * Senza `-a` si nascondono i nomi che cominciano con un punto — compresi
 * `.` e `..`, come fa `ls` ovunque. Prima di agosto 2026 questo comando li
 * mostrava sempre: e' un cambiamento di comportamento, ed e' voluto.
 *
 * ! SU UN CD `.` E `..` NON CI SONO NEMMENO CON `-a`, e non e' un difetto
 * di questo programma: il driver ISO 9660 non li consegna affatto (in ISO
 * non sono nemmeno chiamati cosi' — sono due record con nome 0x00 e 0x01,
 * e kernel/fs/iso9660.c li salta). Su FAT e ext2 ci sono e `-a` li mostra.
 *
 * NON si guarda il bit «nascosto» di FAT (0x02). Farlo vorrebbe dire una
 * statraw() per OGNI voce, anche quando si stampano solo i nomi, e su un
 * floppy quello si sente. Il bit c'e' e si VEDE con `-md`, dove il file
 * viene comunque interrogato; semplicemente non nasconde niente. Una
 * regola sola, valida su FAT, ext2 e ISO 9660 — che di quel bit non hanno
 * nemmeno l'equivalente — e' meglio di due regole diverse secondo il
 * filesystem e secondo l'opzione.
 * ============================================================================= */

#include "libc.h"

/* +0.001 a ogni modifica: `ls -version` la stampa. Vedi EX_VERSIONE in libc.h. */
EX_VERSIONE("ls", "0.007");

/* A size past what this libc's off_t says (32 bit, 2 GB): statraw has it in
 * 64 bits on every kernel (0.408, listabug K10). */
static unsigned long long misura(const char *percorso, const struct stat *st)
{
    Stat raw;

    if (sizeof(st->st_size) == 4 && (st->st_size < 0 || st->st_size == 0x7FFFFFFF) &&
        statraw(percorso, &raw) == 0) return raw.st_size;
    return (unsigned long long)st->st_size;
}

/* Il blocco per chiamata e' LISTDIR_MAX_BATCH e non un numero scelto qui:
 * il kernel non ne consegna di piu' comunque, e chiederne 32 per poi
 * fermarsi appena ne tornano meno di 32 vorrebbe dire fermarsi alla prima
 * pagina. Con i nomi lunghi ogni voce pesa 264 byte, quindi il blocco e'
 * anche cio' che decide quanto stack usa questo programma. */
#define BLOCCO LISTDIR_MAX_BATCH

/* =============================================================================
 * ! LA CONSOLE E' 80x25, MA UN TERMINALE NO — E DAL 18 AGOSTO 2026 SI CHIEDE.
 *
 * Qui c'erano due #define, con accanto scritto che «non c'e' una syscall per
 * chiederlo». Adesso c'e', e serve davvero: dentro uno pseudo-terminale — una
 * finestra che si ridimensiona, una sessione SSH o telnet — la misura la sa il
 * pty. Chi non gliela chiede impagina per 80 colonne dentro una finestra larga
 * 120: le colonne restano strette a sinistra e mezzo schermo resta vuoto.
 *
 * ! E SI RILEGGE A OGNI AVVIO, non una volta per sempre: fra un `ls` e il
 * successivo la finestra puo' essere cambiata di misura.
 *
 * ! FUORI DA UN pty RESTA 80x25, e non e' un ripiego: la console vera di EX-OS
 * e' quella, e PTY_CTL_LEGGI_MISURA rende -ENOTTY proprio per dire «non sono
 * un pty». Un valore inventato sarebbe peggio del valore noto.
 * ============================================================================= */
static int g_col_schermo = 80;
static int g_righe_schermo = 25;

#define COLONNE_SCHERMO  g_col_schermo
#define RIGHE_SCHERMO    g_righe_schermo

static void misura_del_terminale(void)
{
    int m = pty_ctl(0, PTY_CTL_LEGGI_MISURA, 0);

    if (m < 0) return;                  /* non e' un pty: la console e' 80x25 */

    /* ! UNA MISURA ASSURDA SI IGNORA. Un terminale di due colonne non e' un
     * terminale, ed e' il genere di numero che arriva da un client che non lo
     * sa davvero: dividere per un valore cosi' darebbe una riga per voce e
     * nessuna colonna. */
    if ((m & 0xFFFF) >= 20)  g_col_schermo   = m & 0xFFFF;
    if ((m >> 16)   >= 4)    g_righe_schermo = (int)((unsigned)m >> 16);
}

/* Modi di visualizzazione. Si escludono a vicenda: vince l'ultimo
 * indicato, che e' il comportamento che ci si aspetta quando si ripete
 * un'opzione per correggersi. */
#define MODO_SEMPLICE   0   /* -s: nome e dimensione, senza stat() */
#define MODO_COLONNE    1   /* -mc */
#define MODO_DETTAGLI   2   /* -d, ed e' anche il modo senza opzioni */
#define MODO_DIR        3   /* -md */
#define MODO_LUNGO      4   /* -l  */

/* Attributi in convenzione FAT (vedi Stat in libc.h: valgono su tutti i
 * filesystem, perche' sono quelli che i programmi gia' interpretano). */
#define ATTR_SOLA_LETT  0x01
#define ATTR_NASCOSTO   0x02
#define ATTR_SISTEMA    0x04
#define ATTR_ETICHETTA  0x08
#define ATTR_DIRECTORY  0x10
#define ATTR_ARCHIVIO   0x20

/* ! IL MODO DI PARTENZA E' DETTAGLI, non semplice: vedi in testa al file. */
static int g_modo       = MODO_DETTAGLI;
static int g_tutti      = 0;    /* -a */
static int g_pagine     = 0;    /* -p */
static int g_righe      = 0;    /* righe stampate da inizio pagina */
static int g_interrotto = 0;    /* l'utente ha chiesto di smettere */

/* =============================================================================
 * Aiuto
 * ============================================================================= */
static void aiuto(void)
{
    printf("uso: ls [opzioni] [percorso]\n\n");
    printf("Elenca il contenuto di una directory. Senza percorso, quella corrente.\n\n");
    printf("Modi di visualizzazione (l'ultimo indicato vince):\n");
    printf("  (nessuno) data e ora, <DIR> o <FILE>, dimensione e nome\n");
    printf("  -d      lo stesso: c'e' per chi lo ha nelle dita\n");
    printf("  -s      solo nome e dimensione, senza interrogare i file:\n");
    printf("          il piu' svelto su un floppy o su una directory grande\n");
    printf("  -mc     a colonne: solo i nomi, il piu' compatto\n");
    printf("  -l      permessi, proprietario, gruppo, misura e data\n");
    printf("  -md     come il modo normale, piu' gli attributi\n\n");
    printf("Altre opzioni:\n");
    printf("  -a      mostra anche i nomi che cominciano con un punto\n");
    printf("          (su un CD `.` e `..` non ci sono comunque: ISO 9660\n");
    printf("           non li consegna)\n");
    printf("  -p      una pagina per volta (Invio avanza, q smette)\n");
    printf("  -h      questo aiuto (anche -help e --help)\n\n");
    printf("Attributi mostrati da -md:\n");
    printf("  D directory   A archivio   S sistema   N nascosto   R sola lettura\n\n");
    printf("ATTENZIONE: -d QUI SIGNIFICA \"DETTAGLI\", non quello che significa\n");
    printf("su Unix (dove `ls -d` mostra la directory invece del contenuto).\n\n");
    printf("La data e' quella di MODIFICA. Quella di creazione non c'e': la\n");
    printf("voce di directory, su FAT come su ext2 e su ISO 9660, ne tiene una\n");
    printf("sola.\n\n");
    printf("Il bit \"nascosto\" di FAT si VEDE con -md ma non nasconde niente:\n");
    printf("a nascondere e' il punto iniziale, che e' la convenzione di tutti\n");
    printf("i filesystem che EX-OS monta.\n\n");
    printf("Esempi:\n");
    printf("  ls -mc /bin        i nomi di /bin, a colonne\n");
    printf("  ls -md -p /        tutto su /, dettagliato, una pagina per volta\n");
    printf("  ls -a              la directory corrente, nascosti compresi\n");
    printf("  ls -s /bin         solo i nomi e le misure, svelto\n");
}

/* =============================================================================
 * Impaginazione
 *
 * ! SI LEGGE UNA RIGA, NON UN TASTO. Leggere un singolo tasto vorrebbe
 * dire parlare al servizio 'kbd' in modalita' raw — come fa /bin/gfedit —
 * e quella strada porta con se' l'obbligo di rimettere a posto la console
 * anche quando il programma muore male. Per una pausa fra due pagine non
 * vale il prezzo: Invio va benissimo.
 *
 * ! LA PAUSA STA PRIMA DELLA RIGA, NON DOPO, e la differenza si vede
 * sull'ultima pagina. Contando le righe stampate ci si ferma appena il
 * conto arriva a schermo pieno — anche quando quella era l'ultima voce, e
 * allora si chiede «Invio per continuare» per continuare con niente.
 * Chiedendo invece PRIMA di stampare la riga successiva, la domanda si fa
 * solo se una riga successiva c'e' davvero.
 * ============================================================================= */
static void prima_di_stampare(void)
{
    char r[16];
    int  n;

    if (!g_pagine || g_interrotto) return;

    if (g_righe < RIGHE_SCHERMO - 2) { g_righe++; return; }

    printf("-- Invio per continuare, q per smettere --");
    n = (int)read(0, r, sizeof(r) - 1);
    if (n < 0) n = 0;
    r[n] = '\0';
    if (r[0] == 'q' || r[0] == 'Q') g_interrotto = 1;

    g_righe = 1;
}

/* =============================================================================
 * Percorsi e dati del file
 * ============================================================================= */
static void componi(char *dst, unsigned int max, const char *dir, const char *nome)
{
    unsigned int i = 0, j;

    for (j = 0; dir[j] && i + 1 < max; j++) dst[i++] = dir[j];
    /* Una barra sola: se la directory e' "/" ce l'ha gia'. */
    if (i > 0 && dst[i - 1] != '/' && i + 1 < max) dst[i++] = '/';
    for (j = 0; nome[j] && i + 1 < max; j++) dst[i++] = nome[j];
    dst[i] = '\0';
}

/* Scrive "AAAA-MM-GG  HH:MM" in `buf`, oppure dei trattini se la data non
 * c'e'. Un filesystem che non tiene le date darebbe 1970-01-01 00:00, che
 * sembra una data vera e non lo e'. */
static void data_ora(char *buf, unsigned int max, time_t t)
{
    struct tm *tm;

    if (t != 0) {
        tm = localtime(&t);
        if (tm != NULL && strftime(buf, max, "%Y-%m-%d  %H:%M", tm) != 0) return;
    }
    strncpy(buf, "----------  --:--", max - 1);
    buf[max - 1] = '\0';
}

/* =============================================================================
 * ! <DIR> E <FILE> A LETTERE, E NON UNA BARRA IN FONDO AL NOME
 *
 * La barra finale — `bin/` — e' la convenzione di Unix, sta ancora nel modo a
 * colonne e la' e' giusta: quando i nomi sono impilati fitti, un carattere e'
 * tutto lo spazio che c'e'. In un elenco a colonne larghe no: la barra e'
 * l'ultimo carattere di una riga che finisce dove finisce il nome, cioe' in un
 * punto diverso a ogni riga, e per vederla bisogna gia' sapere che c'e'. Una
 * colonna che dice <DIR> sta sempre nello stesso posto e si legge senza sapere
 * niente.
 *
 * ! LA LARGHEZZA E' 6 PERCHE' <FILE> NE OCCUPA 6. Allineata a sinistra, cosi'
 * la parentesi acuta apre tutte le righe alla stessa colonna.
 * ============================================================================= */
static const char *tipo_voce(int e_dir)
{
    return e_dir ? "<DIR>" : "<FILE>";
}

static void attributi(char *buf, unsigned short attr)
{
    buf[0] = (attr & ATTR_DIRECTORY) ? 'D' : '-';
    buf[1] = (attr & ATTR_ARCHIVIO)  ? 'A' : '-';
    buf[2] = (attr & ATTR_SISTEMA)   ? 'S' : '-';
    buf[3] = (attr & ATTR_NASCOSTO)  ? 'N' : '-';
    buf[4] = (attr & ATTR_SOLA_LETT) ? 'R' : '-';
    buf[5] = '\0';
}

/* Vero se la voce va mostrata. */
static int visibile(const DirEntry *e)
{
    if (g_tutti) return 1;
    return e->name[0] != '.';
}

/* =============================================================================
 * Le forme di stampa
 * ============================================================================= */
static void stampa_semplice(const DirEntry *e)
{
    prima_di_stampare();
    if (g_interrotto) return;

    if (e->is_dir) printf("%s/\n", e->name);
    else           printf("%-12s %u\n", e->name, e->size);
}

/* =============================================================================
 * -l — permessi, proprietario, gruppo, misura, data
 *
 * ! I PERMESSI NON VENGONO DA `struct stat`, e non e' un giro piu' lungo:
 * `st_uid` e `st_gid` li' valgono sempre zero e lo dichiarano — era vero prima
 * che esistesse /bin/login. La verita' la porta statperm(), che e' una
 * chiamata a parte apposta per non allargare una struttura che usano tutti.
 *
 * ! E «NESSUN PROPRIETARIO» NON E' «NESSUN PERMESSO». Su FAT e su ISO 9660 i
 * proprietari non esistono, e il VFS lo dice con `modo == 0`. Stampare
 * `----------` sarebbe falso al contrario: quei volumi sono aperti a chiunque.
 * Si scrive un `?` al posto dei permessi e `-` al posto dei nomi, cosi' chi
 * guarda vede subito che la domanda non si applica a quel disco.
 * ============================================================================= */
/* the type letter as Linux's ls: a socket (gpm's /dev/gpmctl), a fifo, a
 * device were all '-' up to ls 0.005 */
static char tipo_di(unsigned int m, int e_dir)
{
    switch (m & 0170000u) {
    case 0140000u: return 's';
    case 0010000u: return 'p';
    case 0020000u: return 'c';
    case 0060000u: return 'b';
    case 0120000u: return 'l';
    case 0040000u: return 'd';
    default:       return e_dir ? 'd' : '-';
    }
}

static void permessi(char *out, unsigned short modo, char tipo)
{
    static const char R[] = "rwxrwxrwx";
    int i;

    out[0] = tipo;
    for (i = 0; i < 9; i++)
        out[i + 1] = (modo & (1u << (8 - i))) ? R[i] : '-';
    /* the sticky bit as Linux writes it: t over x, T without x (/tmp is
     * drwxrwxrwt; up to ls 0.003 it looked like an ordinary 0777) */
    if (modo & 01000u) out[9] = (modo & 1u) ? 't' : 'T';
    out[10] = '\0';
}

/* Il nome dell'utente, o il numero se non si sa tradurre. */
static void chi(char *out, unsigned int max, unsigned int id)
{
    if (nome_utente(id, out, max)) return;

    /* Nessun elenco utenti: e' il caso normale da floppy e da CD. Il numero
     * non e' un ripiego povero — e' il dato vero, senza il nome. */
    sprintf(out, "%u", id);
}

static void stampa_lungo(const char *dir, const DirEntry *e)
{
    char        percorso[320];
    char        quando[24];
    char        perm[12];
    char        ut[24], gr[24];
    struct stat st;
    StatPerm    sp;

    prima_di_stampare();
    if (g_interrotto) return;

    componi(percorso, sizeof(percorso), dir, e->name);

    /* (0.005, kernel 0.382) a symbolic link: its own date and size (the
     * target's length), "lrwxrwxrwx" and "nome -> bersaglio", as Unix */
    if (e->tipo == 0x87u) {
        char    dest[320];
        ssize_t l;

        if (lstat(percorso, &st) != 0) { memset(&st, 0, sizeof(st)); st.st_size = (off_t)e->size; }
        data_ora(quando, sizeof(quando), st.st_mtime);
        l = readlink(percorso, dest, sizeof(dest) - 1);
        dest[l > 0 ? l : 0] = '\0';
        chi(ut, sizeof(ut), (unsigned int)st.st_uid);
        chi(gr, sizeof(gr), (unsigned int)st.st_gid);
        printf("lrwxrwxrwx %-8s %-8s %10ld  %s  %s -> %s\n", ut, gr, (long)st.st_size, quando,
               e->name, dest);
        return;
    }

    if (stat(percorso, &st) != 0) {
        memset(&st, 0, sizeof(st));
        st.st_size = (off_t)e->size;
    }
    data_ora(quando, sizeof(quando), st.st_mtime);

    if (statperm(percorso, &sp) != 0) { sp.modo = 0; sp.uid = 0; sp.gid = 0; }

    if (sp.modo == 0) {
        /* Il volume non ha proprietari: si dice, non si inventa. */
        perm[0] = tipo_di((unsigned int)st.st_mode, e->is_dir);
        memset(perm + 1, '?', 9);
        perm[10] = '\0';
        strcpy(ut, "-");
        strcpy(gr, "-");
    } else {
        permessi(perm, sp.modo, tipo_di((unsigned int)st.st_mode, e->is_dir));
        chi(ut, sizeof(ut), sp.uid);
        chi(gr, sizeof(gr), sp.gid);
    }

    printf("%s %-8s %-8s ", perm, ut, gr);
    /* ! QUI IL TIPO C'E' GIA', ed e' la prima lettera dei permessi: `d` o `-`,
     * come su Unix. Aggiungere una colonna <DIR> vorrebbe dire dire la stessa
     * cosa due volte nella stessa riga, e questa e' la riga piu' larga di
     * tutte. Resta il trattino al posto della dimensione, per la ragione
     * scritta in stampa_dettagli. */
    if (e->is_dir) printf("%10s  %s  %s\n", "-", quando, e->name);
    else           printf("%10llu  %s  %s\n", misura(percorso, &st), quando, e->name);
}

static void stampa_dettagli(const char *dir, const DirEntry *e, int con_attributi)
{
    char        percorso[320];
    char        quando[24];
    char        attr[8];
    struct stat st;
    Stat        raw;

    prima_di_stampare();
    if (g_interrotto) return;

    componi(percorso, sizeof(percorso), dir, e->name);

    /* ! SE stat() FALLISCE SI STAMPA LO STESSO. La voce esiste — ce l'ha
     * appena data la directory — e farla sparire perche' non se ne
     * conoscono i dettagli sarebbe il modo peggiore di reagire: chi guarda
     * penserebbe che il file non c'e'. Si stampano i trattini. */
    if (stat(percorso, &st) != 0) {
        memset(&st, 0, sizeof(st));
        st.st_size = (off_t)e->size;
    }
    data_ora(quando, sizeof(quando), st.st_mtime);

    if (con_attributi) {
        unsigned short a = e->is_dir ? ATTR_DIRECTORY : 0;

        if (statraw(percorso, &raw) == 0) a = raw.st_attr;
        attributi(attr, a);
        printf("%s  %s  ", quando, attr);
    } else {
        printf("%s  ", quando);
    }

    printf("%-6s  ", tipo_voce(e->is_dir));

    /* ! UNA DIRECTORY NON HA UNA DIMENSIONE DA MOSTRARE, e adesso che la
     * colonna accanto dice <DIR> non c'e' nemmeno piu' bisogno di scriverlo
     * due volte. Il numero che i filesystem tengono li' e' la misura della
     * voce di directory sul disco — zero su FAT — e non e' quello che
     * chiederebbe chi guarda, che vuole sapere quanto pesa il contenuto. Un
     * trattino dice «la domanda non si applica»; uno zero direbbe il falso. */
    if (e->is_dir) printf("%10s  %s\n", "-", e->name);
    else           printf("%10llu  %s\n", misura(percorso, &st), e->name);
}

/* =============================================================================
 * Percorso della directory
 *
 * ! SERVE DAVVERO PERCORRERLA DUE VOLTE, e solo per il modo a colonne: la
 * larghezza delle colonne dipende dal nome piu' lungo, che si conosce solo
 * dopo averli visti tutti. L'alternativa sarebbe tenere tutti i nomi in
 * memoria — con nomi da 255 byte e una directory grande sono centinaia di
 * kilobyte — oppure indovinare una larghezza fissa e sbagliarla.
 *
 * Nelle altre modalita' la prima passata si salta.
 * ============================================================================= */
typedef struct {
    unsigned int voci;
    unsigned int file;
    unsigned int dir;
    unsigned int byte;      /* somma delle dimensioni dei file */
    unsigned int max_nome;
} Riepilogo;

static int percorri(const char *dir, Riepilogo *r, int solo_conta, int larghezza)
{
    DirEntry voci[BLOCCO];
    int      inizio = 0, n, i;
    int      in_riga = 0;

    for (;;) {
        n = listdir_from(dir, voci, BLOCCO, inizio);
        if (n < 0) return -1;
        if (n == 0) break;

        for (i = 0; i < n && !g_interrotto; i++) {
            unsigned int len;

            if (!visibile(&voci[i])) continue;

            r->voci++;
            if (voci[i].is_dir) r->dir++;
            else { r->file++; r->byte += voci[i].size; }

            len = (unsigned int)strlen(voci[i].name) + (voci[i].is_dir ? 1u : 0u);
            if (len > r->max_nome) r->max_nome = len;

            if (solo_conta) continue;

            switch (g_modo) {
            case MODO_COLONNE: {
                char nome[300];

                strncpy(nome, voci[i].name, sizeof(nome) - 2);
                nome[sizeof(nome) - 2] = '\0';
                if (voci[i].is_dir) strcat(nome, "/");

                if (in_riga == 0) {
                    prima_di_stampare();
                    if (g_interrotto) break;
                }
                printf("%-*s", larghezza, nome);
                in_riga++;
                if ((in_riga + 1) * larghezza > COLONNE_SCHERMO) {
                    printf("\n");
                    in_riga = 0;
                }
                break;
            }
            case MODO_DETTAGLI: stampa_dettagli(dir, &voci[i], 0); break;
            case MODO_DIR:      stampa_dettagli(dir, &voci[i], 1); break;
            case MODO_LUNGO:    stampa_lungo(dir, &voci[i]);       break;
            default:            stampa_semplice(&voci[i]);         break;
            }
        }

        inizio += n;
        if (n < BLOCCO) break;      /* ultima pagina */
        if (g_interrotto) break;
    }

    if (!solo_conta && g_modo == MODO_COLONNE && in_riga > 0) printf("\n");
    return 0;
}

/* =============================================================================
 * main
 * ============================================================================= */
static int elenca(const char *bersaglio, int titolo);

int main(int argc, char **argv)
{
    char        cwd[256];
    int         i, operandi = 0, guasti = 0, primo = 1;

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];

        if (a[0] != '-' || a[1] == '\0') { operandi++; continue; }

        if (strcmp(a, "-h") == 0 || strcmp(a, "-help") == 0 ||
            strcmp(a, "--help") == 0 || strcmp(a, "-?") == 0) {
            aiuto();
            return 0;
        }
        if (strcmp(a, "-a")  == 0) { g_tutti  = 1;            continue; }
        if (strcmp(a, "-p")  == 0) { g_pagine = 1;            continue; }
        if (strcmp(a, "-s")  == 0) { g_modo = MODO_SEMPLICE;  continue; }
        if (strcmp(a, "-mc") == 0) { g_modo = MODO_COLONNE;   continue; }
        if (strcmp(a, "-md") == 0) { g_modo = MODO_DIR;       continue; }
        if (strcmp(a, "-d")  == 0) { g_modo = MODO_DETTAGLI;  continue; }
        if (strcmp(a, "-l")  == 0) { g_modo = MODO_LUNGO;     continue; }

        /* ! SI RIFIUTA UN'OPZIONE SCONOSCIUTA invece di ignorarla: ignorata
         * in silenzio stamperebbe qualcosa di plausibile e farebbe credere
         * che l'opzione esista. E' cosi' che `-l` si e' fatto notare finche'
         * non c'era. */
        printf("ls: opzione sconosciuta '%s'\n", a);
        printf("    `ls -h` le elenca tutte.\n");
        return 1;
    }

    misura_del_terminale();

    /* ! L'INTESTAZIONE ADESSO C'E' ANCHE SENZA `-md`, perche' senza `-md` e'
     * il modo normale — cioe' quello che vede chi batte `ls` e basta. Le
     * colonne sono quattro e una di loro e' una data: senza una riga che le
     * nomina, «2026-09-16  17:52» e' due numeri che si devono indovinare.
     * Una volta sola, anche con piu' nomi. */
    if (g_modo == MODO_DIR) {
        printf("data        ora    attr   tipo    dimensione  nome\n");
        if (g_pagine) g_righe++;    /* l'intestazione occupa una riga */
    } else if (g_modo == MODO_DETTAGLI) {
        printf("data        ora    tipo    dimensione  nome\n");
        if (g_pagine) g_righe++;
    }

    if (operandi == 0) {
        if (!getcwd(cwd, sizeof(cwd))) { cwd[0] = '/'; cwd[1] = '\0'; }
        return elenca(cwd, 0) != 0;
    }

    /* ! TUTTI I NOMI, NON SOLO IL PRIMO. Fino alla 0.002 `ls` teneva il
     * primo e scartava gli altri senza dirlo: `ls -l /exos/lib/libavcodec*`
     * sul portatile (4/11/2026) mostrava un file su tre, e sembrava che gli
     * altri due mancassero. La shell espandeva bene; era ls a buttarli. */
    for (i = 1; i < argc; i++) {
        const char *a = argv[i];

        if (a[0] == '-' && a[1] != '\0') continue;
        if (g_interrotto) break;
        if (elenca(a, operandi > 1 ? (primo ? 1 : 2) : 0) != 0) guasti++;
        primo = 0;
    }
    return guasti != 0;
}

/* Un nome solo. `titolo`: 0 nessuno, 1 il nome di una directory prima del
 * suo contenuto, 2 lo stesso preceduto da una riga vuota (dal secondo nome
 * in poi). I file non hanno titolo: sono gia' una riga col loro nome. */
static int elenca(const char *bersaglio, int titolo)
{
    Riepilogo   r;
    int         larghezza = 0;
    struct stat sd;

    memset(&r, 0, sizeof(r));
    if (titolo && stat(bersaglio, &sd) == 0 && S_ISDIR(sd.st_mode))
        printf("%s%s:\n", titolo == 2 ? "\n" : "", bersaglio);

    /* Prima passata: serve solo alle colonne. Vedi il commento sopra. */
    /* Se fallisce e' un file, o non c'e': lo dice la passata vera qui sotto. */
    if (g_modo == MODO_COLONNE && percorri(bersaglio, &r, 1, 0) == 0) {
        larghezza = (int)r.max_nome + 2;
        if (larghezza > COLONNE_SCHERMO) larghezza = COLONNE_SCHERMO;
        memset(&r, 0, sizeof(r));
    }

    if (percorri(bersaglio, &r, 0, larghezza) != 0) {
        /* ! UN FILE NON E' UNA DIRECTORY, E NON E' UN ERRORE. listdir()
         * fallisce su qualunque percorso che non sia una directory, e
         * fino ad agosto 2026 `ls nome.txt` rispondeva «impossibile
         * leggere» — cioe' diceva che il file non si poteva leggere
         * mentre il file c'era benissimo. Ci sono cascato io stesso
         * verificando l'assemblatore nativo: `ls -d /prova.o` diceva di
         * no su un oggetto appena creato, e per un momento ho creduto che
         * fosse `as` a non aver scritto niente. */
        struct stat st;

        if (stat(bersaglio, &st) == 0 && !S_ISDIR(st.st_mode)) {
            DirEntry uno;
            const char *nome = bersaglio, *p;

            for (p = bersaglio; *p; p++) if (*p == '/') nome = p + 1;

            memset(&uno, 0, sizeof(uno));
            strncpy(uno.name, nome, sizeof(uno.name) - 1);
            uno.size   = (unsigned int)st.st_size;
            uno.is_dir = 0;

            /* Il percorso della DIRECTORY che lo contiene: serve a
             * stampa_dettagli per ricomporlo. */
            {
                char dir[320];
                unsigned int k = (unsigned int)(nome - bersaglio);

                if (k == 0) { dir[0] = '.'; dir[1] = '\0'; }
                else {
                    if (k > sizeof(dir) - 1) k = sizeof(dir) - 1;
                    memcpy(dir, bersaglio, k);
                    /* la barra finale la rimette componi() */
                    while (k > 1 && dir[k-1] == '/') k--;
                    dir[k] = '\0';
                }

                /* L'intestazione l'ha gia' stampata main(): rifarla qui
                 * la mostrerebbe due volte. */
                switch (g_modo) {
                case MODO_COLONNE:  printf("%s\n", uno.name);              break;
                case MODO_DETTAGLI: stampa_dettagli(dir, &uno, 0);         break;
                case MODO_DIR:      stampa_dettagli(dir, &uno, 1);         break;
                case MODO_LUNGO:    stampa_lungo(dir, &uno);               break;
                default:            stampa_semplice(&uno);                 break;
                }
            }
            return 0;
        }

        /* (0.004) the reason: since kernel 0.355 a folder that exists can be
         * closed to whoever asks (/root 0700), and "impossibile leggere"
         * sounded like a broken disk */
        if ((stat(bersaglio, &st) == 0 && S_ISDIR(st.st_mode)) || errno == EACCES)
            printf("ls: '%s': permesso negato\n", bersaglio);
        else
            printf("ls: impossibile leggere '%s'\n", bersaglio);
        return 1;
    }

    if (g_interrotto) return 0;

    if (r.voci == 0) {
        /* Due situazioni diverse, e vanno distinte: una directory vuota e
         * una piena di soli nomi nascosti si somigliano troppo. */
        if (!g_tutti) printf("(vuota, o solo nomi nascosti: prova `ls -a`)\n");
        else          printf("(vuota)\n");
        return 0;
    }

    if (g_modo == MODO_DETTAGLI || g_modo == MODO_DIR ||
        g_modo == MODO_LUNGO)
        printf("\n%u file, %u byte    %u directory\n", r.file, r.byte, r.dir);

    return 0;
}
