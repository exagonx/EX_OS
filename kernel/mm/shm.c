/* =============================================================================
 * kernel/mm/shm.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2026 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Memoria condivisa fra processi. Il perche', la forma dell'interfaccia e cio'
 * che questo file NON fa stanno in kernel/include/shm.h: qui c'e' come.
 * ============================================================================= */

#include "shm.h"
#include "sched.h"
#include "gruppi.h"
#include "pmm.h"
#include "paging.h"
#include "kmalloc.h"
#include "syscall.h"    /* i codici di errore e la macro ERR, in un posto solo */
#include "vga.h"        /* vga_info_fb: il tetto di una zona e' lo schermo */

/* The zones, and the slots allocated (kernel 0.289): see SHM_ZONE_INIZIO. */
static ShmZonaK *g_zone = NULL;
static uint32_t  g_zone_posti = 0;

/* =============================================================================
 * ! ONE AT A TIME IN THE TABLE OF ZONES (kernel 0.289). The tables grow now,
 * and growing means copying into a new block and freeing the old one: a
 * process preempted while it walked the old table (a syscall runs with
 * interrupts on) would come back to freed memory. With fixed tables the same
 * gap could already give one free slot to two creators. Taken with a
 * compare-and-swap (there is SMP); whoever finds it taken gives up the CPU.
 * ============================================================================= */
static volatile uint32_t g_shm_occupato = 0;

/* the holder's pid (0xFFFFFFFF outside a process), so a dead one can be
 * told from a busy one (analisi_kernel voce 6, step 1) */
static void shm_prendi(void)
{
    Process *p  = proc_get_current();
    uint32_t io = p ? p->pid : 0xFFFFFFFFu;

    while (!__sync_bool_compare_and_swap(&g_shm_occupato, 0u, io)) {
        uint32_t chi = g_shm_occupato;
        Process *d;

        if (chi != 0 && chi != 0xFFFFFFFFu &&
            ((d = proc_get_by_pid(chi)) == NULL || d->state == PROC_ZOMBIE) &&
            __sync_bool_compare_and_swap(&g_shm_occupato, chi, io)) {
            klog(LOG_ERROR, "SHM: lock held by dead pid %u: taken over", chi);
            return;
        }
        sched_yield();
    }
}

static void shm_lascia(void)
{
    __sync_synchronize();
    g_shm_occupato = 0;
}

/* Doubles a table of `byte_voce`-byte entries: the new part zeroed, the old
 * block freed. 0 = done. */
static int tabella_cresci(void **tab, uint32_t *posti, uint32_t inizio,
                          uint32_t byte_voce)
{
    uint32_t nuovi = *posti ? *posti * 2u : inizio;
    uint8_t *n = (uint8_t *)kmalloc(nuovi * byte_voce);
    uint32_t i;

    if (n == NULL) return -1;
    for (i = 0; i < nuovi * byte_voce; i++) n[i] = 0;
    if (*tab) {
        const uint8_t *v = (const uint8_t *)*tab;
        for (i = 0; i < *posti * byte_voce; i++) n[i] = v[i];
        kfree(*tab);
    }
    *tab   = n;
    *posti = nuovi;
    return 0;
}

/* -----------------------------------------------------------------------------
 * Nomi
 * --------------------------------------------------------------------------- */
static int nome_uguale(const char *a, const char *b)
{
    uint32_t i;
    for (i = 0; i < SHM_NOME_LEN; i++) {
        if (a[i] != b[i]) return 0;
        if (a[i] == '\0') return 1;
    }
    return 1;
}

/* Rende la lunghezza, o 0 se il nome non e' utilizzabile. */
static uint32_t nome_valido(const char *n)
{
    uint32_t i;

    if (n == NULL || n[0] == '\0') return 0;

    for (i = 0; i < SHM_NOME_LEN; i++) {
        if (n[i] == '\0') return i;
        /* Niente caratteri di controllo: un nome che contiene un ritorno a
         * capo esce nei log spezzando la riga, e diventa un modo di scrivere
         * righe di log false. */
        if ((unsigned char)n[i] < 0x20) return 0;
    }
    return 0;                       /* non terminato entro SHM_NOME_LEN */
}

static int32_t cerca_nome(const char *nome)
{
    uint32_t i;
    for (i = 0; i < g_zone_posti; i++)
        if (g_zone[i].proc > 0 && nome_uguale(g_zone[i].nome, nome))
            return (int32_t)i;
    return -1;
}

/* -----------------------------------------------------------------------------
 * Creazione e distruzione di una zona
 * --------------------------------------------------------------------------- */

