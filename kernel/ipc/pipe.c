/* =============================================================================
 * kernel/ipc/pipe.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Le pipe. Il perche' e le tre regole di confine stanno in
 * kernel/include/pipe.h: qui c'e' il come.
 *
 * -----------------------------------------------------------------------------
 * ! LA RACE DEL RISVEGLIO PERDUTO, e come la si evita QUI
 *
 * E' lo stesso guasto che nel luglio 2026 teneva bloccata la shell al
 * prompt (vedi drivers/tty/tty.c): la sequenza
 *
 *     p->pid_lettore = mio_pid;
 *     sched_block(PROC_BLOCKED);
 *
 * con gli interrupt abilitati e' rotta. Se l'altro processo scrive nella
 * finestra fra le due righe, chiama sched_unblock() su un processo ancora
 * RUNNING — che e' un no-op — e azzera il campo. Subito dopo sched_block()
 * mette il processo in BLOCKED: la sveglia e' gia' stata consumata e
 * nessuno la emettera' piu'.
 *
 * ! Qui e' peggio che con la tastiera, perche' chi sveglia non e' un
 * interrupt ma un ALTRO PROCESSO: la finestra non e' di microsecondi, e'
 * lunga quanto un quanto di scheduling.
 *
 * La regola, applicata a ogni attesa di questo file:
 *
 *     interrupts_disable();
 *     ricontrolla la condizione;      <- a interrupt disabilitati
 *     se e' cambiata: riabilita ed esci
 *     registra il pid in attesa;
 *     sched_block();                  <- riabilita IF al risveglio
 *
 * -----------------------------------------------------------------------------
 * ! IL BUFFER DI RIMBALZO, e perche' non se ne puo' fare a meno
 *
 * Il buffer UTENTE puo' stare su una pagina non ancora presente (EX-OS
 * carica su richiesta, vedi kernel/loader/elf.c): toccarla con `cli` in
 * mano vorrebbe dire un page fault a interrupt disabilitati. Quindi la
 * memoria utente si tocca SOLO fuori dalla sezione critica.
 *
 * Ma spostare gli indici del buffer circolare fuori dalla sezione critica
 * e' altrettanto sbagliato, e la prima stesura di questo file lo faceva:
 *
 *   - in scrittura, alzare `quanti` prima di aver copiato i byte espone
 *     al lettore memoria non ancora scritta;
 *   - in lettura, avanzare `testa` prima di aver copiato via i byte
 *     lascia uno scrittore libero di sovrascriverli mentre li leggiamo.
 *
 * Nessuno dei due da' un errore: danno byte sbagliati, ogni tanto, sotto
 * carico. Da qui il rimbalzo, che separa i due vincoli:
 *
 *   SCRITTURA:  utente -> appoggio  (IF on)
 *               appoggio -> anello  (IF off, indici coerenti)
 *   LETTURA:    anello -> appoggio  (IF off, indici coerenti)
 *               appoggio -> utente  (IF on)
 *
 * L'appoggio sta sullo stack del kernel, che e' di 128 KB per processo:
 * PIPE_TRANCHE byte per chiamata non sono un problema, e ogni chiamata ha
 * il suo, quindi non serve nessun lucchetto in piu'.
 * ============================================================================= */

#include "kernel.h"
#include "pipe.h"
#include "sched.h"
#include "syscall.h"
#include "kmalloc.h"
#include "attese.h"
#include "asincrono.h"

void *memset(void *dst, int c, uint32_t n);

/* =============================================================================
 * ! EVERY WAITER IS REMEMBERED (kernel 0.313, fork, voce 33)
 *
 * Until 0.312 a pipe remembered ONE reader and ONE writer waiting: the last
 * one to block took the place of the one before, who was never woken again.
 * Without fork two processes on the same end of a pipe were rare (the threads
 * of one program); with fork they are the normal case - the 300 children of
 * tools/prova-fork waiting on one pipe stayed blocked for ever, as would the
 * children of a prefork server reading its "pipe of death". Now the first
 * waiter is kept inline (the usual case costs nothing) and the others in an
 * array that doubles when full: no ceiling. A change wakes ALL the waiters of
 * that side; each one looks again at the pipe (they all loop) and the ones
 * that find nothing go back to sleep.
 *
 * ! THE ARRAY GROWS WITH INTERRUPTS ON (attese_cresci): a reader that finds no
 * room enables interrupts, allocates, and goes round the loop again - so the
 * condition is checked once more with interrupts off before it blocks.
 * ============================================================================= */
