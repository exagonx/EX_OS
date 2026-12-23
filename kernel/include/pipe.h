/* =============================================================================
 * kernel/include/pipe.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Le pipe — un tubo di byte fra due processi.
 *
 * COS'E' UNA PIPE, ridotta all'osso: un buffer circolare in memoria del
 * kernel, con due estremita' che sono due file descriptor. Chi scrive
 * dalla parte giusta riempie, chi legge dall'altra svuota, e le due cose
 * possono avvenire in processi diversi.
 *
 * -----------------------------------------------------------------------------
 * ! LE TRE REGOLE CHE FANNO FUNZIONARE UNA PIPE, e che sono tutte
 * situazioni di CONFINE — nessuna riguarda il caso normale:
 *
 *   1. LEGGERE DA UNA PIPE VUOTA CON ANCORA UNO SCRITTORE VIVO
 *      significa ASPETTARE, non "zero byte". Ritornare 0 vorrebbe dire
 *      "fine dei dati", e chi legge chiuderebbe convinto di aver finito
 *      mentre l'altro non ha ancora scritto.
 *
 *   2. LEGGERE DA UNA PIPE VUOTA SENZA PIU' SCRITTORI significa fine dei
 *      dati, e li' 0 e' la risposta giusta. La differenza fra i due casi
 *      e' tutta nel CONTEGGIO DEGLI SCRITTORI: senza quel contatore una
 *      pipe non e' distinguibile da un blocco eterno.
 *
 *   3. SCRIVERE SU UNA PIPE SENZA PIU' LETTORI e' un errore (EPIPE), non
 *      un'attesa: nessuno leggera' mai quei byte. Su Unix arriva anche
 *      SIGPIPE, che EX-OS non ha — quindi qui si vede solo il -EPIPE, e
 *      chi non controlla il valore di ritorno di write() non se ne
 *      accorge. E' un limite noto e dichiarato.
 *
 * -----------------------------------------------------------------------------
 * ! 64 KB, AS ON LINUX, SINCE 0.409 (listabug K4): it was 4, on purpose, "to
 * show at once that the reader does not keep up". What it showed was programs
 * asleep for ever: whoever writes more than the ring into a pipe and reads it
 * afterwards by itself. The memory comes in pages, when bytes are there.
 *
 * ! POSIX'S ATOMICITY, SINCE 0.388 (D29): a write of up to PIPE_BUF bytes
 * (4096) waits until it fits whole, so it never mixes with another
 * writer's - with fork, threads and make -j several writers on one pipe are
 * the normal case. And a blocking write() goes on until all is written, as
 * Linux: until 0.387 it returned what fitted, and a program writing 1000
 * bytes into a full pipe read 96 as an error (tools/prova_fifo.sh).
 * ============================================================================= */

#ifndef PIPE_H
#define PIPE_H

#include "kernel.h"

#define PIPE_BUF        4096u   /* a write up to here never mixes with another's */
#define PIPE_DIM        65536u  /* byte nel buffer circolare */
#define PIPE_PAG        4096u   /* a piece of it (pipe.c) */
#define PIPE_PAGINE     (PIPE_DIM / PIPE_PAG)
/* PIPE_MAX (16 in the whole system) is gone since kernel 0.282: see pipe.c */
/* The bounce buffer on the kernel's stack (128 KB per process): the program's
 * memory is never touched with interrupts off, nor the ring with them on. A
 * bigger read or write goes round it more than once. */
#define PIPE_TRANCHE    PIPE_BUF

/* Handle di pipe: un indice nella tabella, o < 0 se non valido. */
int  pipe_crea(void);
/* a named FIFO's end (0.388): the pipe of the file `ident`, made at the first
 * open; waits as Linux's open() of a FIFO; the handle or -ENXIO/-EINTR */
#define PIPE_FIFO_R  0
#define PIPE_FIFO_W  1
#define PIPE_FIFO_RW 2
int32_t pipe_fifo_apri(uint32_t ident, int modo, int nonblocca);

/* Contatori delle estremita'. Chi duplica un descrittore che punta a una
 * pipe DEVE incrementare, chi lo chiude DEVE decrementare: e' il conteggio
 * su cui si regge la distinzione fra "aspetta" e "fine dei dati". */
void pipe_apri_lettore(int h);
void pipe_apri_scrittore(int h);
void pipe_chiudi_lettore(int h);
void pipe_chiudi_scrittore(int h);

/* ! LE VARIANTI _locked PRESUPPONGONO CHE IL CHIAMANTE ABBIA GIA' `cli`.
 *
 * interrupts_disable()/enable() in questo kernel sono cli/sti grezzi,
 * senza contatore di annidamento: chiamare la versione pubblica da un
 * punto che e' gia' dentro una sezione critica farebbe `sti` troppo
 * presto, riaprendo gli interrupt a meta' di un'operazione non atomica.
 * E' la stessa ragione per cui esiste sched_unblock_locked().
 *
 * Le usa proc_exit()/proc_kill() (kernel/sched/sched.c), che girano
 * entrambe sotto cli. */
void pipe_chiudi_lettore_locked(int h);
void pipe_chiudi_scrittore_locked(int h);

/* Ritornano i byte trasferiti, 0 per fine dei dati (solo in lettura), o un
 * errno negativo. Bloccano il chiamante quando serve -- unless `nonblocca`
 * (the descriptor has O_NONBLOCK): then an empty pipe (with writers) or a
 * full one gives -EAGAIN instead of a wait (kernel 0.317). */
int32_t pipe_leggi(int h, void *buf, uint32_t n, int nonblocca);
int32_t pipe_scrivi(int h, const void *buf, uint32_t n, int nonblocca);