/* ! LE PAGINE SI AZZERANO, e non e' cortesia. Una pagina appena tolta al PMM
 * contiene quello che ci aveva scritto il processo di prima: consegnarla a due
 * processi che si parlano vuol dire consegnare loro i resti di un terzo. */
static int32_t zona_crea(uint32_t idx, const char *nome, uint32_t pagine)
{
    ShmZonaK *z = &g_zone[idx];
    uint32_t  i;

    z->fisico = (uint32_t *)kmalloc(pagine * sizeof(uint32_t));
    if (z->fisico == NULL) return ERR(ENOMEM);

    for (i = 0; i < pagine; i++) {
        uint32_t f = pmm_alloc_page();
        if (f == 0) {
            uint32_t j;
            for (j = 0; j < i; j++) pmm_free_page(z->fisico[j]);
            kfree(z->fisico);
            z->fisico = NULL;
            return ERR(ENOMEM);
        }
        paging_azzera_fisica(f);
        z->fisico[i] = f;
    }

    for (i = 0; i < SHM_NOME_LEN; i++) {
        z->nome[i] = nome[i];
        if (nome[i] == '\0') break;
    }
    z->nome[SHM_NOME_LEN - 1] = '\0';
    z->pagine = pagine;
    z->proc   = 0;                  /* lo alza chi si aggancia */
    return 0;
}

/* ! QUI LE PAGINE TORNANO DAVVERO AL SISTEMA. Ogni processo agganciato aveva
 * aggiunto un proprietario con pmm_ref_inc e l'ha tolto staccandosi; questa
 * liberazione e' quella del PRIMO proprietario, quello che la zona stessa
 * teneva dal momento in cui e' stata creata. */
static void zona_distruggi(uint32_t idx)
{
    ShmZonaK *z = &g_zone[idx];
    uint32_t  i;

    for (i = 0; i < z->pagine; i++) pmm_free_page(z->fisico[i]);
    kfree(z->fisico);

    klog(LOG_INFO, "SHM: zona '%s' chiusa dall'ultimo processo, %u pagine "
         "restituite", z->nome, z->pagine);

    z->fisico = NULL;
    z->pagine = 0;
    z->nome[0] = '\0';
    z->proc   = 0;
}

/* -----------------------------------------------------------------------------
 * Aggancio e sgancio nello spazio di un processo
 * --------------------------------------------------------------------------- */
static int32_t aggancia(Process *proc, uint32_t idx, uint32_t *out_virt)
{
    ShmZonaK *z = &g_zone[idx];
    uint32_t  vaddr, i, slot;

    /* Uno slot nel PCB. Si prende PRIMA di mappare: fallire dopo aver mappato
     * vorrebbe dire smontare tutto per un motivo che si conosceva gia'. */
    for (slot = 0; slot < proc->shm_posti; slot++)
        if (proc->shm[slot].zona == 0) break;
    if (slot == proc->shm_posti &&
        tabella_cresci((void **)&proc->shm, &proc->shm_posti, SHM_PROC_INIZIO,
                       sizeof(struct ShmAggancio)) != 0)
        return ERR(ENOMEM);

    if (proc->heap_max == 0) return ERR(ENOMEM);

    vaddr = ALIGN_UP(proc->heap_end, PAGE_SIZE);
    if (vaddr < USER_SPACE_BASE) vaddr = USER_SPACE_BASE;
    if (vaddr > proc->heap_max ||
        z->pagine > (proc->heap_max - vaddr) / PAGE_SIZE) return ERR(ENOMEM);

    for (i = 0; i < z->pagine; i++) {
        /* ! IL CONTEGGIO PRIMA DELLA MAPPATURA. Se si mappasse per prima e il
         * conteggio fallisse, resterebbe una pagina raggiungibile dal
         * processo e non contata: la prima morte la restituirebbe al PMM
         * mentre l'altro ce l'ha ancora sotto gli occhi. */
        if (pmm_ref_inc(z->fisico[i]) != 0 ||
            paging_map_page(proc->page_directory,
                            vaddr + i * PAGE_SIZE,
                            z->fisico[i],
                            /* PG_CONDIVISA (0.313): fork keeps it the
                             * same memory, mprotect never makes it COW */
                            PG_PRESENT | PG_USER | PG_WRITABLE | PG_CONDIVISA | PG_NOEXEC) != 0) {
            uint32_t j;
            for (j = 0; j < i; j++) {
                paging_unmap_page(proc->page_directory, vaddr + j * PAGE_SIZE);
                pmm_free_page(z->fisico[j]);    /* cala il conteggio, non libera */
            }
            return ERR(ENOMEM);
        }
    }

    proc->heap_end = vaddr + z->pagine * PAGE_SIZE;

    proc->shm[slot].zona   = idx + 1;
    proc->shm[slot].virt   = vaddr;
    proc->shm[slot].pagine = z->pagine;
    z->proc++;

    *out_virt = vaddr;
    return 0;
}

