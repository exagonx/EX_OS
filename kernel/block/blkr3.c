/* =============================================================================
 * kernel/block/blkr3.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * UN DISCO SERVITO DA UN PROCESSO — l'attuazione. Il progetto, e soprattutto
 * il PERCHE', stanno in kernel/include/blkr3.h: qui c'e' il meccanismo.
 *
 * -----------------------------------------------------------------------------
 * ! IL GIRO, IN OTTO PASSI
 *
 *   1. un processo qualunque legge un file;  il VFS chiede un settore
 *   2. blk_read vede un dispositivo di tipo RING3 e chiama qui
 *   3. si prende la casella della richiesta (una per dispositivo)
 *   4. si sveglia il servente, se dormiva dentro blkr3_attendi()
 *   5. il chiamante DORME sul dispositivo — non sulla propria mailbox
 *   6. il servente fa il suo lavoro e chiama blkr3_risposta()
 *   7. il chiamante si sveglia, si porta via i settori, libera la casella
 *   8. chi era in coda per la casella se ne accorge al tick dopo
 *
 * -----------------------------------------------------------------------------
 * ! LA CODA PER LA CASELLA NON E' UNA CODA, ED E' VOLUTO
 *
 * Chi trova la casella occupata non si registra da nessuna parte: dorme un
 * tick e riguarda. E' lo stesso ripiego di poll_registra() in
 * syscall_impl.c — «chi non ha trovato posto si ricontrolla al tick dopo» —
 * e la ragione e' la stessa: tenere una lista di attesa vuol dire tenerla
 * anche quando un processo muore mentre e' in lista, e quel caso si sbaglia
 * molto piu' facilmente di un risveglio ogni dieci millisecondi.
 *
 * La contesa vera e' rara: le richieste a un disco arrivano in fila da un
 * filesystem, non in parallelo da mille processi.
 *
 * -----------------------------------------------------------------------------
 * ! GLI INTERRUPT SI SPENGONO A MANO, E QUI NON C'E' IL CONTATORE
 *
 * interrupts_disable()/enable() in questo kernel sono cli/sti grezzi (vedi la
 * nota in kernel/include/pipe.h): non si annidano. Ogni funzione di questo
 * file entra e esce dalla sezione critica in un posto solo, e sched_block()
 * riabilita le interruzioni da se' al risveglio — per questo dopo ogni
 * sched_block() si rispegne prima di riguardare lo stato.
 * ============================================================================= */

#include "kernel.h"
#include "blk.h"
#include "blkr3.h"
#include "sched.h"
#include "syscall.h"   /* gli errno del kernel stanno li' */
#include "posti.h"     /* the table grows (voce 35) */
#include "paging.h"    /* the physical window: the area's pages (0.393) */
#include "pmm.h"
#include "shm.h"


/* Lo stato della casella. */
#define CASELLA_LIBERA   0
#define CASELLA_PRONTA   1   /* c'e' una richiesta, il servente non l'ha presa */
#define CASELLA_IN_CORSO 2   /* il servente ce l'ha in mano */
#define CASELLA_SERVITA  3   /* la risposta c'e', il chiamante deve prenderla */

typedef struct {
    uint8_t  usato;
    uint32_t pid;             /* il servente */
    int      blkdev;          /* indice nello strato a blocchi */

    uint8_t  stato;           /* CASELLA_* */
    uint32_t op;
    uint64_t lba;
    uint32_t n;               /* settori */
    uint32_t pid_chiamante;
    int      esito;
    uint32_t dorme;           /* the server asleep in blkr3_attendi, 0 = none */
    uint8_t  dati[BLKR3_BYTE_MAX];
    /* (0.393, voce 181 step 2) the device's AREA, see BLKR3_AREA in
     * syscall.h: the frames of a shared zone the server maps at area_virt,
     * each with one owner more held here (they outlive an ejection and the
     * server's death); NULL = the old way through dati[] */
    uint32_t *area;
    uint32_t  area_pagine;
    uint32_t  area_virt;
    uint32_t  area_pid;       /* the server that maps it */
    uint8_t   via_area;       /* this request's sectors are in the area */
} R3Dev;