typedef struct {
    int       usata;
    uint32_t  testa;        /* prossimo byte da LEGGERE */
    uint32_t  quanti;       /* byte presenti nel buffer */
    uint32_t  lettori;      /* estremita' di lettura aperte */
    uint32_t  scrittori;    /* estremita' di scrittura aperte */
    Attese    att_lettori;  /* chi aspetta dati */
    Attese    att_scrittori;/* chi aspetta spazio */
    uint32_t  scritti;      /* bytes ever written (wraps): see PipeAllegato */
    PipeAllegato *all_testa, *all_coda;     /* in order of position */
    /* shutdown() of a unix end (0.382): spenta_scr = nobody writes any more
     * (readers see the end of data once it is empty), spenta_let = nobody
     * reads any more (writers get EPIPE, what is in it is never read) */
    uint8_t   spenta_scr, spenta_let;
    /* a named FIFO's pipe (0.388, D29): the file's identity (VfsStat.ident),
     * 0 for pipe(); the opens of each side counted, so a reader waiting in
     * open() wakes even if the writer came and went; who waits in open() */
    uint32_t  fifo, gen_l, gen_s;
    Attese    att_apertura;
    uint8_t   buf[PIPE_DIM];                /* ! last: pipe_crea clears up to it */
} Pipe;

/* the attachments nobody will read, until the caller frees them (pipe.h) */
static PipeAllegato *g_orfani;

static void allegati_via_locked(Pipe *p)
{
    while (p->all_testa) {
        PipeAllegato *a = p->all_testa;

        p->all_testa = a->dopo;
        a->dopo  = g_orfani;
        g_orfani = a;
    }
    p->all_coda = NULL;
}

PipeAllegato *pipe_allegati_orfani(void)
{
    PipeAllegato *l;

    interrupts_disable();
    l = g_orfani;
    g_orfani = NULL;
    interrupts_enable();
    return l;
}

/* THE PIPES ARE AS MANY AS ARE NEEDED (kernel 0.282). There were 16 in the
 * whole system: a web server running CGI programs (three pipes each) had
 * five at a time (the user's rule, 28 October 2026: no fixed ceilings). A
 * pipe is kmalloc'd the first time every existing one is in use, and is
 * reused afterwards, never freed: the handle stays an index, and a reader
 * that looked it up keeps valid memory. The directory doubles when full and
 * the old one is left in place for the same reason. */
static Pipe   **volatile g_pipe_dir;
static uint32_t          g_pipe_dir_posti;
static volatile uint32_t g_pipe_n;

/* Una pipe senza piu' nessuna delle due estremita' aperte non serve a
 * niente e il suo posto in tabella deve tornare disponibile: e' l'unico
 * punto in cui una pipe smette di esistere. */
static void pipe_libera_se_orfana(Pipe *p)
{
    if (p->lettori == 0 && p->scrittori == 0) {
        allegati_via_locked(p);
        p->usata  = 0;
        p->testa  = 0;
        p->quanti = 0;
        p->fifo   = 0;
        p->att_lettori.uno = p->att_scrittori.uno = 0;
        p->att_lettori.n   = p->att_scrittori.n   = 0;
        p->att_apertura.uno = 0;
        p->att_apertura.n   = 0;
    }
}

static Pipe *pipe_da_handle(int h)
{
    if (h < 0 || (uint32_t)h >= g_pipe_n) return NULL;
    if (!g_pipe_dir[h]->usata)            return NULL;
    return g_pipe_dir[h];
}

