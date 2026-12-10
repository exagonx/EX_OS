/* =============================================================================
 * bin/textline/textline.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Text Line — editor di testo lineare per EX-OS (/bin/textline)
 *
 * Modello edlin di MS-DOS: non c'è un cursore che si muove sullo schermo,
 * si opera per NUMERO DI RIGA. È la scelta giusta per questo sistema —
 * il TTY consegna testo una riga alla volta (vedi drivers/kbd/kbd.c) e
 * non esiste ancora una modalità raw, quindi un editor a schermo pieno
 * non avrebbe modo di leggere i tasti mentre vengono premuti.
 *
 * USO
 *   textline <file>              apre il file per l'editing
 *   textline <file> -v           visualizza il contenuto ed esce
 *   textline <file> -vp          visualizza a pagine ed esce
 *   textline <file> -c:<file2>   copia <file> in <file2> ed esce
 *
 * BACKSLASH COMMANDS (0.002, 16 October 2026) - a line that starts with `\`
 * is a command, while writing (`n`) and at the `*` prompt alike. ESC cannot
 * be typed over telnet, so `\end` is the way out of writing:
 *   \end                    leave writing, back to the prompt
 *   \copycols L-C1-C2       copy columns C1..C2 of line L (from 1, inclusive)
 *   \copyline A[-B]         copy lines A..B (A alone: that line)
 *   \paste                  insert what was copied as new lines at the
 *                           writing point, which moves to the last of them
 *   \deleteline A[-B]       delete lines A..B (A alone: that line)
 *   \jump N                 writing continues after line N (0: at the top)
 *   \\text                  a line that really starts with one backslash
 *
 * COMANDI DELL'EDITOR — vedi cmd_help()
 *
 * ---------------------------------------------------------------------------
 * SCELTE DI IMPLEMENTAZIONE, e perché
 *
 * 1. Lines in allocated memory (0.003). Until 0.002 they were a static
 *    array of 512 x 128 because the libc's free() did nothing then, and
 *    an editor changes lines many times. The libc has had a real free()
 *    for a long time, and the fixed array cut every file past line 512:
 *    now each line is malloc'd at its length and freed when it changes.
 *
 * 2. Lettura con read() diretta, non con gets()/getchar().
 *    Il TTY è orientato alla riga: una read() restituisce l'intera riga
 *    digitata. Leggere un carattere per volta significherebbe una
 *    syscall per carattere e — prima della correzione di luglio 2026 —
 *    perdere il resto della riga.
 *
 * 3. ESC si rileva DENTRO la riga, non come tasto immediato.
 *    Il servizio kbd consegna la riga solo su Invio, quindi un ESC
 *    premuto viene recapitato come byte 0x1B insieme al resto. Qui si
 *    considera annullata qualunque riga che contenga un ESC. Un ESC che
 *    interrompe immediatamente richiederebbe una modalità raw nel
 *    protocollo IPC della tastiera, che non esiste ancora.
 * ---------------------------------------------------------------------------
 * ============================================================================= */

#include "libc.h"

/* =============================================================================
 * Identità del programma
 *
 * ▲ INCREMENTARE TL_VERSION DI 0.001 A OGNI MODIFICA ▲
 * Stessa regola e stesso formato della versione del kernel
 * (kernel/include/version.h): stringa con tre decimali, non un numero —
 * EX-OS non usa la virgola mobile.
 * ============================================================================= */
#define TL_NAME     "Text Line"
#define TL_VERSION  "0.003"

/* ! LA VERSIONE STA IN UN POSTO SOLO, ed e' TL_VERSION qui sopra:
 * `textline -version` la stampa dall'avvio della libc (vedi EX_VERSIONE in
 * libc.h) e il banner la stampa da dentro. Due letterali uguali
 * diventano due letterali diversi al primo incremento. */
EX_VERSIONE("textline", TL_VERSION);
#define TL_AUTHOR   "Graziano Falcone"
#define TL_EMAIL    "exagonx@hotmail.com"
#define TL_LICENSE  "GPL 2.0"