/* the zones' names: "blkr3-" and a counter (SHM_NOME_LEN 16) */
#define AREA_PREFISSO  "blkr3-"
static uint32_t g_area_num;

/* No ceiling (voce 35, it was 8): pointers to slots that double, posti.h.
 * Who sleeps in blkr3_attendi() is R3Dev.dorme, to wake it without a search. */
static R3Dev **volatile g_r3;
static volatile int     g_r3_n;
POSTI_CRESCI(r3_cresci, R3Dev, g_r3, g_r3_n, 8)

static void copia(uint8_t *dst, const uint8_t *src, uint32_t n)
{
    uint32_t k;
    for (k = 0; k < n; k++) dst[k] = src[k];
}

/* The area's bytes from or to a kernel buffer, page by page through the
 * physical window (frames past the kernel's map at 32 bit too). The window
 * turns interrupts off and puts them back as they were. */
static void area_copia(const R3Dev *d, uint8_t *buf, uint32_t byte, int verso_area)
{
    uint32_t fatti = 0;

    while (fatti < byte) {
        uint32_t q = byte - fatti;
        uint8_t *f;

        if (q > PAGE_SIZE) q = PAGE_SIZE;
        f = (uint8_t *)paging_finestra_apri(d->area[fatti / PAGE_SIZE]);
        if (verso_area) copia(f, buf + fatti, q);
        else            copia(buf + fatti, f, q);
        paging_finestra_chiudi();
        fatti += q;
    }
}

/* The kernel's hold on an area goes (interrupts off or on: pmm only). */
static void area_lascia(R3Dev *d)
{
    uint32_t *a = d->area, n = d->area_pagine, i;

    d->area = NULL;
    d->area_pagine = 0;
    d->area_virt = 0;
    d->area_pid = 0;
    d->via_area = 0;
    if (a == NULL) return;
    for (i = 0; i < n; i++) pmm_free_page(a[i]);
    kfree(a);
}

/* sectors one round can carry: the area's, or dati[]'s */
static uint32_t giro_max(const R3Dev *d)
{
    uint32_t s = d->area != NULL ? d->area_pagine * (PAGE_SIZE / 512) : 0;

    return s > BLKR3_SETTORI_MAX ? s : BLKR3_SETTORI_MAX;
}

/* Il dispositivo servito da `pid` che ha una richiesta nello stato voluto.
 * A interruzioni spente. */
static R3Dev *cerca_per_pid(uint32_t pid, int stato)
{
    int i;
    for (i = 0; i < g_r3_n; i++) {
        if (!g_r3[i]->usato || g_r3[i]->pid != pid) continue;
        if (stato < 0 || g_r3[i]->stato == (uint8_t)stato) return g_r3[i];
    }
    return NULL;
}

static R3Dev *da_blkdev(int blkdev)
{
    int i;
    for (i = 0; i < g_r3_n; i++)
        if (g_r3[i]->usato && g_r3[i]->blkdev == blkdev) return g_r3[i];
    return NULL;
}

/* -----------------------------------------------------------------------------
 * Offrire un dispositivo
 * --------------------------------------------------------------------------- */

int blkr3_offri(uint32_t pid, const char *nome, uint64_t settori,
                uint32_t byte_settore, int sola_lettura)
{
    int i, blkdev;

    /* ! SOLO SETTORI DA 512. Tutto il resto del kernel — la cache di blk.c, i
     * filesystem, la tabella delle partizioni — e' scritto su questa misura, e
     * accettare qui un numero diverso vorrebbe dire scoprirlo molto piu' in
     * basso, dove il rimedio non c'e'. Una chiavetta da 4096 byte per settore
     * si presenta con la traduzione gia' fatta dal suo driver. */
    if (byte_settore != 512) return -EINVAL;
    if (settori == 0)        return -EINVAL;
    if (nome == NULL)        return -EINVAL;

    for (i = 0; i < g_r3_n; i++) if (!g_r3[i]->usato) break;
    if (i == g_r3_n && r3_cresci() != 0) return -ENOMEM;

    blkdev = blk_registra_ring3(nome, settori, sola_lettura);
    if (blkdev < 0) return blkdev;

    g_r3[i]->usato   = 1;
    g_r3[i]->pid     = pid;
    g_r3[i]->blkdev  = blkdev;
    g_r3[i]->stato   = CASELLA_LIBERA;
    g_r3[i]->dorme      = 0;

    klog(LOG_INFO, "BLKR3: '%s' offerto dal PID %u, %u settori",
         nome, pid, (uint32_t)settori);
    return blkdev;
}