/* Stacca lo slot: smonta le pagine dal processo e cala i due conteggi. Se era
 * l'ultimo processo, la zona muore. */
static void sgancia(Process *proc, uint32_t slot, int smonta)
{
    uint32_t  idx = proc->shm[slot].zona - 1;
    ShmZonaK *z   = &g_zone[idx];
    uint32_t  i;

    /* ! `smonta` E' FALSO QUANDO IL PROCESSO E' MORTO, e la differenza non e'
     * un'ottimizzazione: paging_destroy_directory ha gia' smontato ogni cosa e
     * ha gia' chiamato pmm_free_page per ogni pagina presente. Rifarlo qui
     * calerebbe il conteggio DUE volte, e la pagina tornerebbe al PMM mentre
     * un altro processo ce l'ha ancora mappata. */
    if (smonta) {
        for (i = 0; i < proc->shm[slot].pagine; i++) {
            paging_unmap_page(proc->page_directory,
                              proc->shm[slot].virt + i * PAGE_SIZE);
            pmm_free_page(z->fisico[i]);
        }

        /* Se la zona stava in cima, il confine dello heap torna giu'. Stessa
         * regola di munmap, e per la stessa ragione: senza, un ciclo di
         * apri/chiudi si mangia spazio di indirizzamento che non torna. Un
         * buco in mezzo resta un buco, perche' heap_end e' un confine e non
         * una mappa. */
        {
            uint32_t fine = proc->shm[slot].virt +
                            proc->shm[slot].pagine * PAGE_SIZE;
            if (fine == proc->heap_end &&
                proc->shm[slot].virt >= proc->heap_start)
                proc->heap_end = proc->shm[slot].virt;
        }
    }

    proc->shm[slot].zona   = 0;
    proc->shm[slot].virt   = 0;
    proc->shm[slot].pagine = 0;

    if (z->proc > 0) z->proc--;
    if (z->proc == 0) zona_distruggi(idx);
}

/* -----------------------------------------------------------------------------
 * Interfaccia
 * --------------------------------------------------------------------------- */
/* =============================================================================
 * pagine_max — quanto puo' essere grande una zona, e perche' lo chiede al video
 *
 * Il perche' per esteso sta accanto a SHM_PAGINE_MIN in shm.h. In breve: la
 * cosa piu' grande che una zona deve poter contenere e' una finestra grande
 * quanto lo schermo, e piu' grandi non ne esistono perche' il server le
 * stringe gia' al framebuffer. Un numero scritto qui sarebbe giusto per la
 * risoluzione di oggi e sbagliato per quella di domani — che e' esattamente
 * come ci si e' arrivati.
 *
 * ! SI USA IL PASSO DI RIGA, NON LA LARGHEZZA: e' il passo a dire quanti byte
 * occupa davvero una riga sulla scheda, e una scheda che allinea le righe ne
 * usa piu' della larghezza. Chiedere meno di uno schermo vorrebbe dire un
 * tetto che ci passa sotto di pochissimo su una macchina e non sull'altra.
 *
 * ! E IN MODO TESTO SI RENDE IL PAVIMENTO. Li' vga_info_fb() rende zeri: la
 * domanda «quanto e' grande uno schermo grafico» non ha risposta, e inventarne
 * una da un framebuffer che non c'e' darebbe tetto zero, cioe' nessuna zona.
 * ========================================================================== */
static uint32_t pagine_max(void)
{
    uint32_t fisico, passo, w, h, bpp, byte, pagine;

    vga_info_fb(&fisico, &passo, &w, &h, &bpp);
    if (passo == 0 || h == 0) return SHM_PAGINE_MIN;

    /* ! AT 4 BYTES A PIXEL, whatever the screen's depth (kernel 0.262): the
     * window server keeps its windows at 32 bits and converts when it draws.
     * Measured by the screen's own pitch, a 16-bit screen of 1024x768 gave a
     * cap of 384 pages to a window of 768, and ExWin did not start (the
     * Video panel's trial of 17 October 2026). */
    byte   = w * 4u * h;
    if (byte < passo * h) byte = passo * h;
    pagine = ALIGN_UP(byte, PAGE_SIZE) / PAGE_SIZE;

    return (pagine < SHM_PAGINE_MIN) ? SHM_PAGINE_MIN : pagine;
}