/* =============================================================================
 * The editing buffer (0.003): no fixed size
 *
 * It was 512 lines of 128 characters in the BSS, and a longer file was cut
 * without a word past line 512: `textline /boot/kernel.txt -v` stopped
 * there once kernel.txt grew to 527 lines (prova_telnet saw the last line
 * missing). Now an array of pointers grows with realloc and every line is
 * malloc'd at its own length: the limit is the memory.
 * ============================================================================= */
#define PAGE_LINES  20      /* righe per pagina in -vp e lp */
#define INBUF       256     /* buffer di lettura da tastiera */

#define KEY_ESC     0x1B

static char **g_text;                   /* g_count lines, room for g_cap */
static int    g_cap;
static int  g_count;                    /* righe usate */
static int  g_cur;                      /* riga corrente, 1-based (0 = nessuna) */
static char g_path[128];                /* file aperto */
static int  g_dirty;                    /* modifiche non salvate */

/* the backslash commands: the copy buffer, and where writing inserts (new
 * lines go after line g_ins; 0 = at the top) */
static char **g_clip;
static int    g_clip_cap;
static int  g_clip_n;
static int  g_ins;

/* =============================================================================
 * Utilità
 * ============================================================================= */

/* Legge una riga da tastiera. Ritorna:
 *   >=0  lunghezza della riga (terminatore rimosso)
 *   -1   riga annullata con ESC
 *   -2   fine input / errore di lettura
 *
 * Il buffer è sempre terminato da '\0' anche in caso di annullamento. */
static int read_line(char *buf, int max)
{
    int n = (int)read(0, buf, (size_t)(max - 1));
    int i;

    if (n <= 0) {
        buf[0] = '\0';
        return -2;
    }

    buf[n] = '\0';

    /* Togli il terminatore di riga */
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) {
        buf[--n] = '\0';
    }

    /* ESC in qualunque posizione annulla la riga: vedi la nota 3 in
     * testa al file sul perché non può essere un tasto immediato. */
    for (i = 0; i < n; i++) {
        if (buf[i] == KEY_ESC) {
            buf[0] = '\0';
            return -1;
        }
    }

    return n;
}

/* Attende INVIO fra una pagina e l'altra.
 * Ritorna 0 per continuare, -1 se l'utente vuole interrompere.
 *
 * La richiesta è "premere un tasto", ma il TTY di EX-OS consegna il testo
 * solo su Invio: non esiste un modo per accorgersi di un tasto qualunque
 * prima che la riga sia completa. Servirebbe una modalità raw nel
 * protocollo IPC della tastiera (drivers/kbd/kbd_proto.h), oggi assente. */
static int wait_page(void)
{
    char buf[INBUF];
    int  n;

    printf("-- INVIO per continuare, q per interrompere --");
    n = read_line(buf, sizeof(buf));
    printf("\n");

    if (n == -1 || n == -2) return -1;          /* ESC o fine input */
    if (buf[0] == 'q' || buf[0] == 'Q') return -1;
    return 0;
}

/* Converte una stringa in intero. Ritorna il valore, e avanza *pp oltre
 * le cifre consumate. Se non c'è nessuna cifra ritorna -1. */
static int parse_num(const char **pp)
{
    const char *p = *pp;
    int val = 0;
    int any = 0;

    while (*p >= '0' && *p <= '9') {
        val = val * 10 + (*p - '0');
        p++;
        any = 1;
    }
    *pp = p;
    return any ? val : -1;
}

/* =============================================================================
 * Buffer di testo
 * ============================================================================= */

/* A copy of the first n bytes of s, or NULL when the memory is over. */
static char *line_dup(const char *s, size_t n)
{
    char *d = malloc(n + 1);

    if (d == NULL) return NULL;
    memcpy(d, s, n);
    d[n] = '\0';
    return d;
}