/* -----------------------------------------------------------------------------
 * Il lato del CHIAMANTE — chi sta leggendo un file
 * --------------------------------------------------------------------------- */

/* Un giro solo: at most what the area or dati[] holds; *fatti says how many
 * went. Rende 0 o -errno. */
static int un_giro(R3Dev *d, uint32_t op, uint64_t lba, uint32_t n,
                   const uint8_t *scrivi, uint8_t *leggi, uint32_t *fatti)
{
    Process *me = proc_get_current();
    uint32_t scadenza;
    int      esito;

    if (me == NULL) return -EIO;

    /* ! IL SERVENTE NON PUO' ESSERE ANCHE IL CHIAMANTE. Un driver che apre un
     * file sul proprio dispositivo aspetterebbe la risposta che deve dare lui:
     * si fermerebbe per sempre, e il sintomo sarebbe «la macchina si e'
     * piantata montando la chiavetta». E' un errore di chi scrive il driver, e
     * va detto. */
    if (me->pid == d->pid) {
        klog(LOG_ERROR, "BLKR3: il PID %u legge il dispositivo che serve lui "
             "stesso: si aspetterebbe per sempre", me->pid);
        return -EDEADLK;
    }

    /* ! IL SERVENTE MORTO SI RICONOSCE SUBITO, NON DOPO CINQUE SECONDI.
     *
     * blkr3_processo_morto() la chiama proc_reap_zombie(), cioe' quando il
     * PADRE raccoglie il figlio — e un driver lanciato in secondo piano da una
     * shell che sta facendo altro puo' restare zombie per parecchio. In quella
     * finestra ogni richiesta aspettava la scadenza intera: dieci secondi per
     * due settori, su un dispositivo che non c'e' piu'.
     *
     * Visto succedere il 9 settembre 2026 nella prova di -vita: due
     * «non ha risposto in 5000 ms» di fila prima che la morte venisse
     * registrata. Il ritardo era corretto e inutile — il servente era gia'
     * andato, e si poteva saperlo guardando. */
    {
        Process *serv = proc_get_by_pid(d->pid);
        if (serv == NULL || serv->state == PROC_ZOMBIE ||
            serv->state == PROC_UNUSED)
            return -EIO;
    }

    scadenza = g_ticks + (BLKR3_SCADENZA_MS / 10);

    interrupts_disable();

    /* Passo 3: la casella. Chi la trova occupata riguarda al tick dopo. */
    while (d->stato != CASELLA_LIBERA) {
        /* ! THE CALLER DIED IN THE MIDDLE (analisi voce 51): only it gave the
         * box back, and everybody else got EIO after 5 s on every read until
         * the stick was pulled. A request not taken yet, or answered and
         * never collected, is freed; IN_CORSO is left alone, the server is
         * writing into d->dati and its answer frees it on the next look. */
        if (d->stato == CASELLA_PRONTA || d->stato == CASELLA_SERVITA) {
            Process *c = proc_get_by_pid(d->pid_chiamante);

            if (c == NULL || c->state == PROC_ZOMBIE || c->state == PROC_UNUSED) {
                d->stato = CASELLA_LIBERA;
                break;
            }
        }
        if ((int32_t)(g_ticks - scadenza) >= 0 || !d->usato) { interrupts_enable(); return -EIO; }
        me->block_until = g_ticks + 1;
        sched_block(PROC_BLOCKED);
        interrupts_disable();
    }

    /* ! WHAT FITS IS DECIDED HERE, with the box held: the area may have come
     * since the caller looked (it never goes while its server lives) */
    if (n > giro_max(d)) n = giro_max(d);
    *fatti           = n;
    d->op            = op;
    d->lba           = lba;
    d->n             = n;
    d->pid_chiamante = me->pid;
    d->esito         = -EIO;
    d->via_area      = d->area != NULL;
    if (op == BLKR3_SCRIVI && scrivi != NULL) {
        if (d->via_area) area_copia(d, (uint8_t *)scrivi, n * 512, 1);
        else             copia(d->dati, scrivi, n * 512);
    }
    d->stato = CASELLA_PRONTA;

    /* Passo 4: il servente, se dormiva. */
    {
        if (d->dorme != 0) { sched_unblock_locked(d->dorme); d->dorme = 0; }
    }

    /* Passo 5: si dorme finche' la risposta non c'e'. La sveglia arriva da
     * blkr3_risposta(); la scadenza serve al caso in cui non arrivi mai. */
    while (d->stato != CASELLA_SERVITA) {
        if (!d->usato) { interrupts_enable(); return -EIO; }
        if ((int32_t)(g_ticks - scadenza) >= 0) {
            klog(LOG_ERROR, "BLKR3: il PID %u non ha risposto in %d ms",
                 d->pid, BLKR3_SCADENZA_MS);
            d->stato = CASELLA_LIBERA;
            interrupts_enable();
            return -EIO;
        }
        me->block_until = scadenza;
        sched_block(PROC_BLOCKED);
        interrupts_disable();
    }

    /* Passo 7 */
    esito = d->esito;
    if (esito == 0 && op == BLKR3_LEGGI && leggi != NULL) {
        /* ! the area may have gone meanwhile (ejected: the answer is -EIO,
         * never 0), so via_area and the area are looked at together */
        if (d->via_area && d->area != NULL) area_copia(d, leggi, n * 512, 0);
        else if (!d->via_area)              copia(leggi, d->dati, n * 512);
        else                                esito = -EIO;
    }
    d->stato = CASELLA_LIBERA;

    interrupts_enable();
    return esito;
}