int pipe_crea(void)
{
    int h;

    for (;;) {
        Pipe  *nuova;
        Pipe **dir = NULL, **scarto = NULL;

        interrupts_disable();
        for (h = 0; h < (int)g_pipe_n; h++) {
            Pipe *p = g_pipe_dir[h];

            if (!p->usata) {
                p->usata     = 1;
                p->testa     = 0;
                p->quanti    = 0;
                p->scritti   = 0;
                p->all_testa = p->all_coda = NULL;
                /* Nasce con UN lettore e UNO scrittore: sono i due descrittori
                 * che sys_pipe sta per consegnare. Contarli dopo lascerebbe
                 * una finestra in cui la pipe sembra orfana. */
                p->lettori   = 1;
                p->scrittori = 1;
                /* ! a reused pipe kept the shutdown of the connection before
                 * it: every write after one shutdown(SHUT_RD) was EPIPE */
                p->spenta_scr = p->spenta_let = 0;
                p->att_lettori.uno = p->att_scrittori.uno = 0;
                p->att_lettori.n   = p->att_scrittori.n   = 0;
                p->fifo = p->gen_l = p->gen_s = 0;
                p->att_apertura.uno = 0;
                p->att_apertura.n   = 0;
                interrupts_enable();
                return h;
            }
        }
        interrupts_enable();

        /* all in use: one more, allocated with interrupts on */
        nuova = (Pipe *)kmalloc(sizeof(Pipe));
        if (nuova == NULL) break;
        memset(nuova, 0, sizeof(Pipe) - PIPE_DIM);   /* no waiters, no arrays */
        nuova->usata = 0;
        if (g_pipe_n >= g_pipe_dir_posti) {
            uint32_t posti = g_pipe_dir_posti ? g_pipe_dir_posti * 2u : 16u;

            dir = (Pipe **)kmalloc(posti * sizeof(Pipe *));
            if (dir == NULL) { kfree(nuova); break; }
            interrupts_disable();
            if (g_pipe_n >= g_pipe_dir_posti) {
                uint32_t i;

                for (i = 0; i < g_pipe_n; i++) dir[i] = g_pipe_dir[i];
                g_pipe_dir       = dir;     /* the old one stays: see above */
                g_pipe_dir_posti = posti;
            } else {
                scarto = dir;               /* somebody else grew it */
            }
        } else {
            interrupts_disable();
        }
        if (g_pipe_n < g_pipe_dir_posti) {
            g_pipe_dir[g_pipe_n] = nuova;
            g_pipe_n++;
            nuova = NULL;
        }
        interrupts_enable();
        if (scarto) kfree(scarto);
        if (nuova)  kfree(nuova);
    }

    klog(LOG_WARN, "PIPE: niente memoria per un'altra pipe (%u in tutto)",
         (unsigned)g_pipe_n);
    return -ENFILE;
}

/* =============================================================================
 * A NAMED FIFO (0.388, D29: mkfifo, mknod S_IFIFO)
 *
 * Opening the node gives an end of ONE pipe shared by everybody who opens it,
 * found by the file's identity; the pipe goes when the last end closes, and
 * what was still in it with it, as on Linux. Read-only waits for a writer,
 * write-only for a reader (O_NONBLOCK: a reader goes at once, a writer with
 * no reader is ENXIO), read-write never waits. A signal cuts the wait: EINTR.
 * ============================================================================= */
int32_t pipe_fifo_apri(uint32_t ident, int modo, int nonblocca)
{
    Pipe    *p = NULL;
    Process *cur;
    uint32_t g;
    int      h;

    for (;;) {
        interrupts_disable();
        for (h = 0; h < (int)g_pipe_n; h++) {
            Pipe *q = g_pipe_dir[h];

            if (q->usata && q->fifo == ident) { p = q; break; }
        }
        if (p) break;
        interrupts_enable();
        h = pipe_crea();                        /* born with 1 + 1: none yet */
        if (h < 0) return h;
        interrupts_disable();
        p = g_pipe_dir[h];
        p->fifo = ident;
        p->lettori = p->scrittori = 0;
        break;
    }
    if (modo == PIPE_FIFO_W && p->lettori == 0 && nonblocca) {
        pipe_libera_se_orfana(p);
        interrupts_enable();
        return -ENXIO;
    }
    if (modo != PIPE_FIFO_W) { p->lettori++;   p->gen_l++; }
    if (modo != PIPE_FIFO_R) { p->scrittori++; p->gen_s++; }
    attese_sveglia_locked(&p->att_apertura);
    if (modo == PIPE_FIFO_RW || nonblocca) { interrupts_enable(); return h; }

    g = modo == PIPE_FIFO_R ? p->gen_s : p->gen_l;
    for (;;) {
        if (modo == PIPE_FIFO_R ? (p->scrittori > 0 || p->gen_s != g)
                                : (p->lettori > 0 || p->gen_l != g)) break;
        cur = proc_get_current();
        if (cur == NULL || !attese_metti(&p->att_apertura, cur->pid)) {
            Attese *a = &p->att_apertura;

            interrupts_enable();
            if (cur == NULL || !attese_cresci(a)) {
                if (modo == PIPE_FIFO_R) pipe_chiudi_lettore(h); else pipe_chiudi_scrittore(h);
                return -ENOMEM;
            }
            interrupts_disable();
            continue;
        }
        sched_block(PROC_BLOCKED);              /* IF back on when woken */
        interrupts_disable();
        if (proc_da_interrompere()) {
            attese_togli(&p->att_apertura, proc_get_current()->pid);
            if (modo == PIPE_FIFO_R) pipe_chiudi_lettore_locked(h); else pipe_chiudi_scrittore_locked(h);
            interrupts_enable();
            return ERR(EINTR);
        }
    }
    interrupts_enable();
    return h;
}