/* Room for at least `want` pointers in *v. 0, or -1 when the memory is over. */
static int room_for(char ***v, int *cap, int want)
{
    char **nv;
    int    nc = *cap ? *cap : 64;

    if (want <= *cap) return 0;
    while (nc < want) nc *= 2;
    nv = realloc(*v, (size_t)nc * sizeof(char *));
    if (nv == NULL) return -1;
    *v   = nv;
    *cap = nc;
    return 0;
}

static void clip_clear(void)
{
    while (g_clip_n > 0) free(g_clip[--g_clip_n]);
}

static void buf_clear(void)
{
    while (g_count > 0) free(g_text[--g_count]);
    g_count = 0;
    g_cur   = 0;
    g_dirty = 0;
}

/* Inserisce 'txt' come nuova riga in posizione 'pos' (1-based).
 * pos == g_count+1 significa "in coda". Ritorna 0, -1 se pieno. */
static int line_insert(int pos, const char *txt)
{
    char *d;

    if (room_for(&g_text, &g_cap, g_count + 1) != 0 ||
        (d = line_dup(txt, strlen(txt))) == NULL) {
        printf("textline: memoria finita (%d righe)\n", g_count);
        return -1;
    }
    if (pos < 1) pos = 1;
    if (pos > g_count + 1) pos = g_count + 1;

    /* Sposta in giù le righe da 'pos' in poi */
    memmove(&g_text[pos], &g_text[pos - 1], (size_t)(g_count - pos + 1) * sizeof(char *));
    g_text[pos - 1] = d;
    g_count++;
    g_dirty = 1;
    return 0;
}

static int line_delete(int pos)
{
    if (pos < 1 || pos > g_count) {
        printf("textline: riga %d inesistente (il file ha %d righe)\n",
               pos, g_count);
        return -1;
    }

    free(g_text[pos - 1]);
    memmove(&g_text[pos - 1], &g_text[pos], (size_t)(g_count - pos) * sizeof(char *));
    g_count--;
    g_dirty = 1;

    if (g_cur > g_count) g_cur = g_count;
    return 0;
}

/* =============================================================================
 * Caricamento e salvataggio
 * ============================================================================= */

static int buf_load(const char *path)
{
    char  rd[512];
    char *cur = NULL;               /* the line being read, grows */
    int   cur_cap = 0;
    int   fd;
    int   n;
    int   cl = 0;

    buf_clear();

    fd = open(path, O_RDONLY);
    if (fd < 0) {
        /* Non è un errore: aprire un file inesistente significa
         * cominciarne uno nuovo, come fa edlin. */
        printf("textline: '%s' non esiste, nuovo file\n", path);
        return 0;
    }

    while ((n = (int)read(fd, rd, sizeof(rd))) > 0) {
        int i;
        for (i = 0; i < n; i++) {
            char c = rd[i];

            if (c == '\r') continue;          /* tollera i fine riga CRLF */

            if (c == '\n') {
                if (cl) cur[cl] = '\0';     /* cur is NULL until a character came */
                if (line_insert(g_count + 1, cl ? cur : "") != 0) { close(fd); goto fine; }
                cl = 0;
                continue;
            }

            if (cl + 1 >= cur_cap) {
                int   nc = cur_cap ? cur_cap * 2 : 256;
                char *nb = realloc(cur, (size_t)nc);

                if (nb == NULL) {
                    printf("textline: memoria finita alla riga %d\n", g_count + 1);
                    close(fd);
                    goto fine;
                }
                cur = nb;
                cur_cap = nc;
            }
            cur[cl++] = c;
        }
    }

    /* Ultima riga senza '\n' finale */
    if (cl > 0) {
        cur[cl] = '\0';
        line_insert(g_count + 1, cur);
    }

    close(fd);
fine:
    free(cur);
    g_dirty = 0;
    g_cur   = (g_count > 0) ? 1 : 0;
    printf("textline: '%s' caricato, %d righe\n", path, g_count);
    return 0;
}

