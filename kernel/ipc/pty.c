/* =============================================================================
 * kernel/ipc/pty.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Il perche' sta in kernel/include/pty.h. Qui c'e' come.
 *
 * ! LA STRUTTURA E' QUELLA DELLA PIPE, DUE VOLTE, PIU' LA DISCIPLINA. Le regole
 * di confine sono le stesse e non si reinventano: leggere da un buffer vuoto
 * con l'altra estremita' ancora aperta vuol dire ASPETTARE; senza piu' nessuno
 * dall'altra parte vuol dire fine dei dati. Vedi kernel/include/pipe.h, dove
 * quelle tre regole sono scritte per esteso.
 * ============================================================================= */

#include "kernel.h"
#include "pty.h"
#include "sched.h"
#include "gruppi.h"
#include "sessioni.h"
#include "syscall.h"    /* gli errno del kernel */
#include "kmalloc.h"
#include "attese.h"
#include "asincrono.h"

/* Le quattro che ogni ambiente freestanding deve fornire; vedi
 * kernel/arch/x86/memfun.c. */
void *memset(void *dst, int c, uint32_t n);

typedef struct {
    int      usata;

    /* Verso lo SLAVE: cio' che e' stato battuto, gia' passato dalla
     * disciplina. */
    uint8_t  in_base[PTY_DIM];
    uint8_t *in;                /* in_base, or larger for a long line (0.353) */
    uint32_t in_posti;
    uint32_t in_testa, in_quanti;

    /* Verso il MASTER: cio' che il programma stampa, piu' l'eco. */
    uint8_t  out[PTY_DIM];
    uint32_t out_testa, out_quanti;

    /* La riga in costruzione, che non e' ancora di nessuno. */
    uint8_t  riga_base[256];
    uint8_t *riga;              /* riga_base, or larger: see riga_cresci */
    uint32_t riga_posti;
    uint32_t riga_n;

    PtyTermios t;               /* the modes: see pty.h */
    TtySessione ses;            /* whose terminal, and who Ctrl+C stops (L11) */
    uint32_t righe, colonne;

    uint32_t master_aperti, slave_aperti;
    /* (0.318) a pair opened through /dev/ptmx: the slave is LOCKED until
     * unlockpt (TIOCSPTLCK 0), as on Linux, and until it is first opened the
     * master WAITS instead of reading the end of the data - nobody has been
     * there yet, nobody has left. */
    uint32_t bloccato, slave_atteso;
    /* (0.367, debug/bug_PTY001) who owns the slave, as devpts: the creator,
     * 0620; login hands it to the user with fchown/fchmod. Until 0.367 any
     * user opened /dev/pts/N of anyone, root's telnet included, and read the
     * passwords typed there. */
    uint32_t uid, gid, modo;
    /* (0.317) every waiter, see attese.h */
    Attese   att_in;            /* chi dorme aspettando di leggere lo slave  */
    Attese   att_out;           /* chi dorme aspettando di leggere il master */
    Attese   att_spazio;        /* chi dorme aspettando POSTO nel tubo verso
                                   il master: vedi pty_scrivi_slave          */

    /* ! FINE DEI DATI E' UNO STATO, NON UN BYTE. Ctrl+D non si mette nel
     * buffer: se ci finisse dentro, un programma lo leggerebbe come carattere
     * 4 e la fine dei dati non arriverebbe mai. */
    uint32_t fine_dati;
} Pty;

/* AS MANY TERMINALS AS ARE NEEDED (kernel 0.282): there were 4 pairs in the
 * whole system, so a fifth telnet or ssh session was refused (the user's
 * rule, 28 October 2026: no fixed ceilings). Same scheme as the pipes
 * (pipe.c): a pair is kmalloc'd when all are in use, reused, never freed;
 * the directory doubles and the old one stays. */
static Pty    **volatile g_pty_dir;
static uint32_t          g_pty_dir_posti;
static volatile uint32_t g_pty_n;

static Pty *pty_da_handle(int h)
{
    if (h < 0 || (uint32_t)h >= g_pty_n) return NULL;
    if (!g_pty_dir[h]->usata)            return NULL;
    return g_pty_dir[h];
}

/* A pair back to zero, keeping the arrays of its waiters (attese.h). */
static void pty_azzera(Pty *p)
{
    Attese a, b, c;

    /* what a long line made larger goes back (0.353) */
    if (p->in != NULL && p->in != p->in_base) kfree(p->in);
    if (p->riga != NULL && p->riga != p->riga_base) kfree(p->riga);
    ATTESE_TIENI(&p->att_in, a);
    ATTESE_TIENI(&p->att_out, b);
    ATTESE_TIENI(&p->att_spazio, c);
    memset(p, 0, sizeof(Pty));
    attese_rimetti(&p->att_in, &a);
    attese_rimetti(&p->att_out, &b);
    attese_rimetti(&p->att_spazio, &c);
    p->in         = p->in_base;
    p->in_posti   = PTY_DIM;
    p->riga       = p->riga_base;
    p->riga_posti = sizeof(p->riga_base);
}

/* the handle of a pair, for SIGIO only (0.394, D67): a look through the
 * table, done only when somebody has an owner at all */
static uint32_t pty_numero(const Pty *p)
{
    uint32_t i;
    for (i = 0; i < g_pty_n; i++) if (g_pty_dir[i] == p) return i;
    return 0xFFFFFFFFu;
}

/* Interrupts OFF. Who sleeps reading the slave (att_in) or the master
 * (att_out) wakes, and the owner of an O_ASYNC end hears it. */
static void sveglia_in(Pty *p)
{
    attese_sveglia_locked(&p->att_in);
    if (asinc_attivi()) asinc_evento_locked(AS_PTY_S, pty_numero(p));
}

static void sveglia_out(Pty *p)
{
    attese_sveglia_locked(&p->att_out);
    if (asinc_attivi()) asinc_evento_locked(AS_PTY_M, pty_numero(p));
}

/* Interrupts OFF: everyone on all three sides wakes (a close) */
static void pty_sveglia_tutti_locked(Pty *p)
{
    sveglia_in(p);
    sveglia_out(p);
    attese_sveglia_locked(&p->att_spazio);
}