/* Spezza una richiesta lunga in giri: as big as the device's area, or
 * BLKR3_SETTORI_MAX for a driver with a buffer of its own. */
static int spezza(int i, uint32_t op, uint64_t lba, uint32_t n,
                  const uint8_t *scrivi, uint8_t *leggi)
{
    R3Dev *d = da_blkdev(i);
    uint32_t fatti = 0;

    if (d == NULL) return -ENODEV;

    while (fatti < n) {
        uint32_t q = 0;
        int      r;

        r = un_giro(d, op, lba + fatti, n - fatti,
                    scrivi ? scrivi + fatti * 512 : NULL,
                    leggi  ? leggi  + fatti * 512 : NULL, &q);
        if (r != 0) return r;
        if (q == 0) return -EIO;
        fatti += q;
    }
    return 0;
}

int blkr3_read(int i, uint64_t lba, uint32_t n, void *buf)
{
    return spezza(i, BLKR3_LEGGI, lba, n, NULL, (uint8_t *)buf);
}

int blkr3_write(int i, uint64_t lba, uint32_t n, const void *buf)
{
    return spezza(i, BLKR3_SCRIVI, lba, n, (const uint8_t *)buf, NULL);
}

int blkr3_flush(int i)
{
    R3Dev   *d = da_blkdev(i);
    uint32_t q;

    if (d == NULL) return -ENODEV;
    return un_giro(d, BLKR3_SVUOTA, 0, 0, NULL, NULL, &q);
}

/* -----------------------------------------------------------------------------
 * Il lato del SERVENTE — il driver in ring 3
 * --------------------------------------------------------------------------- */