static int buf_save(const char *path)
{
    int fd;
    int i;

    fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        printf("textline: impossibile scrivere '%s' (errore %d)\n", path, fd);
        return -1;
    }

    for (i = 0; i < g_count; i++) {
        size_t len = strlen(g_text[i]);
        if (len > 0 && write(fd, g_text[i], len) < 0) {
            printf("textline: errore di scrittura alla riga %d\n", i + 1);
            close(fd);
            return -1;
        }
        if (write(fd, "\n", 1) < 0) {
            printf("textline: errore di scrittura alla riga %d\n", i + 1);
            close(fd);
            return -1;
        }
    }

    close(fd);
    g_dirty = 0;
    printf("textline: '%s' salvato, %d righe\n", path, g_count);
    return 0;
}

/* =============================================================================
 * Visualizzazione
 * ============================================================================= */

/* Mostra le righe da 'da' a 'a' (1-based, inclusi).
 * paginate != 0 → si ferma ogni PAGE_LINES righe. */
static void show_range(int da, int a, int paginate)
{
    int i;
    int mostrate = 0;

    if (g_count == 0) {
        printf("textline: documento vuoto\n");
        return;
    }

    if (da < 1)       da = 1;
    if (a  > g_count) a  = g_count;
    if (da > a) {
        printf("textline: intervallo vuoto (%d,%d)\n", da, a);
        return;
    }

    for (i = da; i <= a; i++) {
        /* Il ':' dopo il numero marca la riga corrente, come in edlin */
        printf("%5d%c %s\n", i, (i == g_cur) ? ':' : ' ', g_text[i - 1]);

        if (paginate && ++mostrate >= PAGE_LINES && i < a) {
            mostrate = 0;
            if (wait_page() != 0) return;
        }
    }
}

/* =============================================================================
 * Backslash commands (see the head of the file)
 * ============================================================================= */

/* "A" or "A-B" after the command name: 0 and *a, *b set, or -1 */
static int bs_range(const char *p, int *a, int *b)
{
    while (*p == ' ') p++;
    *a = parse_num(&p);
    if (*a < 0) return -1;
    *b = *a;
    if (*p == '-') {
        p++;
        *b = parse_num(&p);
        if (*b < 0) return -1;
    }
    while (*p == ' ') p++;
    if (*p != '\0') return -1;
    if (*a < 1 || *b < *a || *b > g_count) {
        printf("textline: righe %d-%d fuori dal documento (1-%d)\n", *a, *b, g_count);
        return -1;
    }
    return 0;
}

/* the name at the start of cmd, followed by the end or a space */
static const char *bs_name(const char *cmd, const char *name)
{
    size_t n = strlen(name);

    if (strncmp(cmd, name, n) != 0) return NULL;
    if (cmd[n] != '\0' && cmd[n] != ' ') return NULL;
    return cmd + n;
}

/* line: the whole input line, starting with '\'. writing: 1 inside `n`.
 * Returns 1 for \end while writing, 0 otherwise. */