/* One more pair at the end of the table; 0 or -1 (no memory). */
static int pty_in_piu(void)
{
    uint32_t fl_if = read_eflags();   /* IF given back as found (voce 54) */
    Pty  *nuova = (Pty *)kmalloc(sizeof(Pty));
    Pty **dir = NULL, **scarto = NULL;

    if (nuova == NULL) return -1;
    memset(nuova, 0, sizeof(Pty));      /* no waiters, no arrays */
    if (g_pty_n >= g_pty_dir_posti) {
        uint32_t posti = g_pty_dir_posti ? g_pty_dir_posti * 2u : 8u;

        dir = (Pty **)kmalloc(posti * sizeof(Pty *));
        if (dir == NULL) { kfree(nuova); return -1; }
        interrupts_disable();
        if (g_pty_n >= g_pty_dir_posti) {
            uint32_t i;

            for (i = 0; i < g_pty_n; i++) dir[i] = g_pty_dir[i];
            g_pty_dir       = dir;
            g_pty_dir_posti = posti;
        } else {
            scarto = dir;
        }
    } else {
        interrupts_disable();
    }
    if (g_pty_n < g_pty_dir_posti) {
        g_pty_dir[g_pty_n] = nuova;
        g_pty_n++;
        nuova = NULL;
    }
    if (fl_if & 0x200u) interrupts_enable();
    if (scarto) kfree(scarto);
    if (nuova)  kfree(nuova);
    return 0;
}

/* -----------------------------------------------------------------------------
 * I due anelli
 * --------------------------------------------------------------------------- */
static void metti(uint8_t *buf, uint32_t posti, uint32_t *testa, uint32_t *quanti,
                  uint8_t c)
{
    /* ! PIENO VUOL DIRE BUTTARE L'ULTIMO ARRIVATO, ED E' LA SCELTA GIUSTA PER
     * L'ECO E BASTA. Chi scrive qui dentro facendo l'eco e' il KERNEL mentre
     * un tasto passa: se bloccasse, fermerebbe chi batte. Un terminale che non
     * legge abbastanza in fretta perde l'eco di un carattere, e pazienza.
     *
     * ! MA PER L'USCITA DI UN PROGRAMMA NON VALE, e per mesi si e' applicata
     * anche li'. pty_scrivi_slave riempiva il tubo con questa, che a tubo
     * pieno non scrive e non lo dice, e poi rendeva n — cioe' «scritto tutto».
     * Il risultato: un programma che stampa piu' di PTY_DIM byte piu' in
     * fretta di quanto il master legga ne perde il resto, IN SILENZIO, e la
     * write gli ha appena detto che e' andato tutto bene.
     *
     * ! E DA TELNET SEMBRAVA TUTT'ALTRO. Un referto di 1405 byte ne faceva
     * arrivare mille e poi piu' niente; il programma pero' arrivava in fondo e
     * la shell tornava al prompt, quindi non sembrava una perdita di dati —
     * sembrava un programma che moriva, ogni volta a un'istruzione diversa.
     * Mezza giornata di diagnosi su un driver che non aveva niente che non
     * andasse. Il numero che lo dice: PTY_DIM e' 1024.
     *
     * Adesso pty_scrivi_slave non passa piu' di qui quando il tubo e' pieno:
     * si ferma e aspetta posto. Vedi la' sotto. */
    if (*quanti >= posti) return;
    buf[(*testa + *quanti) % posti] = c;
    (*quanti)++;
}

static uint32_t prendi(uint8_t *buf, uint32_t posti, uint32_t *testa, uint32_t *quanti,
                       uint8_t *dst, uint32_t n)
{
    uint32_t presi = (n < *quanti) ? n : *quanti;
    uint32_t i;

    for (i = 0; i < presi; i++) dst[i] = buf[(*testa + i) % posti];
    *testa   = (*testa + presi) % posti;
    *quanti -= presi;
    return presi;
}

/* ! THE ECHO GOES THROUGH THE OUTPUT PROCESSING TOO (ONLCR), as on every
 * Unix: until termios the newline became CR LF in telnetd, which could not
 * know whether a program had switched that off. */
static void eco(Pty *p, uint8_t c)
{
    if (!(p->t.c_lflag & T_ECHO)) return;
    if (c == '\n' && (p->t.c_oflag & (T_OPOST | T_ONLCR)) == (T_OPOST | T_ONLCR))
        metti(p->out, PTY_DIM, &p->out_testa, &p->out_quanti, '\r');
    metti(p->out, PTY_DIM, &p->out_testa, &p->out_quanti, c);
}

static void eco_str(Pty *p, const char *s)
{
    while (*s) eco(p, (uint8_t)*s++);
}

/* ! A LONG LINE AND ITS RING GROW (kernel 0.353), with interrupts off as
 * everything here: kmalloc takes care of itself (kmalloc.c, the public
 * doors). The line doubles up to PTY_RIGA_MAX; the ring toward the slave
 * takes a whole line when it ends, so a read sees it as it was typed. No
 * memory: the line stops growing, the byte is lost, as when it was full. */
static int riga_cresci(Pty *p)
{
    uint32_t posti = p->riga_posti * 2u, i;
    uint8_t *nuova;

    if (p->riga_posti >= PTY_RIGA_MAX) return 0;
    if (posti > PTY_RIGA_MAX) posti = PTY_RIGA_MAX;
    nuova = (uint8_t *)kmalloc(posti);
    if (nuova == NULL) return 0;
    for (i = 0; i < p->riga_n; i++) nuova[i] = p->riga[i];
    if (p->riga != p->riga_base) kfree(p->riga);
    p->riga       = nuova;
    p->riga_posti = posti;
    return 1;
}

static void in_cresci(Pty *p, uint32_t serve)
{
    uint32_t posti = p->in_posti, i;
    uint8_t *nuovo;

    while (posti < serve) posti *= 2u;
    if (posti == p->in_posti) return;
    nuovo = (uint8_t *)kmalloc(posti);
    if (nuovo == NULL) return;
    for (i = 0; i < p->in_quanti; i++) nuovo[i] = p->in[(p->in_testa + i) % p->in_posti];
    if (p->in != p->in_base) kfree(p->in);
    p->in       = nuovo;
    p->in_posti = posti;
    p->in_testa = 0;
}