void pipe_apri_lettore(int h)
{
    Pipe *p;
    interrupts_disable();
    p = pipe_da_handle(h);
    if (p) p->lettori++;
    interrupts_enable();
}

void pipe_apri_scrittore(int h)
{
    Pipe *p;
    interrupts_disable();
    p = pipe_da_handle(h);
    if (p) p->scrittori++;
    interrupts_enable();
}

/* ! CHIUDERE UN'ESTREMITA' E' ANCHE UN RISVEGLIO. Chi dorme dall'altra
 * parte sta aspettando qualcosa che ora non arrivera' mai: va svegliato
 * per andare a leggere il conteggio e scoprire che e' finita. Senza
 * questo, `cmd1 | cmd2` con cmd1 che esce lascia cmd2 bloccato per
 * sempre. */
void pipe_chiudi_lettore_locked(int h)
{
    Pipe *p = pipe_da_handle(h);

    if (p == NULL) return;

    if (p->lettori > 0) p->lettori--;
    if (p->lettori == 0) {
        attese_sveglia_locked(&p->att_scrittori);   /* si sveglieranno e prenderanno EPIPE */
        asinc_evento_locked(AS_PIPE_SPAZIO, (uint32_t)h);
        allegati_via_locked(p);                     /* nobody will take them */
    }
    pipe_libera_se_orfana(p);
}

void pipe_chiudi_scrittore_locked(int h)
{
    Pipe *p = pipe_da_handle(h);

    if (p == NULL) return;

    if (p->scrittori > 0) p->scrittori--;
    if (p->scrittori == 0) {
        attese_sveglia_locked(&p->att_lettori);     /* si sveglieranno e vedranno la fine */
        asinc_evento_locked(AS_PIPE_DATI, (uint32_t)h);
    }
    pipe_libera_se_orfana(p);
}

void pipe_chiudi_lettore(int h)
{
    interrupts_disable();
    pipe_chiudi_lettore_locked(h);
    interrupts_enable();
}

void pipe_chiudi_scrittore(int h)
{
    interrupts_disable();
    pipe_chiudi_scrittore_locked(h);
    interrupts_enable();
}

int32_t pipe_disponibili(int h)
{
    Pipe    *p;
    int32_t  n;

    interrupts_disable();
    p = pipe_da_handle(h);
    n = p ? (int32_t)p->quanti : -EBADF;
    interrupts_enable();
    return n;
}

/* =============================================================================
 * Per poll() — vedi il commento in kernel/include/pipe.h
 * ========================================================================== */
int32_t pipe_stato_locked(int h, uint32_t *quanti, uint32_t *spazio,
                          uint32_t *lettori, uint32_t *scrittori)
{
    Pipe *p = pipe_da_handle(h);

    if (p == NULL) return -EBADF;

    if (quanti)    *quanti    = p->quanti;
    if (spazio)    *spazio    = PIPE_DIM - p->quanti;
    if (lettori)   *lettori   = p->spenta_let ? 0 : p->lettori;
    if (scrittori) *scrittori = p->spenta_scr ? 0 : p->scrittori;
    return 0;
}

/* shutdown() of a unix end (0.382, see pipe.h) */
int32_t pipe_spegni(int h, int scrittura)
{
    Pipe *p;

    interrupts_disable();
    p = pipe_da_handle(h);
    if (p == NULL) { interrupts_enable(); return -EBADF; }
    if (scrittura) p->spenta_scr = 1;
    else { p->spenta_let = 1; p->testa = (p->testa + p->quanti) % PIPE_DIM; p->quanti = 0; }
    attese_sveglia_locked(&p->att_lettori);
    attese_sveglia_locked(&p->att_scrittori);
    asinc_evento_locked(AS_PIPE_DATI, (uint32_t)h);
    asinc_evento_locked(AS_PIPE_SPAZIO, (uint32_t)h);
    interrupts_enable();
    return 0;
}