static int bs_command(const char *line, int writing)
{
    const char *cmd = line + 1, *p;
    int a, b, c1, c2, i;

    if ((p = bs_name(cmd, "end")) != NULL) {
        if (writing) return 1;
        printf("textline: \\end serve durante la scrittura ('n')\n");
        return 0;
    }
    if ((p = bs_name(cmd, "copyline")) != NULL) {
        if (bs_range(p, &a, &b) != 0) {
            printf("textline: sintassi \\copyline A oppure \\copyline A-B\n");
            return 0;
        }
        clip_clear();
        if (room_for(&g_clip, &g_clip_cap, b - a + 1) != 0) {
            printf("textline: memoria finita\n");
            return 0;
        }
        for (i = a; i <= b; i++) {
            if ((g_clip[g_clip_n] = line_dup(g_text[i - 1], strlen(g_text[i - 1]))) == NULL) break;
            g_clip_n++;
        }
        printf("textline: %d %s (%d-%d)\n", g_clip_n, g_clip_n == 1 ? "riga copiata" : "righe copiate", a, b);
        return 0;
    }
    if ((p = bs_name(cmd, "copycols")) != NULL) {
        int len, n;

        while (*p == ' ') p++;
        a = parse_num(&p);
        if (a < 0 || *p++ != '-') goto copycols_sintassi;
        c1 = parse_num(&p);
        if (c1 < 0 || *p++ != '-') goto copycols_sintassi;
        c2 = parse_num(&p);
        while (*p == ' ') p++;
        if (c2 < 0 || *p != '\0') goto copycols_sintassi;
        if (a < 1 || a > g_count) {
            printf("textline: riga %d inesistente (il file ha %d righe)\n", a, g_count);
            return 0;
        }
        len = (int)strlen(g_text[a - 1]);
        if (c1 < 1 || c2 < c1 || c1 > len) {
            printf("textline: colonne %d-%d fuori dalla riga %d (lunga %d)\n", c1, c2, a, len);
            return 0;
        }
        if (c2 > len) c2 = len;
        n = c2 - c1 + 1;
        clip_clear();
        if (room_for(&g_clip, &g_clip_cap, 1) != 0 ||
            (g_clip[0] = line_dup(g_text[a - 1] + c1 - 1, (size_t)n)) == NULL) {
            printf("textline: memoria finita\n");
            return 0;
        }
        g_clip_n = 1;
        printf("textline: copiate le colonne %d-%d della riga %d: \"%s\"\n", c1, c2, a, g_clip[0]);
        return 0;
    copycols_sintassi:
        printf("textline: sintassi \\copycols RIGA-COLINIZIO-COLFINE\n");
        return 0;
    }
    if ((p = bs_name(cmd, "paste")) != NULL) {
        int dove = writing ? g_ins : g_cur;

        if (g_clip_n == 0) {
            printf("textline: niente da incollare (\\copyline o \\copycols prima)\n");
            return 0;
        }
        for (i = 0; i < g_clip_n; i++) {
            if (line_insert(dove + 1, g_clip[i]) != 0) break;
            dove++;
        }
        printf("textline: %d %s, ora alla riga %d\n", i, i == 1 ? "riga incollata" : "righe incollate", dove);
        g_cur = dove;
        if (writing) g_ins = dove;
        return 0;
    }
    if ((p = bs_name(cmd, "deleteline")) != NULL) {
        if (bs_range(p, &a, &b) != 0) {
            printf("textline: sintassi \\deleteline A oppure \\deleteline A-B\n");
            return 0;
        }
        for (i = b; i >= a; i--) line_delete(i);
        /* the writing point keeps its place in what is left */
        if (g_ins >= b) g_ins -= b - a + 1;
        else if (g_ins >= a) g_ins = a - 1;
        if (g_cur > g_count) g_cur = g_count;
        printf("textline: righe %d-%d cancellate (%d righe in tutto)\n", a, b, g_count);
        return 0;
    }
    if ((p = bs_name(cmd, "jump")) != NULL) {
        while (*p == ' ') p++;
        a = parse_num(&p);
        while (*p == ' ') p++;
        if (a < 0 || *p != '\0') {
            printf("textline: sintassi \\jump RIGA\n");
            return 0;
        }
        if (a > g_count) {
            printf("textline: riga %d inesistente (il file ha %d righe)\n", a, g_count);
            return 0;
        }
        g_ins = a;
        g_cur = a;
        if (a > 0) printf("%5d: %s\n", a, g_text[a - 1]);
        printf("textline: si scrive dopo la riga %d\n", a);
        return 0;
    }
    printf("textline: comando \\ sconosciuto - 'h' per l'elenco\n");
    return 0;
}

/* =============================================================================
 * Comandi
 * ============================================================================= */