/* La riga finita passa allo slave. */
static void consegna_riga(Pty *p)
{
    uint32_t i;

    if (p->in_quanti + p->riga_n > p->in_posti) in_cresci(p, p->in_quanti + p->riga_n);

    for (i = 0; i < p->riga_n; i++)
        metti(p->in, p->in_posti, &p->in_testa, &p->in_quanti, p->riga[i]);
    p->riga_n = 0;
}

/* ! ROOM FOR ONE MORE BYTE FROM THE MASTER (0.353). Without ICANON a byte
 * goes in the ring, which is as large as it is. With ICANON it goes in the
 * line, which grows by itself (riga_cresci drops what goes past
 * PTY_RIGA_MAX): only a reader a whole PTY_DIM behind stops the writer. It
 * was in_quanti + riga_n < PTY_DIM, with a line of 256. */
static int c_e_posto(Pty *p)
{
    if (p->t.c_lflag & T_ICANON) return p->in_quanti < PTY_DIM;
    return p->in_quanti < p->in_posti;
}

/* -----------------------------------------------------------------------------
 * La disciplina di linea: quello che succede a un tasto fra il master e lo
 * slave. E' l'unica parte di questo file che non e' una pipe.
 * --------------------------------------------------------------------------- */
static void disciplina(Pty *p, uint8_t c)
{
    const uint8_t *cc = p->t.c_cc;

    /* --- input processing: what the termios says a byte becomes --- */
    if (p->t.c_iflag & T_ISTRIP) c &= 0x7F;
    if (c == '\r') {
        if (p->t.c_iflag & T_IGNCR) return;
        if (p->t.c_iflag & T_ICRNL) c = '\n';
    } else if (c == '\n' && (p->t.c_iflag & T_INLCR)) {
        c = '\r';
    }

    /* ! Ctrl+C NON E' UN CARATTERE DA CONSEGNARE, ED E' TUTTO IL PUNTO DI
     * QUESTO LAVORO. Finora arrivava allo slave come il byte 3, cioe' come una
     * lettera qualunque che nessuno guardava. Adesso interrompe chi sta in
     * primo piano — e se nessuno si e' dichiarato tale, non fa niente: meglio
     * un Ctrl+C che non morde di un Ctrl+C che ammazza la shell.
     * ! WITH ISIG ONLY: a program that switched it off (an editor, ncurses in
     * raw mode) wants the 3 as a key. */
    if ((p->t.c_lflag & T_ISIG) && ((cc[T_VINTR] && c == cc[T_VINTR]) ||
                                    (cc[T_VQUIT] && c == cc[T_VQUIT]))) {
        int quit = c != cc[T_VINTR];

        eco_str(p, quit ? "^\\\n" : "^C\n");
        if (!(p->t.c_lflag & T_NOFLSH)) { p->riga_n = 0; p->in_quanti = 0; }
        fg_segnale_locked(p->ses.fg, quit ? 3 : 2);         /* siamo col cli */
        return;
    }

    if (!(p->t.c_lflag & T_ICANON)) {
        metti(p->in, p->in_posti, &p->in_testa, &p->in_quanti, c);
        eco(p, c);
        return;
    }

    /* ! Ctrl+D VALE SOLO A RIGA VUOTA, come su ogni Unix. A meta' riga
     * significherebbe «finisci qui» su qualcosa che l'utente sta ancora
     * scrivendo, ed e' il modo piu' facile di perdere una riga battuta. */
    if (cc[T_VEOF] && c == cc[T_VEOF]) {
        if (p->riga_n == 0) {
            p->fine_dati = 1;
            sveglia_in(p);
        }
        return;
    }

    /* ! CANCELLARE E' TRE CARATTERI, NON UNO: indietro, uno spazio sopra
     * quello che c'era, indietro di nuovo. Mandare solo il Backspace
     * sposta il cursore e lascia la lettera dov'era. Both DEL (the VERASE
     * of an xterm) and Backspace erase, whatever VERASE says: a terminal
     * that sends the other one must not leave the user without a way to
     * correct. */
    if (c == '\b' || c == 127 || (cc[T_VERASE] && c == cc[T_VERASE])) {
        if (p->riga_n > 0) {
            p->riga_n--;
            if (p->t.c_lflag & T_ECHOE) eco_str(p, "\b \b");
        }
        return;
    }

    /* Ctrl+U: the whole line. */
    if (cc[T_VKILL] && c == cc[T_VKILL]) {
        while (p->riga_n > 0) {
            p->riga_n--;
            if (p->t.c_lflag & T_ECHOK) eco_str(p, "\b \b");
        }
        return;
    }

    if (c == '\n') {
        if (p->riga_n < p->riga_posti) p->riga[p->riga_n++] = '\n';
        eco(p, '\n');
        consegna_riga(p);
        return;
    }

    /* ! I TASTI SPECIALI NON ENTRANO IN UNA RIGA DI TESTO: the control
     * characters stay out. Bytes from 0x80 go in: they are UTF-8. */
    if (c >= 0x20 && c != 0x7F) {
        /* one place stays free for the newline */
        if (p->riga_n + 2u <= p->riga_posti || riga_cresci(p)) {
            p->riga[p->riga_n++] = c;
            eco(p, c);
        }
    }
}

/* -----------------------------------------------------------------------------
 * Aprire e chiudere
 * --------------------------------------------------------------------------- */