/* Quanti byte si possono leggere subito: serve a ioctl(FIONREAD) e alle
 * diagnostiche. */
int32_t pipe_disponibili(int h);

/* =============================================================================
 * PER poll() — guardare senza leggere, e mettersi in attesa senza bloccarsi
 *
 * Una lettura o una scrittura decidono da sole se bloccare. poll() no: deve
 * guardare N sorgenti, e bloccarsi UNA volta sola su tutte insieme. Servono
 * quindi due cose che il resto di questo file non ha mai avuto bisogno di
 * esporre — lo stato senza consumarlo, e la registrazione senza il blocco.
 *
 * ! SONO TUTTE `_locked`: poll() chiama con gli interrupt gia' disabilitati,
 * perche' fra il «non c'e' niente» e il `sched_block()` non ci puo' stare
 * niente — e' la race del risveglio perduto documentata in testa a pipe.c.
 * Una variante che facesse `sti` da sola riaprirebbe esattamente quella
 * finestra, e la riaprirebbe su N sorgenti invece che su una.
 * ========================================================================== */

/* Stato senza consumare niente. Rende 0, o -EBADF se l'handle non e' valido.
 * Ogni puntatore di uscita puo' essere NULL. */
int32_t pipe_stato_locked(int h, uint32_t *quanti, uint32_t *spazio,
                          uint32_t *lettori, uint32_t *scrittori);

/* shutdown() of a unix end (0.382). scrittura = 1: no more writes into h
 * (what is in it is still read, then the end of data; a write is EPIPE).
 * scrittura = 0: no more reads from h (a read is the end of data at once,
 * what is in it is dropped, a write into it is EPIPE). For everyone who
 * holds the pipe, as shutdown is of the socket and not of the descriptor.
 * pipe_stato_locked then says 0 writers or 0 readers. */
int32_t pipe_spegni(int h, int scrittura);

/* Si mette in coda come chi aspetta, SENZA bloccarsi. `per_lettura` sceglie
 * quale dei due slot.
 *
 * ! RENDE 0 SE LO SLOT ERA GIA' DI QUALCUN ALTRO, e chi chiama deve
 * guardarlo. C'e' un solo posto per lato — e' cosi' da sempre, una pipe ha un
 * lettore e uno scrittore per costruzione — quindi sovrascriverlo vorrebbe
 * dire rubare la sveglia a chi era li' prima: quello non verrebbe svegliato
 * mai piu'. Chi non ottiene il posto deve ripiegare su un'attesa a scadenza
 * breve, non fare finta di averlo. */
int pipe_attesa_registra_locked(int h, int per_lettura, uint32_t pid);

/* Toglie il proprio pid dallo slot, e SOLO il proprio: se nel frattempo la
 * sveglia e' arrivata, lo slot e' gia' stato azzerato da chi ha svegliato e
 * potrebbe appartenere a un altro. */
void pipe_attesa_togli_locked(int h, int per_lettura, uint32_t pid);

/* =============================================================================
 * ! WHAT TRAVELS WITH THE BYTES (0.358, voce 115: SCM_RIGHTS on a unix pair)
 *
 * An attachment is tied to the position of the first byte of the write that
 * carried it, and comes out with the read that takes that byte. A read never
 * goes past the next attachment: what was written before it and what was
 * written with it come out in two reads, as on Linux, so the receiver knows
 * which bytes the descriptors belong to. The pipe only keeps `dopo` and
 * `pos`; what follows the header is the caller's (syscall_impl.c: the
 * descriptors, their references already taken).
 *
 * ! NOBODY TO READ THEM = TO BE FREED, NOT FREED HERE: the reader closing
 * the pipe, or read() instead of recvmsg, leaves attachments nobody will
 * take. Freeing one closes descriptors, which takes the locks of pipes,
 * files and ptys: not from inside this lock. They go to one list, which
 * the caller empties with interrupts on (pipe_allegati_orfani).
 * ============================================================================= */
typedef struct PipeAllegato {
    struct PipeAllegato *dopo;
    uint32_t             pos;       /* bytes written to the pipe before it */
    uint32_t             n;         /* the caller's: how many follow */
    uint32_t             mani;      /* who is looking at it (pipe_sbircia) */
} PipeAllegato;

/* As pipe_scrivi; `a` (may be NULL) goes with the first byte. It is the
 * pipe's only if the return is > 0: on an error or EAGAIN it stays yours. */
int32_t pipe_scrivi_con(int h, const void *buf, uint32_t n, int nonblocca,
                        PipeAllegato *a);
/* As pipe_leggi; the attachment of the first byte read, if any, in *a (NULL
 * otherwise). With a == NULL it goes to the list of orphans. */
int32_t pipe_leggi_con(int h, void *buf, uint32_t n, int nonblocca,
                       PipeAllegato **a);
/* MSG_PEEK (0.409, listabug L12): the bytes stay in the pipe. The attachment
 * of the first one, if any, is in *a and stays there too, but IN HAND: copy
 * its descriptors, then pipe_allegato_molla. Whoever takes it for good must
 * pipe_allegato_aspetta first, or the looker copies what is already closed. */
int32_t pipe_sbircia(int h, void *buf, uint32_t n, int nonblocca, PipeAllegato **a);
void    pipe_allegato_molla(PipeAllegato *a);
void    pipe_allegato_aspetta(const PipeAllegato *a);
/* The attachments nobody can take any more, all at once (NULL if none). */
PipeAllegato *pipe_allegati_orfani(void);

#endif /* PIPE_H */