static void cmd_help(void)
{
    printf("\n");
    printf("  %s %s - editor di testo lineare per EX-OS\n", TL_NAME, TL_VERSION);
    printf("  Autore  : %s <%s>\n", TL_AUTHOR, TL_EMAIL);
    printf("  Licenza : %s (GNU General Public License)\n", TL_LICENSE);
    printf("\n");
    printf("  COMANDI\n");
    printf("    h, help        questo elenco\n");
    printf("    l              elenca tutto il documento\n");
    printf("    lNN            elenca dalla riga NN\n");
    printf("    lNN,MM         elenca dalla riga NN alla MM\n");
    printf("    lp[NN[,MM]]    come l, ma a pagine (%d righe)\n", PAGE_LINES);
    printf("    m              modifica la riga corrente\n");
    printf("    mNN            modifica la riga NN\n");
    printf("    n              aggiunge nuove righe in coda\n");
    printf("    dNN            cancella la riga NN\n");
    printf("    cNN,MM         copia la riga NN inserendola alla riga MM\n");
    printf("    w              salva\n");
    printf("    e              salva ed esce\n");
    printf("    q              esce senza salvare\n");
    printf("\n");
    printf("  Durante l'inserimento di una riga, ESC annulla la riga e\n");
    printf("  riporta al prompt dei comandi.\n");
    printf("\n");
    printf("  COMANDI CON \\ (in scrittura e al prompt; da telnet ESC non c'e')\n");
    printf("    \\end                 esce dalla scrittura e torna al prompt\n");
    printf("    \\copycols R-C1-C2    copia dalla riga R le colonne da C1 a C2\n");
    printf("    \\copyline A[-B]      copia le righe da A a B (solo A: una riga)\n");
    printf("    \\paste               incolla come righe nuove nel punto di\n");
    printf("                         scrittura, e si sposta sull'ultima\n");
    printf("    \\deleteline A[-B]    cancella le righe da A a B (solo A: una)\n");
    printf("    \\jump N              si scrive dopo la riga N (0: in cima)\n");
    printf("    \\\\testo             una riga che comincia davvero con \\\n");
    printf("\n");
}

/* Modifica la riga 'n': mostra il testo attuale e ne chiede uno nuovo. */
static void cmd_modify(int n)
{
    char buf[INBUF];
    int  r;

    if (g_count == 0) {
        printf("textline: documento vuoto, usa 'n' per inserire righe\n");
        return;
    }
    if (n < 1 || n > g_count) {
        printf("textline: riga %d inesistente (il file ha %d righe)\n",
               n, g_count);
        return;
    }

    printf("%5d: %s\n", n, g_text[n - 1]);
    printf("%5d> ", n);

    r = read_line(buf, sizeof(buf));
    if (r == -1) {
        printf("(annullato, riga invariata)\n");
        return;
    }
    if (r == -2) return;

    {
        char *d = line_dup(buf, strlen(buf));

        if (d == NULL) { printf("textline: memoria finita, riga invariata\n"); return; }
        free(g_text[n - 1]);
        g_text[n - 1] = d;
    }
    g_cur   = n;
    g_dirty = 1;
}

/* Inserisce righe finché l'utente non annulla con ESC o scrive \end.
 * 0.002: the lines go at the writing point (g_ins), at the end unless
 * \jump moved it; a line starting with '\' is a backslash command. */
static void cmd_new(void)
{
    char buf[INBUF];

    g_ins = g_count;
    printf("Inserimento righe in coda. ESC o \\end per terminare, 'h' al prompt per i comandi \\.\n");

    for (;;) {
        int r;

        printf("%5d> ", g_ins + 1);
        r = read_line(buf, sizeof(buf));

        if (r == -1) {                 /* ESC: fine inserimento */
            printf("(fine inserimento)\n");
            return;
        }
        if (r == -2) return;

        if (buf[0] == '\\' && buf[1] != '\\') {
            if (bs_command(buf, 1)) { printf("(fine inserimento)\n"); return; }
            continue;
        }
        if (line_insert(g_ins + 1, buf[0] == '\\' ? buf + 1 : buf) != 0) return;
        g_ins++;
        g_cur = g_ins;
    }
}