int blkr3_attendi(uint32_t pid, uint32_t *op, uint64_t *lba, uint32_t *n,
                  uint32_t *quale, uint32_t scadenza_ms)
{
    Process *me = proc_get_current();
    R3Dev   *d;
    uint32_t scadenza;
    int      i;

    if (me == NULL || me->pid != pid) return -EPERM;
    if (cerca_per_pid(pid, -1) == NULL) return -ENODEV;

    scadenza = (scadenza_ms == 0) ? 0 : g_ticks + (scadenza_ms / 10);

    interrupts_disable();

    for (;;) {
        d = cerca_per_pid(pid, CASELLA_PRONTA);
        if (d != NULL) break;

        if (cerca_per_pid(pid, -1) == NULL) { interrupts_enable(); return -ENODEV; }
        if (scadenza != 0 && (int32_t)(g_ticks - scadenza) >= 0) {
            interrupts_enable();
            return -ETIMEDOUT;
        }

        /* ! CI SI DICHIARA ADDORMENTATI PRIMA DI DORMIRE, non dopo: fra le due
         * cose ci puo' entrare una richiesta, e un servente che si segna dopo
         * si perderebbe proprio la sveglia di quella. */
        for (i = 0; i < g_r3_n; i++)
            if (g_r3[i]->usato && g_r3[i]->pid == pid) g_r3[i]->dorme = pid;

        me->block_until = scadenza;
        sched_block(PROC_BLOCKED);
        interrupts_disable();

        for (i = 0; i < g_r3_n; i++)
            if (g_r3[i]->usato && g_r3[i]->pid == pid) g_r3[i]->dorme = 0;

        if (proc_interrotto()) { interrupts_enable(); return -EINTR; }
    }

    d->stato = CASELLA_IN_CORSO;
    *op    = d->op;
    *lba   = d->lba;
    *n     = d->n;
    *quale = (uint32_t)d->blkdev;

    interrupts_enable();
    return 0;
}

void *blkr3_dati(uint32_t pid, uint32_t *max)
{
    R3Dev *d;

    interrupts_disable();
    d = cerca_per_pid(pid, CASELLA_IN_CORSO);
    interrupts_enable();

    if (d == NULL) return NULL;
    if (max != NULL) *max = BLKR3_BYTE_MAX;
    return d->dati;
}

uint32_t blkr3_op_in_corso(uint32_t pid)
{
    R3Dev *d;
    uint32_t op;

    interrupts_disable();
    d  = cerca_per_pid(pid, CASELLA_IN_CORSO);
    op = (d != NULL) ? d->op : 0;
    interrupts_enable();

    return op;
}

/* the sectors the kernel asked for, not those the server says (voce 50) */
uint32_t blkr3_n_in_corso(uint32_t pid)
{
    R3Dev   *d;
    uint32_t n;

    interrupts_disable();
    d = cerca_per_pid(pid, CASELLA_IN_CORSO);
    n = (d != NULL) ? d->n : 0;
    interrupts_enable();

    return n;
}

int blkr3_in_corso(uint32_t pid, int *via_area, uint32_t *area_virt,
                   uint32_t *area_byte)
{
    R3Dev *d;
    int    rc = -ENOENT;

    interrupts_disable();
    d = cerca_per_pid(pid, CASELLA_IN_CORSO);
    if (d != NULL) {
        if (via_area)  *via_area  = d->via_area && d->area != NULL;
        if (area_virt) *area_virt = d->area != NULL ? d->area_virt : 0;
        if (area_byte) *area_byte = d->area != NULL ? d->area_pagine * PAGE_SIZE : 0;
        rc = 0;
    }
    interrupts_enable();
    return rc;
}

/* -----------------------------------------------------------------------------
 * THE AREA (0.393, voce 181 step 2). Up to 0.392 every request carried at
 * most 8 sectors through dati[] and was copied twice: the caller's buffer
 * into dati[], dati[] into the driver's buffer at blk_attendi (and back the
 * same way). A driver that asks for an area gets a shared zone per device:
 * the caller copies straight into its pages and the driver works in place,
 * one copy and requests as big as the zone.
 *
 * ! A SHARED ZONE, NOT KERNEL MEMORY MAPPED IN: fork shares it, exit and exec
 * unmap it, with the page counts shm.c already keeps. The kernel's own count
 * on each page (shm_tieni_pagine) is why an ejection or the server's death
 * can never leave the caller copying into a page given to someone else.
 * --------------------------------------------------------------------------- */