int32_t pty_apri(int *master, int *slave)
{
    uint32_t fl_if = read_eflags();   /* IF given back as found (voce 54) */
    int i;

ancora:
    for (i = 0; i < (int)g_pty_n; i++) {
        Pty *q = g_pty_dir[i];

        interrupts_disable();
        if (q->usata) { if (fl_if & 0x200u) interrupts_enable(); continue; }
        pty_azzera(q);
        q->usata = 1;
        if (fl_if & 0x200u) interrupts_enable();
        /* The modes of a fresh terminal on any Unix ("stty sane"). */
        q->t.c_iflag = T_ICRNL;
        q->t.c_oflag = T_OPOST | T_ONLCR;
        q->t.c_cflag = 0x00BF;        /* B38400 | CS8 | CREAD */
        q->t.c_lflag = T_ISIG | T_ICANON | T_ECHO | T_ECHOE | T_ECHOK;
        q->t.c_cc[T_VINTR]  = 3;
        q->t.c_cc[T_VQUIT]  = 28;
        q->t.c_cc[T_VERASE] = 127;
        q->t.c_cc[T_VKILL]  = 21;
        q->t.c_cc[T_VEOF]   = 4;
        q->t.c_cc[T_VMIN]   = 1;
        q->t.c_cc[10]       = 26;     /* VSUSP */
        q->righe   = 25;
        q->colonne = 80;
        q->master_aperti = 1;
        q->slave_aperti  = 1;
        {
            Process *me = proc_get_current();

            q->uid  = me ? me->uid : 0;
            q->gid  = me ? me->gid : 0;
            q->modo = 0620u;
        }

        *master = i;
        *slave  = i;
        return 0;
    }
    if (pty_in_piu() == 0) goto ancora;
    return ERR(EMFILE);
}

/* -----------------------------------------------------------------------------
 * THE SLAVE BY NAME (kernel 0.318): /dev/ptmx and /dev/pts/N
 *
 * ! UNTIL 0.317 A PTY HAD NO NAME: SYS_PTY_APRI gives both ends at once, and
 * that is all openpty needs. posix_openpt/grantpt/unlockpt/ptsname - what
 * Python's os.openpty falls back to, what xterm, screen, tmux and Qt's KPty
 * use - open the master alone and then the slave BY ITS NAME, /dev/pts/N,
 * N being the index of the pair here. sys_open sends both names here.
 * --------------------------------------------------------------------------- */
int32_t pty_apri_ptmx(int *h)
{
    uint32_t fl_if = read_eflags();   /* IF given back as found (voce 54) */
    int s;
    int32_t r = pty_apri(h, &s);
    Pty *p;

    if (r < 0) return r;
    interrupts_disable();
    p = pty_da_handle(*h);
    p->slave_aperti = 0;
    p->slave_atteso = 1;
    p->bloccato     = 1;
    if (fl_if & 0x200u) interrupts_enable();
    return 0;
}

/* /dev/pts/N: 0, or -ENOENT (no such pair, or its master is gone: on Linux
 * the name disappears with the master), -EIO (still locked), -EACCES (0.367:
 * the owner's bits, the group's or the others', as for a file; root passes).
 * `vuole` is the O_ACCMODE asked. */
int32_t pty_apri_slave(uint32_t n, uint32_t vuole)
{
    uint32_t fl_if = read_eflags();   /* IF given back as found (voce 54) */
    Process *me    = proc_get_current();
    uint32_t serve = 0, ha;
    Pty *p;

    if (vuole != 1u) serve |= 4u;     /* not O_WRONLY: read */
    if (vuole != 0u) serve |= 2u;     /* not O_RDONLY: write */
    interrupts_disable();
    p = ((int)n >= 0) ? pty_da_handle((int)n) : NULL;
    if (!p || p->master_aperti == 0) { if (fl_if & 0x200u) interrupts_enable(); return ERR(ENOENT); }
    if (p->bloccato)                 { if (fl_if & 0x200u) interrupts_enable(); return ERR(EIO); }
    if (me != NULL && me->uid != 0) {
        if (me->uid == p->uid)      ha = (p->modo >> 6) & 7u;
        else if (gruppi_dentro(me, p->gid)) ha = (p->modo >> 3) & 7u;
        else                        ha =  p->modo       & 7u;
        if ((ha & serve) != serve) { if (fl_if & 0x200u) interrupts_enable(); return ERR(EACCES); }
    }
    p->slave_aperti++;
    p->slave_atteso = 0;
    if (fl_if & 0x200u) interrupts_enable();
    return 0;
}

/* Whether pair n exists with its master open: stat("/dev/pts/N"). */
/* Owner and permissions of pair N, for stat: 0 if it is there. */
int pty_stato(uint32_t n, uint32_t *uid, uint32_t *gid, uint32_t *modo)
{
    Pty *p = ((int)n >= 0) ? pty_da_handle((int)n) : NULL;

    if (p == NULL || p->master_aperti == 0) return -1;
    *uid = p->uid; *gid = p->gid; *modo = p->modo;
    return 0;
}

/* fchown/fchmod on either end (0.367): chown is root's, chmod root's or the
 * owner's; -1 leaves a field as it is. */
int32_t pty_proprietario(int h, int32_t uid, int32_t gid, int32_t modo)
{
    Pty     *p  = pty_da_handle(h);
    Process *me = proc_get_current();
    uint32_t chi = me ? me->uid : 0;

    if (p == NULL) return ERR(EBADF);
    if ((uid >= 0 && (uint32_t)uid != p->uid) || (gid >= 0 && (uint32_t)gid != p->gid)) {
        if (chi != 0) return ERR(EPERM);
    }
    if (modo >= 0 && chi != 0 && chi != p->uid) return ERR(EPERM);
    if (uid >= 0)  p->uid  = (uint32_t)uid;
    if (gid >= 0)  p->gid  = (uint32_t)gid;
    if (modo >= 0) p->modo = (uint32_t)modo & 0777u;
    return 0;
}

int pty_esiste(uint32_t n)
{
    Pty *p = ((int)n >= 0) ? pty_da_handle((int)n) : NULL;

    return p != NULL && p->master_aperti > 0;
}

void pty_apri_riferimento(int h, int master)
{
    Pty *p = pty_da_handle(h);

    if (!p) return;
    if (master) p->master_aperti++;
    else        p->slave_aperti++;
}

/* ! DUE VERSIONI, COME PER LE PIPE, E PER LA STESSA IDENTICA RAGIONE. Chi
 * chiude un descrittore dal syscall gira con gli interrupt accesi e puo'
 * chiamare sched_unblock(); chi li chiude perche' un processo sta MORENDO gira
 * gia' in sezione critica — proc_chiudi_fd() presuppone `cli` — e li' serve la
 * variante _locked. Chiamare quella sbagliata riaccende gli interrupt in mezzo
 * allo smontaggio di un processo.
 *
 * Vedi il commento sopra proc_chiudi_fd in kernel/sched/sched.c e le
 * pipe_chiudi_*_locked in kernel/include/pipe.h. */