/* 1 if `proc` may open zone z: read and write by its bits, as a file */
static int zona_permette(const ShmZonaK *z, const Process *proc)
{
    uint32_t ha;

    if (proc->uid == 0) return 1;
    if (proc->uid == z->uid)      ha = (z->modo >> 6) & 7u;
    else if (gruppi_dentro(proc, z->gid)) ha = (z->modo >> 3) & 7u;
    else                          ha =  z->modo       & 7u;
    return (ha & 6u) == 6u;
}

static int32_t shm_apri_dentro(Process *proc, const char *nome, uint32_t byte,
                               uint32_t flag, uint32_t *out_virt, uint32_t *out_byte)
{
    int32_t  idx;
    uint32_t pagine, slot;
    int      creata = 0;
    int32_t  rc;

    if (proc == NULL || out_virt == NULL || out_byte == NULL) return ERR(EINVAL);
    if (nome_valido(nome) == 0) return ERR(EINVAL);

    idx = cerca_nome(nome);

    /* Gia' aperta da QUESTO processo: e' un errore, non una richiesta
     * idempotente. Rendere lo stesso indirizzo vorrebbe dire che una apri e
     * una chiudi non si corrispondono piu' una a una, e chi chiude una volta
     * sola lascerebbe la zona aperta per sempre. */
    if (idx >= 0) {
        for (slot = 0; slot < proc->shm_posti; slot++)
            if (proc->shm[slot].zona == (uint32_t)idx + 1) return ERR(EEXIST);
        if ((flag & (SHM_CREA | SHM_ESCL)) == (SHM_CREA | SHM_ESCL)) return ERR(EEXIST);
        if (!zona_permette(&g_zone[idx], proc)) {
            klog(LOG_WARN, "SHM: PID %u (uid %u) non puo' aprire '%s' (di uid %u, %03o)",
                 proc->pid, proc->uid, g_zone[idx].nome, g_zone[idx].uid, g_zone[idx].modo);
            return ERR(EACCES);
        }
    }

    if (idx < 0) {
        uint32_t i;

        if (!(flag & SHM_CREA)) return ERR(ENOENT);
        if (byte == 0) return ERR(EINVAL);

        pagine = ALIGN_UP(byte, PAGE_SIZE) / PAGE_SIZE;
        if (pagine > pagine_max()) {
            klog(LOG_WARN, "SHM: PID %u chiede '%s' da %u pagine, il tetto e' "
                 "%u (uno schermo intero)", proc->pid, nome, pagine,
                 pagine_max());
            return ERR(ENOMEM);
        }

        for (i = 0; i < g_zone_posti; i++)
            if (g_zone[i].proc == 0 && g_zone[i].fisico == NULL) break;
        if (i == g_zone_posti &&
            tabella_cresci((void **)&g_zone, &g_zone_posti, SHM_ZONE_INIZIO,
                           sizeof(ShmZonaK)) != 0)
            return ERR(ENOMEM);

        rc = zona_crea(i, nome, pagine);
        if (rc != 0) return rc;
        g_zone[i].uid  = proc->uid;
        g_zone[i].gid  = proc->gid;
        g_zone[i].modo = (flag >> 16) & 0777u;
        if (g_zone[i].modo == 0) g_zone[i].modo = 0600u;

        idx    = (int32_t)i;
        creata = 1;
    }

    rc = aggancia(proc, (uint32_t)idx, out_virt);
    if (rc != 0) {
        /* ! UNA ZONA CREATA E MAI AGGANCIATA NON DEVE RESTARE. Il suo
         * conteggio di processi e' zero, quindi nessuno la chiudera' mai e il
         * nome sarebbe occupato da qualcosa che non esiste. */
        if (creata) zona_distruggi((uint32_t)idx);
        return rc;
    }

    *out_byte = g_zone[idx].pagine * PAGE_SIZE;

    klog(LOG_INFO, "SHM: PID %u %s '%s' (%u KB) a 0x%08x - %u process%s",
         proc->pid, creata ? "crea" : "apre", g_zone[idx].nome,
         *out_byte / 1024, *out_virt, g_zone[idx].proc,
         g_zone[idx].proc == 1 ? "o" : "i");
    return 0;
}

int32_t shm_apri(Process *proc, const char *nome, uint32_t byte, uint32_t flag,
                 uint32_t *out_virt, uint32_t *out_byte)
{
    int32_t rc;

    if (proc == NULL || out_virt == NULL || out_byte == NULL) return ERR(EINVAL);
    shm_prendi();
    rc = shm_apri_dentro(proc, nome, byte, flag, out_virt, out_byte);
    shm_lascia();
    return rc;
}