/* poll(): interrupts are off here, so the array cannot grow. Without room
 * (more than 1 + posti pollers on one end at once) it says 0 and poll falls
 * back to looking again every tick, as when the place was taken until 0.312;
 * the next blocking read/write on that end makes the room. */
int pipe_attesa_registra_locked(int h, int per_lettura, uint32_t pid)
{
    Pipe *p = pipe_da_handle(h);

    if (p == NULL) return 0;
    return attese_metti(per_lettura ? &p->att_lettori : &p->att_scrittori, pid);
}

void pipe_attesa_togli_locked(int h, int per_lettura, uint32_t pid)
{
    Pipe *p = pipe_da_handle(h);

    if (p == NULL) return;
    attese_togli(per_lettura ? &p->att_lettori : &p->att_scrittori, pid);
}

int32_t pipe_leggi(int h, void *buf, uint32_t n, int nonblocca)
{
    return pipe_leggi_con(h, buf, n, nonblocca, NULL);
}

int32_t pipe_leggi_con(int h, void *buf, uint32_t n, int nonblocca,
                       PipeAllegato **ap)
{
    Pipe     *p;
    uint8_t  *dst = (uint8_t *)buf;
    uint8_t   appoggio[PIPE_TRANCHE];
    uint32_t  presi = 0, i;
    PipeAllegato *preso = NULL;

    if (ap) *ap = NULL;
    if (n == 0) return 0;
    if (n > PIPE_TRANCHE) n = PIPE_TRANCHE;

    for (;;) {
        Process *cur;

        interrupts_disable();
        p = pipe_da_handle(h);
        if (p == NULL) { interrupts_enable(); return -EBADF; }

        /* (0.382) this end said shutdown(SHUT_RD): the end of data */
        if (p->spenta_let) { interrupts_enable(); return 0; }

        if (p->quanti > 0) break;               /* c'e' roba: si esce col cli */

        /* ! VUOTA E SENZA SCRITTORI = FINE DEI DATI. Vuota CON scrittori =
         * si aspetta. E' la distinzione su cui si regge tutto. */
        if (p->scrittori == 0 || p->spenta_scr) { interrupts_enable(); return 0; }

        /* ! O_NONBLOCK: EAGAIN, not a wait. Up to 0.316 the flag was kept by
         * fcntl and ignored here: Valkey reads its child-info pipe that way
         * while it still holds the write end itself, and after BGSAVE the
         * server slept for ever (voce 33 i). */
        if (nonblocca) { interrupts_enable(); return -EAGAIN; }

        cur = proc_get_current();
        if (cur == NULL) { interrupts_enable(); return -EAGAIN; }

        if (!attese_metti(&p->att_lettori, cur->pid)) {
            Attese *a = &p->att_lettori;

            interrupts_enable();
            if (!attese_cresci(a)) return -ENOMEM;
            continue;                           /* and check again, IF off */
        }
        sched_block(PROC_BLOCKED);              /* riabilita IF al risveglio */

        /* ! CHI E' STATO INTERROTTO NON TORNA AD ASPETTARE. Senza questo, il
         * risveglio di SYS_INTERROMPI farebbe un giro del ciclo, troverebbe la
         * pipe ancora vuota e si riaddormenterebbe: il processo non tornerebbe
         * mai in ring 3, cioe' non passerebbe mai dal punto in cui si muore. */
        if (proc_da_interrompere()) return ERR(EINTR);
    }

    /* Qui: interrupt disabilitati, p valido, p->quanti > 0.
     * ! La copia dall'anello avviene ADESSO, non dopo: uno scrittore
     * potrebbe sovrascrivere questi byte appena rilasciamo il lucchetto. */
    /* What travels with the bytes (pipe.h): the attachment of the first byte
     * comes with this read, and the read stops before the next one. */
    if (p->all_testa) {
        uint32_t      letti = p->scritti - p->quanti;
        PipeAllegato *a     = p->all_testa;

        if (a->pos == letti) {
            preso        = a;
            p->all_testa = a->dopo;
            if (p->all_testa == NULL) p->all_coda = NULL;
            preso->dopo  = NULL;
            a = p->all_testa;
        }
        if (a && a->pos - letti < n) n = a->pos - letti;
    }
    if (preso && ap == NULL) {          /* read() throws descriptors away */
        preso->dopo = g_orfani;
        g_orfani    = preso;
        preso       = NULL;
    }
    if (ap) *ap = preso;

    presi = (n < p->quanti) ? n : p->quanti;
    for (i = 0; i < presi; i++) {
        appoggio[i] = p->buf[(p->testa + i) % PIPE_DIM];
    }
    p->testa   = (p->testa + presi) % PIPE_DIM;
    p->quanti -= presi;

    attese_sveglia_locked(&p->att_scrittori);   /* si e' liberato spazio */
    if (presi) asinc_evento_locked(AS_PIPE_SPAZIO, (uint32_t)h);
    interrupts_enable();

    /* La memoria UTENTE si tocca solo qui, a interrupt abilitati: puo'
     * essere su una pagina non ancora presente. */
    for (i = 0; i < presi; i++) dst[i] = appoggio[i];

    return (int32_t)presi;
}