static void appendi(int h)              /* the last master is gone (L11) */
{
    uint32_t fl = read_eflags();

    interrupts_disable();
    sessione_appendi_locked(h);
    if (fl & 0x200u) interrupts_enable();
}

static void pty_chiudi_comune(int h, int master, int in_sezione_critica)
{
    Pty *p = pty_da_handle(h);

    if (!p) return;

    if (master) { if (p->master_aperti && --p->master_aperti == 0) appendi(h); }
    else        { if (p->slave_aperti)  p->slave_aperti--;  }

    /* ! E CHI ASPETTA POSTO, che senza l'altro capo non arrivera' mai:
     * tutti e tre i lati */
    if (in_sezione_critica) pty_sveglia_tutti_locked(p);
    else {
        interrupts_disable();
        pty_sveglia_tutti_locked(p);
        interrupts_enable();
    }

    if (p->master_aperti == 0 && p->slave_aperti == 0)
        pty_azzera(p);
}

void pty_chiudi_locked(int h, int master)
{
    pty_chiudi_comune(h, master, 1);
}

void pty_chiudi(int h, int master)
{
    uint32_t fl_if = read_eflags();   /* IF given back as found (voce 54) */
    Pty *p = pty_da_handle(h);

    if (!p) return;

    if (master) { if (p->master_aperti && --p->master_aperti == 0) appendi(h); }
    else        { if (p->slave_aperti)  p->slave_aperti--;  }

    /* ! CHI RESTA DALL'ALTRA PARTE VA SVEGLIATO, non lasciato ad aspettare
     * qualcuno che non c'e' piu'. E' la regola 2 delle pipe: vuoto e senza
     * l'altro capo vuol dire fine dei dati, ma se dorme non lo scopre. */
    interrupts_disable();
    pty_sveglia_tutti_locked(p);
    if (fl_if & 0x200u) interrupts_enable();

    if (p->master_aperti == 0 && p->slave_aperti == 0) {
        pty_azzera(p);
    }
}

/* -----------------------------------------------------------------------------
 * Le quattro strade
 * --------------------------------------------------------------------------- */
int32_t pty_scrivi_master(int h, const void *buf, uint32_t n)
{
    uint32_t fl_if = read_eflags();   /* IF given back as found (voce 54) */
    const uint8_t *src = (const uint8_t *)buf;
    uint8_t  pezzo[256];
    Pty     *p;
    uint32_t i, fatti = 0;

    /* ! THE PROGRAM'S BYTES ARE COPIED BEFORE THE SECTION (analisi voce 55):
     * src[i] read with interrupts off faults on a page in the swap, and the
     * fault sleeps on the disk inside the critical section. */
    do {
        uint32_t q = n - fatti;

        if (q > sizeof(pezzo)) q = sizeof(pezzo);
        for (i = 0; i < q; i++) pezzo[i] = src[fatti + i];

        interrupts_disable();
        p = pty_da_handle(h);
        if (!p) {
            if (fl_if & 0x200u) interrupts_enable();
            return fatti ? (int32_t)fatti : ERR(EBADF);
        }

        /* ! A FULL PIPE STOPS THE WRITER, IT DOES NOT EAT ITS BYTES (analisi
         * voce 53): what went past PTY_DIM vanished and the write said "all
         * of it". Now only what fits is taken and the count says so. Ctrl+C
         * always goes through: a full input is exactly when it is needed. */
        for (i = 0; i < q; i++) {
            uint8_t c = pezzo[i];
            int     segnale = (p->t.c_lflag & T_ISIG) && p->t.c_cc[T_VINTR] &&
                              c == p->t.c_cc[T_VINTR];

            if (!segnale && !c_e_posto(p)) break;
            disciplina(p, c);
        }

        /* Chi aspettava una riga puo' averla adesso; e l'eco ha messo roba
         * anche nel tubo di ritorno. */
        if (p->in_quanti)  sveglia_in(p);
        if (p->out_quanti) sveglia_out(p);

        if (fl_if & 0x200u) interrupts_enable();
        fatti += i;
        if (i < q) break;                   /* full */
    } while (fatti < n);

    /* ! THE MASTER NEVER SLEEPS HERE. telnetd, sshd and the ExWin terminal
     * serve both directions from one loop: sleeping on a full input while
     * the program sleeps on a full output (that nobody reads, because the
     * loop is stuck here) stops both forever. Like O_NONBLOCK always: what
     * did not fit is the caller's, poll() says POLLOUT when there is room. */
    if (fatti == 0) return ERR(EAGAIN);
    return (int32_t)fatti;
}

/* =============================================================================
 * pty_scrivi_slave — l'uscita di un programma, e perche' NON puo' perdersi
 *
 * ! LA REGOLA DI UN TERMINALE E' CHE CHI SCRIVE ASPETTA. Un programma che
 * stampa piu' in fretta di quanto il terminale legga non perde l'uscita: si
 * ferma. E' cosi' su ogni Unix, ed e' l'unico comportamento che permette a un
 * programma di credere alla propria write.
 *
 * ! QUEL CHE C'ERA PRIMA riempiva il tubo con metti(), che a tubo pieno non
 * scrive e non lo dice, e poi rendeva n. Il perche' del danno sta nel commento
 * di metti(): in breve, oltre 1024 byte l'uscita spariva in silenzio.
 *
 * ! SI RENDE QUEL CHE SI E' SCRITTO, e l'attesa e' INTERROMPIBILE. Un Ctrl+C
 * mentre un programma stampa non deve lasciarlo dentro il kernel: si torna con
 * il conto parziale, che e' esattamente cio' che POSIX prescrive per una write
 * interrotta dopo aver gia' trasferito qualcosa.
 *
 * ! E SE IL MASTER SE NE VA MENTRE ASPETTIAMO, si torna con quel che si e'
 * scritto — o EPIPE se non si e' scritto niente. Restare a dormire aspettando
 * posto in un tubo che nessuno svuotera' piu' e' il modo di perdere un
 * processo per sempre.
 *
 * ! IL POSTO PER CHI ASPETTA E' UNO SOLO, come per le altre due attese di
 * questo file. Se un secondo processo scrive sullo stesso slave mentre il
 * primo dorme, NON gli si porta via il posto: si rende il conto parziale e
 * tocca a lui riprovare. Sovrascrivere quel campo vorrebbe dire un processo
 * che non si sveglia piu', ed e' un difetto che non si vede dove e' stato
 * fatto.
 * ========================================================================== */