int blkr3_area_prepara(struct Process *proc, uint32_t byte, uint32_t riusa)
{
    uint32_t *a = NULL, pagine = 0, virt = 0, dato = 0, i;
    R3Dev    *d;
    int       rc, k;
    char      nome[16];

    if (proc == NULL) return -ESRCH;
    interrupts_disable();
    d = cerca_per_pid(proc->pid, CASELLA_IN_CORSO);
    if (d != NULL && d->area != NULL) {
        /* already there: still where the server has it? (an exec takes it) */
        int ok = d->area_pid == proc->pid &&
                 paging_get_physical(proc->page_directory, d->area_virt) == (paddr_t)d->area[0];

        interrupts_enable();
        return ok ? 0 : -ENXIO;
    }
    interrupts_enable();
    if (d == NULL) return -ENOENT;

    byte = ALIGN_UP(byte < BLKR3_BYTE_MAX ? BLKR3_BYTE_MAX : byte, PAGE_SIZE);

    /* the zone of an ejected device, if the driver passes it back and no
     * live device of its uses it (a stick pulled and plugged again) */
    if (riusa != 0) {
        int usata = 0;

        interrupts_disable();
        for (k = 0; k < g_r3_n; k++)
            if (g_r3[k]->usato && g_r3[k]->area != NULL && g_r3[k]->area_pid == proc->pid &&
                g_r3[k]->area_virt == riusa) usata = 1;
        interrupts_enable();
        if (!usata && shm_tieni_pagine(proc, riusa, AREA_PREFISSO, &a, &pagine) == 0) {
            if (pagine * PAGE_SIZE >= byte) virt = riusa;
            else { for (i = 0; i < pagine; i++) pmm_free_page(a[i]); kfree(a); a = NULL; }
        }
    }
    if (a == NULL) {
        uint32_t num = __sync_add_and_fetch(&g_area_num, 1u);

        for (k = 0; AREA_PREFISSO[k] != '\0'; k++) nome[k] = AREA_PREFISSO[k];
        for (i = 0; i < 8; i++) nome[k + i] = "0123456789abcdef"[(num >> (28 - 4 * i)) & 15u];
        nome[k + 8] = '\0';
        rc = shm_apri(proc, nome, byte, SHM_CREA | SHM_ESCL | (0600u << 16), &virt, &dato);
        if (rc != 0) return rc;
        rc = shm_tieni_pagine(proc, virt, AREA_PREFISSO, &a, &pagine);
        if (rc != 0) { shm_chiudi(proc, virt); return rc; }
    }

    interrupts_disable();
    /* ! THE BOX AGAIN: shm_apri may sleep, and the caller may have given up
     * (5 s) or the device been ejected meanwhile */
    if (cerca_per_pid(proc->pid, CASELLA_IN_CORSO) != d || d->area != NULL) {
        interrupts_enable();
        for (i = 0; i < pagine; i++) pmm_free_page(a[i]);
        kfree(a);
        return -EIO;
    }
    d->area        = a;
    d->area_pagine = pagine;
    d->area_virt   = virt;
    d->area_pid    = proc->pid;
    interrupts_enable();
    klog(LOG_INFO, "BLKR3: PID %u, disco %d: area di %u KB a 0x%08x",
         proc->pid, d->blkdev, pagine * (PAGE_SIZE / 1024), virt);
    return 0;
}

int blkr3_risposta(uint32_t pid, int esito)
{
    R3Dev *d;

    interrupts_disable();

    d = cerca_per_pid(pid, CASELLA_IN_CORSO);
    if (d == NULL) { interrupts_enable(); return -ENOENT; }

    d->esito = esito;
    d->stato = CASELLA_SERVITA;
    if (d->pid_chiamante != 0) sched_unblock_locked(d->pid_chiamante);

    interrupts_enable();
    return 0;
}

/* -----------------------------------------------------------------------------
 * Il servente muore
 *
 * ! E' IL CASO CHE GIUSTIFICA META' DI QUESTO FILE. Un driver USB si schianta,
 * o qualcuno lo termina, e chi stava leggendo un file su quella chiavetta
 * dorme aspettando una risposta che non arrivera' mai. Qui si sveglia con
 * -EIO, e il dispositivo sparisce dallo strato a blocchi.
 * --------------------------------------------------------------------------- */