static void cmd_copy(int src, int dst)
{
    char *tmp;

    if (src < 1 || src > g_count) {
        printf("textline: riga sorgente %d inesistente (il file ha %d righe)\n",
               src, g_count);
        return;
    }
    if (dst < 1 || dst > g_count + 1) {
        printf("textline: destinazione %d fuori intervallo (1-%d)\n",
               dst, g_count + 1);
        return;
    }

    /* Copia in un temporaneo PRIMA di inserire: l'inserimento sposta le
     * righe successive, quindi g_text[src-1] potrebbe non essere più la
     * riga che l'utente ha chiesto di copiare. */
    tmp = line_dup(g_text[src - 1], strlen(g_text[src - 1]));
    if (tmp == NULL) { printf("textline: memoria finita\n"); return; }

    if (line_insert(dst, tmp) == 0) {
        g_cur = dst;
        printf("textline: riga %d copiata alla riga %d\n", src, dst);
    }
    free(tmp);
}

/* =============================================================================
 * Interprete dei comandi
 *
 * Ritorna 0 per continuare, 1 per uscire.
 * ============================================================================= */
static int exec_command(const char *cmd)
{
    const char *p = cmd;
    char        c;

    /* Salta spazi iniziali */
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '\0') return 0;      /* riga vuota: nessuna azione */

    /* the backslash commands work at the prompt too (0.002) */
    if (*p == '\\') { bs_command(p, 0); return 0; }

    c = *p++;

    /* --- help ------------------------------------------------------------ */
    /* Copre sia 'h' sia 'help': quello che segue la lettera è ignorato,
     * come per tutti gli altri comandi a lettera singola. */
    if (c == 'h' || c == 'H') { cmd_help(); return 0; }

    /* --- list ------------------------------------------------------------ */
    if (c == 'l' || c == 'L') {
        int paginate = 0;
        int da, a;

        if (*p == 'p' || *p == 'P') { paginate = 1; p++; }

        da = parse_num(&p);
        if (da < 0) {                       /* 'l' / 'lp' senza numeri */
            show_range(1, g_count, paginate);
            return 0;
        }

        if (*p == ',') {
            p++;
            a = parse_num(&p);
            if (a < 0) a = g_count;
        } else {
            a = g_count;                    /* 'lNN' → da NN alla fine */
        }

        show_range(da, a, paginate);
        return 0;
    }

    /* --- modify ---------------------------------------------------------- */
    if (c == 'm' || c == 'M') {
        int n = parse_num(&p);
        cmd_modify((n < 0) ? g_cur : n);    /* 'm' senza numero: riga corrente */
        return 0;
    }

    /* --- new ------------------------------------------------------------- */
    if (c == 'n' || c == 'N') { cmd_new(); return 0; }

    /* --- delete ---------------------------------------------------------- */
    if (c == 'd' || c == 'D') {
        int n = parse_num(&p);
        if (n < 0) n = g_cur;               /* 'd' senza numero: riga corrente */
        if (n < 1) {
            printf("textline: nessuna riga da cancellare\n");
            return 0;
        }
        line_delete(n);
        return 0;
    }

    /* --- copy ------------------------------------------------------------ */
    if (c == 'c' || c == 'C') {
        int src = parse_num(&p);
        int dst;

        if (src < 0 || *p != ',') {
            printf("textline: sintassi 'cNN,MM' (copia la riga NN alla riga MM)\n");
            return 0;
        }
        p++;
        dst = parse_num(&p);
        if (dst < 0) {
            printf("textline: sintassi 'cNN,MM' (copia la riga NN alla riga MM)\n");
            return 0;
        }
        cmd_copy(src, dst);
        return 0;
    }

    /* --- salvataggio e uscita -------------------------------------------- */
    /* NOTA: 'w', 'e' e 'q' non erano nella specifica iniziale, ma senza un
     * modo di salvare e uscire l'editor non sarebbe utilizzabile. Nomi
     * presi da edlin (E = end, Q = quit) con l'aggiunta di W = write. */
    if (c == 'w' || c == 'W') { buf_save(g_path); return 0; }

    if (c == 'e' || c == 'E') {
        if (buf_save(g_path) != 0) {
            printf("textline: salvataggio fallito, uscita annullata\n");
            return 0;
        }
        return 1;
    }

    if (c == 'q' || c == 'Q') {
        if (g_dirty) {
            char buf[INBUF];
            printf("Ci sono modifiche non salvate. Uscire comunque? (s/n) ");
            if (read_line(buf, sizeof(buf)) < 0) return 0;
            if (buf[0] != 's' && buf[0] != 'S') {
                printf("(uscita annullata)\n");
                return 0;
            }
        }
        return 1;
    }

    printf("textline: comando sconosciuto '%c' - 'h' per l'elenco\n", c);
    return 0;
}