int32_t shm_chiudi(Process *proc, uint32_t virt)
{
    uint32_t slot;

    if (proc == NULL) return ERR(EINVAL);

    shm_prendi();
    for (slot = 0; slot < proc->shm_posti; slot++)
        if (proc->shm[slot].zona != 0 && proc->shm[slot].virt == virt) {
            sgancia(proc, slot, 1);
            shm_lascia();
            return 0;
        }
    shm_lascia();

    return ERR(EINVAL);
}

/* =============================================================================
 * shm_fork — the child of fork has the zones of its parent (0.313, voce 33)
 *
 * The pages are already in the child: paging_copia_spazio maps every
 * PG_CONDIVISA page as it is, with one owner more. Here the bookkeeping: the
 * same attachments (same addresses), and one process more on each zone, so
 * that the zone outlives the parent while the child still has it open.
 * 0, or -ENOMEM (the child then has none: shm_cleanup_process has nothing to
 * do, and its pages go with its directory).
 * ============================================================================= */
int32_t shm_fork(Process *padre, Process *figlio)
{
    uint32_t slot;

    figlio->shm       = NULL;
    figlio->shm_posti = 0;
    if (padre == NULL || padre->shm == NULL || padre->shm_posti == 0) return 0;

    shm_prendi();
    figlio->shm = (struct ShmAggancio *)kmalloc(padre->shm_posti * sizeof(struct ShmAggancio));
    if (figlio->shm == NULL) { shm_lascia(); return ERR(ENOMEM); }
    figlio->shm_posti = padre->shm_posti;
    for (slot = 0; slot < padre->shm_posti; slot++) {
        figlio->shm[slot] = padre->shm[slot];
        if (padre->shm[slot].zona != 0) g_zone[padre->shm[slot].zona - 1].proc++;
    }
    shm_lascia();
    return 0;
}

/* ! A PROCESS THAT NEVER OPENED A ZONE DOES NOT TAKE THE LOCK: this is called
 * by proc_reap_zombie, also with interrupts off on the failure path of spawn,
 * where giving up the CPU is not allowed - and such a child never had one. */
void shm_cleanup_process(Process *proc)
{
    uint32_t slot;

    if (proc == NULL || proc->shm == NULL) return;

    shm_prendi();
    for (slot = 0; slot < proc->shm_posti; slot++)
        if (proc->shm[slot].zona != 0)
            sgancia(proc, slot, 0);
    kfree(proc->shm);
    proc->shm       = NULL;
    proc->shm_posti = 0;
    shm_lascia();
}

int32_t shm_tieni_pagine(Process *proc, uint32_t virt, const char *prefisso,
                         uint32_t **out, uint32_t *pagine)
{
    uint32_t slot, i, k;
    int32_t  rc = ERR(ENOENT);

    if (proc == NULL || out == NULL || pagine == NULL) return ERR(EINVAL);
    shm_prendi();
    for (slot = 0; proc->shm != NULL && slot < proc->shm_posti; slot++) {
        ShmZonaK *z;
        uint32_t *a;

        if (proc->shm[slot].zona == 0 || proc->shm[slot].virt != virt) continue;
        z = &g_zone[proc->shm[slot].zona - 1];
        for (k = 0; prefisso != NULL && prefisso[k] != '\0'; k++)
            if (z->nome[k] != prefisso[k]) break;
        if (prefisso != NULL && prefisso[k] != '\0') break;
        a = (uint32_t *)kmalloc(z->pagine * sizeof(uint32_t));
        if (a == NULL) { rc = ERR(ENOMEM); break; }
        for (i = 0; i < z->pagine; i++) {
            if (pmm_ref_inc(z->fisico[i]) != 0) {
                while (i-- > 0) pmm_free_page(a[i]);
                kfree(a);
                a = NULL;
                break;
            }
            a[i] = z->fisico[i];
        }
        if (a == NULL) { rc = ERR(ENOMEM); break; }
        *out    = a;
        *pagine = z->pagine;
        rc = 0;
        break;
    }
    shm_lascia();
    return rc;
}

void shm_stato(uint32_t *out_zone, uint32_t *out_pagine)
{
    uint32_t i, n = 0, p = 0;

    shm_prendi();
    for (i = 0; i < g_zone_posti; i++)
        if (g_zone[i].proc > 0) { n++; p += g_zone[i].pagine; }
    shm_lascia();

    if (out_zone)   *out_zone   = n;
    if (out_pagine) *out_pagine = p;
}