int32_t pty_scrivi_slave(int h, const void *buf, uint32_t n)
{
    uint32_t fl_if = read_eflags();   /* IF given back as found (voce 54) */
    const uint8_t *src = (const uint8_t *)buf;
    uint8_t  pezzo[256];                /* voce 55: copied with IF on */
    Pty     *p;
    uint32_t scritti = 0;

    if (n == 0) return 0;

    for (;;) {
        Process *cur;
        uint32_t q = n - scritti, k = 0, j;

        if (q > sizeof(pezzo)) q = sizeof(pezzo);
        for (j = 0; j < q; j++) pezzo[j] = src[scritti + j];

        interrupts_disable();
        p = pty_da_handle(h);
        if (!p) { if (fl_if & 0x200u) interrupts_enable(); return ERR(EBADF); }

        if (p->master_aperti == 0) {
            if (fl_if & 0x200u) interrupts_enable();
            return scritti ? (int32_t)scritti : ERR(EPIPE);
        }

        /* ! OPOST+ONLCR: the newline becomes CR LF here, and only when the
         * modes say so. A full-screen program switches it off and moves the
         * cursor down with a bare LF; when telnetd did it, it could not. */
        while (k < q && p->out_quanti < PTY_DIM) {
            if (pezzo[k] == '\n' &&
                (p->t.c_oflag & (T_OPOST | T_ONLCR)) == (T_OPOST | T_ONLCR)) {
                if (p->out_quanti > PTY_DIM - 2) break;
                metti(p->out, PTY_DIM, &p->out_testa, &p->out_quanti, '\r');
            }
            metti(p->out, PTY_DIM, &p->out_testa, &p->out_quanti, pezzo[k++]);
        }
        scritti += k;

        /* ! SI SVEGLIA IL LETTORE PRIMA DI ANDARE A DORMIRE, sempre: e' lui
         * che fara' il posto che stiamo per aspettare. */
        sveglia_out(p);

        if (scritti == n) { if (fl_if & 0x200u) interrupts_enable(); return (int32_t)scritti; }
        /* the piece went in whole: the next one, no sleeping */
        if (k == q) { if (fl_if & 0x200u) interrupts_enable(); continue; }

        cur = proc_get_current();
        if (!cur) { if (fl_if & 0x200u) interrupts_enable(); return (int32_t)scritti; }

        /* (0.317) more writers may wait for room: until 0.316 the second
         * one returned at once with what it had written */
        if (!attese_metti(&p->att_spazio, cur->pid)) {
            Attese *a = &p->att_spazio;

            if (fl_if & 0x200u) interrupts_enable();
            if (!attese_cresci(a)) return scritti ? (int32_t)scritti : ERR(ENOMEM);
            continue;                           /* and check again, IF off */
        }
        sched_block(PROC_BLOCKED);

        if (proc_da_interrompere()) return (int32_t)scritti;
    }
}

/* =============================================================================
 * pty_leggi_slave — and, without ICANON, VMIN and VTIME
 *
 *   VMIN>0 VTIME=0   wait until VMIN bytes (at most n) are there
 *   VMIN=0 VTIME=0   what is there, now; 0 if nothing
 *   VMIN=0 VTIME>0   wait for one byte at most VTIME tenths of a second
 *   VMIN>0 VTIME>0   the first byte without limit, then VTIME between bytes
 *
 * ! THE TIMED WAITS LOOK EVERY 10 MS instead of arming a timer: the pty has
 * waiting list per direction, and a sleeping reader that a writer also
 * wakes would need both. Ten milliseconds is one tick; an ESC alone and the
 * start of an arrow key are told apart by tens of them (ncurses: ESCDELAY).
 *
 * O_NONBLOCK (nonblocca, 0.389): what is there, whatever VMIN says, or
 * EAGAIN - as Linux. FreeBASIC's INKEY in a terminal waited for a key.
 * ========================================================================== */
int32_t pty_leggi_slave(int h, void *buf, uint32_t n, int nonblocca)
{
    uint32_t fl_if = read_eflags();   /* IF given back as found (voce 54) */
    uint8_t  appoggio[PTY_DIM];
    uint8_t *dst = (uint8_t *)buf;
    Pty     *p;
    uint32_t presi, i, serve = 1, decimi = 0, inizio = 0, visti = 0;
    int      partito = 0;           /* the VMIN=0 timer is running */
    int      canonico;

    if (n == 0) return 0;
    if (n > PTY_DIM) n = PTY_DIM;

    interrupts_disable();
    p = pty_da_handle(h);
    if (!p) { if (fl_if & 0x200u) interrupts_enable(); return ERR(EBADF); }
    canonico = (p->t.c_lflag & T_ICANON) != 0;
    if (!canonico) {
        serve  = p->t.c_cc[T_VMIN];
        decimi = p->t.c_cc[T_VTIME];
        if (serve > n) serve = n;
    }
    if (fl_if & 0x200u) interrupts_enable();

    for (;;) {
        Process *cur;
        int      a_tempo = 0;       /* 1: look again in a tick */

        interrupts_disable();
        p = pty_da_handle(h);
        if (!p) { if (fl_if & 0x200u) interrupts_enable(); return ERR(EBADF); }

        if (canonico || (serve > 0 && decimi == 0)) {
            if (p->in_quanti >= (canonico ? 1u : serve)) break;
        } else if (serve == 0 && decimi == 0) {
            break;                                      /* what is there */
        } else if (serve == 0) {                        /* one byte, timed */
            if (p->in_quanti > 0) break;
            if (!partito) { inizio = g_ticks; partito = 1; }
            if (g_ticks - inizio >= decimi * 10u) break;
            a_tempo = 1;
        } else {                                        /* VTIME between bytes */
            if (p->in_quanti >= serve) break;
            if (p->in_quanti > 0) {
                if (p->in_quanti != visti) { visti = p->in_quanti; inizio = g_ticks; }
                if (g_ticks - inizio >= decimi * 10u) break;
                a_tempo = 1;
            }
        }

        /* Fine dei dati: Ctrl+D, o il master se n'e' andato. */
        if (p->in_quanti == 0 && (p->fine_dati || p->master_aperti == 0)) {
            p->fine_dati = 0;
            if (fl_if & 0x200u) interrupts_enable();
            return 0;
        }
        if (p->in_quanti > 0 && p->master_aperti == 0) break;
        if (nonblocca) {
            if (p->in_quanti > 0 && !canonico) break;
            if (fl_if & 0x200u) interrupts_enable();
            return ERR(EAGAIN);
        }

        cur = proc_get_current();
        if (!cur) { if (fl_if & 0x200u) interrupts_enable(); return ERR(EAGAIN); }

        if (a_tempo) {
            if (fl_if & 0x200u) interrupts_enable();
            sched_sleep(10);
        } else {
            if (!attese_metti(&p->att_in, cur->pid)) {
                Attese *a = &p->att_in;

                if (fl_if & 0x200u) interrupts_enable();
                if (!attese_cresci(a)) return ERR(ENOMEM);
                continue;                       /* and check again, IF off */
            }
            sched_block(PROC_BLOCKED);
        }

        /* Vedi pipe_leggi: chi e' stato interrotto non torna ad aspettare. */
        if (proc_da_interrompere()) return ERR(EINTR);
    }

    presi = prendi(p->in, p->in_posti, &p->in_testa, &p->in_quanti, appoggio, n);
    /* room in the input: who polls the master for POLLOUT waits on att_out */
    if (presi) sveglia_out(p);
    if (fl_if & 0x200u) interrupts_enable();

    for (i = 0; i < presi; i++) dst[i] = appoggio[i];
    return (int32_t)presi;
}