/* =============================================================================
 * Modalità editing
 * ============================================================================= */
static int edit_loop(void)
{
    char buf[INBUF];

    printf("\n%s %s - 'h' per l'elenco dei comandi\n", TL_NAME, TL_VERSION);

    for (;;) {
        int r;

        printf("*");
        r = read_line(buf, sizeof(buf));

        if (r == -2) {
            /* Fine input: non lasciare il lavoro non salvato in sospeso
             * senza dirlo. */
            if (g_dirty) {
                printf("\ntextline: input terminato con modifiche non "
                       "salvate in '%s'\n", g_path);
            }
            return 1;
        }
        if (r == -1) continue;      /* ESC al prompt: semplicemente ignora */

        if (exec_command(buf) != 0) return 0;
    }
}

/* =============================================================================
 * Opzioni da riga di comando
 * ============================================================================= */

static int opzione_copia(const char *src, const char *dst)
{
    char buf[512];
    int  fin, fout, n;
    int  totale = 0;

    fin = open(src, O_RDONLY);
    if (fin < 0) {
        printf("textline: impossibile aprire '%s' (errore %d)\n", src, fin);
        return 1;
    }

    fout = open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fout < 0) {
        printf("textline: impossibile creare '%s' (errore %d)\n", dst, fout);
        close(fin);
        return 1;
    }

    while ((n = (int)read(fin, buf, sizeof(buf))) > 0) {
        if (write(fout, buf, (size_t)n) < 0) {
            printf("textline: errore di scrittura su '%s'\n", dst);
            close(fin);
            close(fout);
            return 1;
        }
        totale += n;
    }

    close(fin);
    close(fout);
    printf("textline: '%s' copiato in '%s' (%d byte)\n", src, dst, totale);
    return 0;
}

static void uso(void)
{
    printf("%s %s - editor di testo lineare\n", TL_NAME, TL_VERSION);
    printf("Uso:\n");
    printf("  textline <file>              apre il file per l'editing\n");
    printf("  textline <file> -v           visualizza il contenuto\n");
    printf("  textline <file> -vp          visualizza a pagine\n");
    printf("  textline <file> -c:<file2>   copia <file> in <file2>\n");
}

int main(int argc, char **argv)
{
    const char *opt;

    if (argc < 2) {
        uso();
        return 1;
    }

    strncpy(g_path, argv[1], sizeof(g_path));
    g_path[sizeof(g_path) - 1] = '\0';

    /* --- senza opzioni: editing ------------------------------------------ */
    if (argc == 2) {
        buf_load(g_path);
        return edit_loop();
    }

    opt = argv[2];

    /* --- -c:<file2> ------------------------------------------------------- */
    if (opt[0] == '-' && opt[1] == 'c' && opt[2] == ':') {
        if (opt[3] == '\0') {
            printf("textline: -c: richiede un nome file (es. -c:copia.txt)\n");
            return 1;
        }
        return opzione_copia(g_path, opt + 3);
    }

    /* --- -vp (va controllato PRIMA di -v: -v ne è un prefisso) ------------ */
    if (strcmp(opt, "-vp") == 0) {
        buf_load(g_path);
        show_range(1, g_count, 1);
        return 0;
    }

    if (strcmp(opt, "-v") == 0) {
        buf_load(g_path);
        show_range(1, g_count, 0);
        return 0;
    }

    printf("textline: opzione sconosciuta '%s'\n", opt);
    uso();
    return 1;
}