int32_t pipe_scrivi(int h, const void *buf, uint32_t n, int nonblocca)
{
    return pipe_scrivi_con(h, buf, n, nonblocca, NULL);
}

int32_t pipe_scrivi_con(int h, const void *buf, uint32_t n, int nonblocca,
                        PipeAllegato *a)
{
    Pipe          *p;
    const uint8_t *src = (const uint8_t *)buf;
    uint8_t        appoggio[PIPE_TRANCHE];
    uint32_t       messi = 0, i, inizio, spazio, serve;

    if (n == 0) return 0;
    /* up to PIPE_BUF it goes in whole or waits (POSIX); a bigger write may
     * be taken in pieces, the caller goes on (sys_write: scrivi_flusso) */
    serve = n <= PIPE_DIM ? n : 1u;
    if (n > PIPE_TRANCHE) n = PIPE_TRANCHE;

    /* Si legge dalla memoria utente PRIMA di prendere il lucchetto, per lo
     * stesso motivo per cui in lettura si scrive dopo averlo rilasciato. */
    for (i = 0; i < n; i++) appoggio[i] = src[i];

    for (;;) {
        Process *cur;

        interrupts_disable();
        p = pipe_da_handle(h);
        if (p == NULL) { interrupts_enable(); return -EBADF; }

        /* ! NESSUN LETTORE = EPIPE, non attesa: quei byte non li leggera'
         * nessuno mai. Su Unix arriverebbe anche SIGPIPE; EX-OS non ha i
         * segnali, quindi chi non controlla il ritorno di write() non se
         * ne accorge. Limite noto. */
        if (p->lettori == 0 || p->spenta_let || p->spenta_scr) {
            interrupts_enable();
            return -EPIPE;                      /* (0.382) or shut down */
        }

        if (PIPE_DIM - p->quanti >= serve) break;   /* room: out with IF off */

        if (nonblocca) { interrupts_enable(); return -EAGAIN; }  /* vedi pipe_leggi */

        cur = proc_get_current();
        if (cur == NULL) { interrupts_enable(); return -EAGAIN; }

        if (!attese_metti(&p->att_scrittori, cur->pid)) {
            Attese *a = &p->att_scrittori;

            interrupts_enable();
            if (!attese_cresci(a)) return -ENOMEM;
            continue;
        }
        sched_block(PROC_BLOCKED);
        if (proc_da_interrompere()) return ERR(EINTR);   /* vedi pipe_leggi */
    }

    /* Qui: interrupt disabilitati, p valido, c'e' spazio.
     * ! A WRITE BIGGER THAN THE BUFFER GOES IN PIECES: this call takes what
     * fits and returns, the reader takes the first bytes, sys_write calls
     * again (scrivi_flusso). Up to PIPE_BUF it went in whole, see `serve`.
     *
     * ! I byte entrano nell'anello PRIMA che `quanti` salga: alzare il
     * contatore per primo mostrerebbe al lettore memoria non ancora
     * scritta. */
    spazio = PIPE_DIM - p->quanti;
    messi  = (n < spazio) ? n : spazio;
    inizio = (p->testa + p->quanti) % PIPE_DIM;
    for (i = 0; i < messi; i++) {
        p->buf[(inizio + i) % PIPE_DIM] = appoggio[i];
    }
    if (a) {                            /* with the first byte (pipe.h) */
        a->pos  = p->scritti;
        a->dopo = NULL;
        if (p->all_coda) p->all_coda->dopo = a; else p->all_testa = a;
        p->all_coda = a;
    }
    p->scritti += messi;
    p->quanti  += messi;

    attese_sveglia_locked(&p->att_lettori);     /* sono arrivati dati */
    if (messi) asinc_evento_locked(AS_PIPE_DATI, (uint32_t)h);
    interrupts_enable();

    return (int32_t)messi;
}