int32_t pty_leggi_master(int h, void *buf, uint32_t n, int nonblocca)
{
    uint32_t fl_if = read_eflags();   /* IF given back as found (voce 54) */
    uint8_t  appoggio[PTY_DIM];
    uint8_t *dst = (uint8_t *)buf;
    Pty     *p;
    uint32_t presi, i;

    if (n == 0) return 0;
    if (n > PTY_DIM) n = PTY_DIM;

    for (;;) {
        Process *cur;

        interrupts_disable();
        p = pty_da_handle(h);
        if (!p) { if (fl_if & 0x200u) interrupts_enable(); return ERR(EBADF); }

        if (p->out_quanti > 0) break;

        if (p->slave_aperti == 0 && !p->slave_atteso) { if (fl_if & 0x200u) interrupts_enable(); return 0; }

        cur = proc_get_current();
        /* ! O_NONBLOCK ON THE MASTER TOO (0.409): only the slave obeyed, and a
         * terminal that "just looked" sat there until its program spoke */
        if (!cur || nonblocca) { if (fl_if & 0x200u) interrupts_enable(); return ERR(EAGAIN); }

        if (!attese_metti(&p->att_out, cur->pid)) {
            Attese *a = &p->att_out;

            if (fl_if & 0x200u) interrupts_enable();
            if (!attese_cresci(a)) return ERR(ENOMEM);
            continue;                           /* and check again, IF off */
        }
        sched_block(PROC_BLOCKED);

        if (proc_da_interrompere()) return ERR(EINTR);
    }

    presi = prendi(p->out, PTY_DIM, &p->out_testa, &p->out_quanti, appoggio, n);

    /* ! ADESSO C'E' POSTO, E CHI ASPETTAVA VA SVEGLIATO. Senza questa riga
     * pty_scrivi_slave dormirebbe per sempre: il posto si libera solo qui. */
    attese_sveglia_locked(&p->att_spazio);

    if (fl_if & 0x200u) interrupts_enable();

    for (i = 0; i < presi; i++) dst[i] = appoggio[i];
    return (int32_t)presi;
}

/* -----------------------------------------------------------------------------
 * Controllo e stato
 * --------------------------------------------------------------------------- */
/* A new size is told to who draws in it: SIGWINCH to the foreground (L11).
 * Under cli. */
static void misura_nuova(Pty *p, uint32_t righe, uint32_t colonne)
{
    if (p->righe == righe && p->colonne == colonne) return;
    p->righe   = righe;
    p->colonne = colonne;
    if (p->ses.sessione)
        fg_segnale_locked(-(int32_t)tty_primo_piano(TTY_PTY(pty_numero(p))), 28);
}

TtySessione *pty_sessione(int h)
{
    Pty *p = pty_da_handle(h);

    return p ? &p->ses : NULL;
}

int32_t pty_ctl(int h, uint32_t cmd, uint32_t arg)
{
    Pty *p = pty_da_handle(h);

    if (!p) return ERR(EBADF);

    switch (cmd) {
    case PTY_CTL_FG:
        p->ses.fg = fg_nomina(proc_get_current(), arg);
        return 0;

    case PTY_CTL_MODO:
        /* ! THE OLD RAW MODE LET Ctrl+C THROUGH AS A BYTE, and its users
         * (extaskbar, exuser's password prompt) count on it: without
         * PTY_CANONICO, ISIG goes too. tcsetattr is the way to choose. */
        p->t.c_lflag &= ~(uint32_t)(T_ICANON | T_ECHO | T_ISIG);
        if (arg & PTY_CANONICO) p->t.c_lflag |= T_ICANON | T_ISIG;
        if (arg & PTY_ECO)      p->t.c_lflag |= T_ECHO;
        /* ! PASSANDO A GREZZO SI BUTTA LA RIGA A META'. Tenerla vorrebbe dire
         * consegnarla piu' tardi in un modo in cui nessuno la sta aspettando:
         * chi cambia modo lo fa perche' vuole i tasti da adesso. */
        p->riga_n = 0;
        return 0;

    case PTY_CTL_MISURA: {
        uint32_t fl = read_eflags();

        interrupts_disable();
        misura_nuova(p, (arg >> 16) & 0xFFFF, arg & 0xFFFF);
        if (fl & 0x200u) interrupts_enable();
        return 0;
    }

    case PTY_CTL_LEGGI_MISURA:
        return (int32_t)((p->righe << 16) | (p->colonne & 0xFFFF));

    default:
        return ERR(EINVAL);
    }
}