/* -----------------------------------------------------------------------------
 * L'ESPULSIONE: come la morte del servente, ma per un dispositivo solo e senza
 * che nessuno muoia.
 *
 * ! SERVE PERCHE' UNA CHIAVETTA SI TOGLIE, E OGGI NON C'ERA MODO DI DIRLO. Il
 * driver che serve un disco sta fermo dentro blkr3_attendi() e non guarda piu'
 * le porte: finche' quel dispositivo esiste, sfilare la chiavetta vuol dire
 * lasciare un /USB/DRIVE0 che risponde errore, e reinfilarla non produce
 * niente perche' nessuno sta guardando. Ritirando il dispositivo, l'attesa del
 * servente rende -ENODEV e il driver torna al suo ciclo delle porte — dove
 * «porta tornata vuota» e «porta riempita» le sa gia' distinguere.
 *
 * ! CHI LO TIENE MONTATO LO IMPEDISCE, e non e' questa funzione a saperlo: e'
 * blk_ritira() che, se il dispositivo e' in uso, lo lascia li' GUASTO invece di
 * liberarlo. Percio' chi chiama (sys_blk_espelli) guarda blk_occupato() prima,
 * e chi deve smontare smonta.
 *
 * Rende 0, oppure -ENODEV se quell'indice non e' servito da nessun processo.
 * --------------------------------------------------------------------------- */
int blkr3_espelli(int blkdev)
{
    int i, trovato = 0;

    interrupts_disable();

    for (i = 0; i < g_r3_n; i++) {
        if (!g_r3[i]->usato || g_r3[i]->blkdev != blkdev) continue;

        klog(LOG_INFO, "BLKR3: '%d' espulso: il servente %u torna libero",
             blkdev, g_r3[i]->pid);

        /* Una richiesta in mano al servente non avra' mai risposta: chi
         * aspettava va svegliato, o resta li' per sempre. */
        if (g_r3[i]->stato != CASELLA_LIBERA && g_r3[i]->pid_chiamante != 0) {
            g_r3[i]->esito = -EIO;
            g_r3[i]->stato = CASELLA_SERVITA;
            sched_unblock_locked(g_r3[i]->pid_chiamante);
        }

        /* ! PRIMA SI TOGLIE, POI SI SVEGLIA. Il servente, appena sveglio,
         * chiede «esisto ancora?»: se lo slot fosse ancora suo tornerebbe a
         * dormire senza accorgersi di niente. */
        g_r3[i]->usato = 0;
        if (g_r3[i]->dorme != 0) { sched_unblock_locked(g_r3[i]->dorme); g_r3[i]->dorme = 0; }
        area_lascia(g_r3[i]);       /* the server keeps its mapping (0.393) */

        blk_ritira(blkdev);
        trovato = 1;
        break;
    }

    interrupts_enable();
    return trovato ? 0 : -ENODEV;
}

void blkr3_processo_morto(uint32_t pid)
{
    int i;

    /* La sezione critica se la prende questa funzione, come fa
     * ipc_cleanup_process() nello stesso punto della morte di un processo:
     * proc_reap_zombie() gira a interruzioni accese. */
    interrupts_disable();

    for (i = 0; i < g_r3_n; i++) {
        /* the dead one was a CALLER: its request not taken yet, or its
         * answer, gives the box back (voce 51) */
        if (g_r3[i]->usato && g_r3[i]->pid != pid && g_r3[i]->pid_chiamante == pid &&
            (g_r3[i]->stato == CASELLA_PRONTA || g_r3[i]->stato == CASELLA_SERVITA)) {
            g_r3[i]->stato         = CASELLA_LIBERA;
            g_r3[i]->pid_chiamante = 0;
        }
        if (!g_r3[i]->usato || g_r3[i]->pid != pid) continue;

        klog(LOG_WARN, "BLKR3: il PID %u e' morto: il suo disco sparisce", pid);

        if (g_r3[i]->stato != CASELLA_LIBERA && g_r3[i]->pid_chiamante != 0) {
            g_r3[i]->esito = -EIO;
            g_r3[i]->stato = CASELLA_SERVITA;
            sched_unblock_locked(g_r3[i]->pid_chiamante);
        }

        blk_ritira(g_r3[i]->blkdev);
        g_r3[i]->usato = 0;
        g_r3[i]->dorme    = 0;
        area_lascia(g_r3[i]);
    }

    interrupts_enable();
}