/* -----------------------------------------------------------------------------
 * pty_ioctl — the termios and the window size, from either end
 * --------------------------------------------------------------------------- */
int32_t pty_ioctl(int h, uint32_t req, uintptr_t arg)
{
    uint32_t fl_if = read_eflags();   /* IF given back as found (voce 54) */
    Pty *p;
    int32_t r = 0;
    /* ! THE PROGRAM'S MEMORY IS TOUCHED ONLY WITH INTERRUPTS ON (analisi
     * voce 55): a page of arg in the swap or not loaded yet faults, and the
     * fault sleeps on the disk - inside a critical section. In before the
     * section, out after it. */
    PtyTermios t;
    uint16_t   w[4] = { 0, 0, 0, 0 };
    int32_t    lck = 0;
    int        fuori = 0;               /* 1 termios, 2 winsize, 3 pair number */

    switch (req) {
    case PTY_TCSETSF: case PTY_TCSETS: case PTY_TCSETSW:
        t = *(const PtyTermios *)arg;
        break;
    case PTY_TIOCSWINSZ:
        w[0] = ((const uint16_t *)arg)[0];
        w[1] = ((const uint16_t *)arg)[1];
        break;
    case PTY_TIOCSPTLCK:
        lck = *(const int32_t *)arg;
        break;
    default:
        break;
    }

    interrupts_disable();
    p = pty_da_handle(h);
    if (!p) { if (fl_if & 0x200u) interrupts_enable(); return ERR(EBADF); }

    switch (req) {
    case PTY_TCGETS:
        t = p->t;
        fuori = 1;
        break;

    case PTY_TCSETSF:                       /* flush the input, then set */
        p->in_quanti = 0; p->riga_n = 0; p->fine_dati = 0;
        /* fall through */
    case PTY_TCSETS:
    case PTY_TCSETSW: {                     /* the output is never held */
        uint32_t era = p->t.c_lflag & T_ICANON;
        p->t = t;
        /* ! LEAVING CANONICAL MODE, THE HALF LINE IS GIVEN, not thrown away
         * as PTY_CTL_MODO does: POSIX keeps it, and a readline that switches
         * mode between two keys would otherwise lose what was typed ahead. */
        if (era && !(p->t.c_lflag & T_ICANON)) consegna_riga(p);
        if (p->in_quanti) sveglia_in(p);
        break;
    }

    case PTY_TCFLSH:                        /* 0 input, 1 output, 2 both */
        if (arg == 0 || arg == 2) { p->in_quanti = 0; p->riga_n = 0; }
        if (arg == 1 || arg == 2) p->out_quanti = 0;
        break;

    case PTY_TIOCGWINSZ:
        w[0] = (uint16_t)p->righe; w[1] = (uint16_t)p->colonne;
        w[2] = (uint16_t)(p->colonne * 8); w[3] = (uint16_t)(p->righe * 16);
        fuori = 2;
        break;

    case PTY_TIOCSWINSZ:
        misura_nuova(p, w[0] ? w[0] : p->righe, w[1] ? w[1] : p->colonne);
        break;

    /* (0.318) the number of the pair - the N of /dev/pts/N - and the lock
     * of a pair opened through /dev/ptmx. sys_ioctl lets them through only
     * on the master, as Linux does. */
    case PTY_TIOCGPTN:
        fuori = 3;
        break;

    case PTY_TIOCSPTLCK:
        p->bloccato = lck != 0;
        break;

    default:
        r = ERR(ENOTTY);
    }
    if (fl_if & 0x200u) interrupts_enable();

    if (fuori == 1) *(PtyTermios *)arg = t;
    else if (fuori == 2) {
        uint16_t *d = (uint16_t *)arg;
        d[0] = w[0]; d[1] = w[1]; d[2] = w[2]; d[3] = w[3];
    } else if (fuori == 3) *(uint32_t *)arg = (uint32_t)h;
    return r;
}

/* -----------------------------------------------------------------------------
 * L'attesa di poll()
 *
 * ! SI USA LA STESSA LISTA DI CHI DORME IN read() (0.317, attese.h): fino alla
 * 0.316 un pty aveva UN attendente per direzione e il secondo scalzava il
 * primo, che restava a dormire; con fork due processi sulla stessa estremita'
 * sono normali. 0 = non c'e' posto nella lista: come per le pipe, chi chiama
 * guarda di nuovo a intervalli.
 * --------------------------------------------------------------------------- */
int pty_attesa_registra_locked(int h, int master, uint32_t pid)
{
    Pty *p = pty_da_handle(h);

    if (!p) return 0;
    return attese_metti(master ? &p->att_out : &p->att_in, pid);
}

void pty_attesa_togli_locked(int h, int master, uint32_t pid)
{
    Pty *p = pty_da_handle(h);

    if (!p) return;
    attese_togli(master ? &p->att_out : &p->att_in, pid);
}

int pty_pronto_slave(int h)
{
    Pty *p = pty_da_handle(h);

    if (!p) return 1;                       /* sparito: pronto a fallire */
    /* ! WITHOUT ICANON AND WITHOUT VTIME, READY MEANS VMIN BYTES, as Linux
     * says: a read would not return before, and poll() must not promise
     * what read() will not keep. With VTIME the read returns less after the
     * timer, so one byte is ready. */
    if (!(p->t.c_lflag & T_ICANON) && p->t.c_cc[T_VMIN] > 1 && !p->t.c_cc[T_VTIME] &&
        p->in_quanti > 0 && p->in_quanti < p->t.c_cc[T_VMIN] &&
        !p->fine_dati && p->master_aperti)
        return 0;
    return (p->in_quanti > 0 || p->fine_dati || p->master_aperti == 0);
}

/* room for at least one byte in the input (POLLOUT on the master, voce 53) */
int pty_spazio_master(int h)
{
    Pty *p = pty_da_handle(h);

    if (!p) return 1;
    return c_e_posto(p);
}

int pty_pronto_master(int h)
{
    Pty *p = pty_da_handle(h);

    if (!p) return 1;
    return (p->out_quanti > 0 || (p->slave_aperti == 0 && !p->slave_atteso));
}
