/* =============================================================================
 * kernel/syscall/syscall_impl.c
 * EX-OS -- Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * ============================================================================= */

#include "kernel.h"
#include "filecache.h"   /* mmap of a file: fc_pagina (0.370) */
#include "zone.h"        /* ... at the first touch (0.371) */
#include "filemap.h"
#include "idt.h"
#include "ext2_xattr.h"   /* XA_NOME_MAX (0.388) */
#include "syscall.h"
#include "utente.h"
#include "entropia.h"
#include "sha256.h"
#include "tsc.h"     /* SYS_MONOTONO (voce 182) */
#include "sched.h"
#include "tempofine.h"
#include "gruppi.h"
#include "sessioni.h"
#include "seccomp.h"
#include "gdt.h"         /* the TSS I/O bitmap, SYS_IOPORT_DIRETTO (0.324) */
#include "pmm.h"
#include "paging.h"
#include "swap.h"
#include "kmalloc.h"
#include "ipc.h"
#include "shm.h"
#include "pipe.h"
#include "pty.h"
#include "shmfd.h"     /* FD_SHM (0.358) */
#include "inotify.h"   /* FD_INOTIFY (0.373) */
#include "eventfd.h"   /* FD_EVENTFD (0.386) */
#include "unixnome.h"  /* FD_UNIX_PRESA (0.382) */
#include "isr.h"

/* Forward: funzioni VGA per sys_write su fd=1/2 */
extern void vga_puts(const char *s);
extern void vga_putchar(char c);

/* Forward: ELF loader (Fase 3b/4a) */
#include "elf.h"
#include "cfg.h"       /* cfg_getenv: sezione [env] di /boot/kernel.cfg */
#include "version.h"   /* g_os_version: identità del sistema (SYS_VERSION) */
#include "power.h"     /* power_off/reboot/halt (SYS_REBOOT) */
#include "fat12.h"
#include "ata.h"
#include "ahci.h"
#include "mbr.h"
#include "vol.h"
#include "ext2.h"
#include "blk.h"
#include "blkr3.h"
#include "fat.h"
#include "vfs.h"
#include "modulo.h"
#include "bootinst.h"
#include "rtc.h"       /* RtcTime, rtc_read: data e ora (SYS_TIME) */
#include "vga.h"       /* VGA_N_CONSOLE e le console virtuali */
#include "tty.h"       /* TTY_IOCTL_*: comandi nativi del terminale (sys_ioctl) */
#include "smp.h"       /* SmpInfo: i processori trovati all'avvio (SYS_CPU_INFO) */
#include "cpufreq.h"   /* SYS_CPUFREQ (0.311) */
#include "condivise.h" /* SYS_SO_MAPPA (0.351) */
#include "asincrono.h" /* fcntl F_SETOWN, O_ASYNC (0.394) */
#include "biglietto.h" /* a TCP socket over SCM_RIGHTS (0.397) */

/* =============================================================================
 * ! LE SYSCALL CHE SCAVALCANO IL FILESYSTEM DEVONO CHIEDERE CHI SEI
 *
 * Trovato il 17 agosto 2026, subito dopo aver acceso i permessi sui file: in
 * tutto il kernel c'era UNA SOLA syscall che guardava l'uid, ed era setuid.
 * Tutte le altre no — comprese quelle che parlano al disco SENZA passare dalla
 * VFS:
 *
 *     blkread / blkwrite   settori grezzi di una partizione
 *     partwrite            la tabella delle partizioni
 *     bootinstall          l'MBR e il settore di avvio
 *     mount / umount       cosa si vede e da dove
 *     reboot               spegnere la macchina
 *
 * ! CON blkwrite APERTA A TUTTI, I PERMESSI SUI FILE SONO UNA DECORAZIONE. Un
 * utente normale non puo' scrivere /boot/ombra passando dalla VFS — ma puo'
 * riscrivere il settore che lo contiene, o /bin/sh, o l'intero filesystem. Il
 * controllo piu' accurato del mondo non serve a niente se accanto c'e' una
 * porta che non chiede niente.
 *
 * ! ED E' LA DOMANDA GIUSTA DA FARSI DOPO OGNI CONTROLLO NUOVO: non «questo
 * controllo e' giusto», ma «esiste un'altra strada per ottenere la stessa
 * cosa?». Qui ce n'erano sei.
 * ============================================================================= */
static int solo_root(const char *chi)
{
    Process *self = proc_get_current();

    /* Senza processo corrente e' il kernel a chiedere, durante l'avvio: passa.
     * Vedi vfs_uid_corrente(), stessa regola e stessa ragione. */
    if (self == NULL || self->uid == 0) return 1;

    klog(LOG_WARN, "SYSCALL %s: rifiutata al PID %u (uid %u): serve root",
         chi, self->pid, self->uid);
    return 0;
}


/* Directory di lavoro corrente (globale, semplificazione per ora) */
/* =============================================================================
 * Quanto puo' essere lungo un percorso assoluto, in un posto solo.
 *
 * Era 256 sparso in una dozzina di dichiarazioni, ed era abbastanza finche'
 * i nomi erano 8.3. Con ext2 un NOME solo puo' essere 255 byte: "/" piu' un
 * nome massimo fa gia' 257, e con 256 il percorso di un file legittimo
 * verrebbe troncato — cioe' aprirebbe un altro file, o nessuno.
 *
 * Deve restare >= VFS_PATH_MAX, altrimenti il VFS riceve percorsi gia'
 * tagliati e nessun controllo piu' a valle puo' accorgersene.
 * ============================================================================= */
#define PERCORSO_MAX  VFS_PATH_MAX

/* =============================================================================
 * La directory corrente sta nel PCB, NON qui.
 *
 * ! QUI C'ERA `static char g_cwd[PERCORSO_MAX] = "/";` — UNA SOLA PER TUTTO
 * IL SISTEMA. Reggeva finche' a usarla era una shell sola, e sotto quella
 * soglia il difetto non si vede: e' cio' che lo rendeva pericoloso.
 *
 * Bastano due processi che lavorano in posti diversi, e sono casi normali:
 * `make -C sotto` spostava anche la shell che l'aveva lanciato; un subshell
 * che fa `cd` muoveva tutti; e con `make -j2` il secondo compilatore
 * risolveva i propri percorsi relativi contro la directory del primo —
 * senza errore, aprendo un file NEL POSTO SBAGLIATO.
 *
 * Adesso e' `Process.cwd`, si eredita dal padre come `console`, e ogni
 * processo ha la sua. Vedi il commento esteso in kernel/include/sched.h.
 * ============================================================================= */

/* La directory corrente del processo in esecuzione.
 *
 * ! RENDE "/" FUORI DA UN CONTESTO DI PROCESSO, e non e' un ripiego: al
 * PASSO 13 il kernel monta i volumi e carica i driver girando nel task
 * IDLE, prima che esista un processo con una directory sua. La radice e'
 * l'unica risposta che non inventa niente. */
static const char *cwd_corrente(void)
{
    Process *p = proc_get_current();

    if (p == NULL || p->cwdt == NULL || p->cwdt[0] == '\0') return "/";
    return p->cwdt;
}

/* =============================================================================
 * Helper: trova un fd libero nel processo corrente
 * ============================================================================= */
static int find_free_fd(Process *proc)
{
    /* 0.281: the lowest free number, the table grows when it is full (see
     * fd_libero in kernel/sched/sched.c). -1 past the program's limit. */
    int r = fd_libero(proc, 0);
    return r < 0 ? -1 : r;
}

/* =============================================================================
 * Helper: copia stringa sicura (no libc)
 * ============================================================================= */
static uint32_t kstrlen(const char *s)
{
    uint32_t n = 0;
    while (s && *s++) n++;
    return n;
}

static void kstrcpy(char *dst, const char *src, uint32_t max)
{
    uint32_t i = 0;
    while (i < max - 1 && src[i]) { dst[i] = src[i]; i++; }
    dst[i] = '\0';
}

/* =============================================================================
 * resolve_path — trasforma un percorso relativo in assoluto usando la
 * directory corrente DEL PROCESSO (Process.cwd)
 *
 * BUG CORRETTO (luglio 2026): NESSUNA syscall risolveva i percorsi
 * relativi. La directory corrente veniva impostata da chdir() e letta da
 * getcwd(), ma
 * open/stat/exec/spawn passavano la stringa ricevuta direttamente a
 * fat12_*, che la interpreta sempre a partire dalla root.
 *
 * Conseguenza concreta, segnalata dall'utente: dopo `cd /boot`, il
 * comando `textline kernel.cfg` cercava "/kernel.cfg" nella root, non lo
 * trovava, e l'editor apriva un documento nuovo e vuoto. Lo stesso valeva
 * per cat, per l'esecuzione di un programma nella directory corrente e
 * per qualunque altro percorso non assoluto. La shell offre `cd` e `pwd`,
 * quindi era lecito aspettarsi che i percorsi relativi funzionassero.
 *
 * Gestisce anche "." e "..", perché `cd ..` è la prima cosa che si prova.
 *
 * ! IL ".." SI RISOLVE OVUNQUE, NON SOLO IN TESTA E NON SOLO NEI PERCORSI
 * RELATIVI (corretto ad agosto 2026). Prima un percorso assoluto veniva
 * copiato tale e quale — «si usa così com'è» — e uno relativo capiva un
 * ".." solo se stava all'inizio, perché FAT12 aveva un livello solo di
 * sottodirectory e tanto bastava.
 *
 * Non basta più, e il conto l'ha pagato GCC: i suoi percorsi di ricerca
 * hanno il ".." NEL MEZZO, e per costruzione — sono scritti dentro il
 * binario come /exos/lib/gcc/i386-exos/17.0.0/../../../../i386-exos/include,
 * cioè "risali dalla mia directory fino al prefisso, poi riscendi". È così
 * che un compilatore trova le proprie cose dopo essere stato spostato.
 * Consegnati al VFS senza normalizzarli, quei percorsi cercano una
 * directory che si chiama davvero ".." dentro 17.0.0/, non la trovano, e
 * cc1 conclude che la directory non esiste: la scarta in silenzio, le
 * scarta tutte, e risponde «no include path in which to search for
 * stdio.h». Un messaggio che parla di header mentre il difetto è nel
 * percorso.
 *
 * Ritorna 0, o <0 se il risultato non entra nel buffer.
 * ============================================================================= */

/* Riscrive `p` — che deve essere assoluto — in forma canonica: via le barre
 * ripetute, via le componenti ".", e ogni ".." cancella quella prima. Un
 * ".." di troppo si ferma alla radice, come su Unix, invece di uscirne. */
void path_normalizza(char *p)
{
    const char *in  = p + 1;    /* la barra iniziale resta dov'è */
    char       *out = p + 1;

    while (*in != '\0') {
        const char *fine;
        uint32_t    len, k;
        int         ultimo;

        while (*in == '/') in++;
        if (*in == '\0') break;

        fine = in;
        while (*fine != '\0' && *fine != '/') fine++;
        len = (uint32_t)(fine - in);

        /* ! SI GUARDA SE SIAMO ALL'ULTIMA COMPONENTE PRIMA DI SCRIVERE: la
         * barra che si aggiunge qui sotto finisce esattamente sopra il byte
         * che `fine` sta indicando, e se quello era il terminatore lo si
         * perderebbe — con il ciclo che prosegue oltre la fine della
         * stringa. Scrittura e lettura corrono sullo stesso buffer. */
        ultimo = (*fine == '\0');

        if (len == 1 && in[0] == '.') {
            /* "." non muove niente */
        } else if (len == 2 && in[0] == '.' && in[1] == '.') {
            if (out > p + 1) {
                out--;                                   /* la barra */
                while (out > p + 1 && out[-1] != '/') out--;
            }
        } else {
            for (k = 0; k < len; k++) out[k] = in[k];
            out += len;
            *out++ = '/';
        }

        if (ultimo) break;
        in = fine;
    }

    /* Via la barra finale, tranne quando il percorso È la radice. */
    if (out > p + 1) out--;
    *out = '\0';
}

/* chroot (0.397): the current program's root, "" = the real one. Also for
 * vfs.c (the symbolic links) and elf.c (PT_INTERP). */
const char *radice_corrente(void)
{
    Process *p = proc_get_current();

    if (p == NULL || p->radicet == NULL) return "";
    return p->radicet;
}

/* `p` real and absolute: normalized, and if it lies under the root `rad`
 * its ".." stop there, as they stop at "/" - a chroot is left only by a
 * descriptor or a directory opened outside it, as on Linux. */
void path_normalizza_in(char *p, const char *rad)
{
    uint32_t rl = kstrlen(rad), k;

    for (k = 0; k < rl && p[k] == rad[k]; k++) ;
    if (rl > 1 && k == rl && (p[rl] == '/' || p[rl] == '\0')) {
        if (p[rl] == '/') {
            path_normalizza(p + rl);
            if (p[rl + 1] == '\0') p[rl] = '\0';     /* the root itself */
        }
    } else path_normalizza(p);
}

/* What the program sees of the real path `p`: p without the root, "/" for
 * the root itself; NULL when p lies outside it. */
static const char *visto_da_dentro(const char *p, const char *rad)
{
    uint32_t rl = kstrlen(rad), k;

    if (rl <= 1) return p;
    for (k = 0; k < rl && p[k] == rad[k]; k++) ;
    if (k < rl) return NULL;
    if (p[rl] == '\0') return "/";
    return p[rl] == '/' ? p + rl : NULL;
}

/* An absolute path written by the program, joined to its root: the real
 * one (PT_INTERP's /lib/ld-exos.so too). 0, or <0 if it does not fit. */
int32_t percorso_in_radice(const char *rad, const char *in, char *out, uint32_t max)
{
    uint32_t i = 0;

    if (rad[0] == '/' && rad[1] != '\0') while (*rad && i < max - 1) out[i++] = *rad++;
    while (*in && i < max - 1) out[i++] = *in++;
    out[i] = '\0';
    if (*rad || *in) return ERR(ENAMETOOLONG);
    return 0;
}

static int32_t resolve_path(const char *in, char *out, uint32_t max)
{
    uint32_t    i = 0, j = 0;
    const char *rad = radice_corrente();

    if (in == NULL || out == NULL || max < 2) return ERR(EINVAL);

    if (in[0] == '/') {
        /* chroot: "/" is the root (0.397) */
        if (percorso_in_radice(rad, in, out, max) != 0) return ERR(EINVAL);
        path_normalizza_in(out, rad);
        return 0;
    } else {
        /* Relativo: parte dalla directory corrente.
         *
         * Lo slash separatore si aggiunge solo se non c'è già: con cwd "/"
         * ce l'abbiamo, con "/boot" no. Senza questo controllo si
         * otterrebbe "//kernel.cfg" oppure "/bootkernel.cfg" — e la prima
         * delle due la ripulirebbe path_normalizza, la seconda no. */
        const char *cwd = cwd_corrente();

        while (cwd[j] && i < max - 1) out[i++] = cwd[j++];
        if (i > 0 && out[i - 1] != '/' && i < max - 1) out[i++] = '/';
    }

    while (*in && i < max - 1) out[i++] = *in++;
    out[i] = '\0';

    if (*in != '\0') return ERR(EINVAL);   /* percorso troppo lungo */

    path_normalizza_in(out, rad);
    return 0;
}

/* resolve_path for a path that is still the program's: copied ONCE, straight
 * into `out`, and never read again. ! Checked first and read later (until
 * 0.400) another thread could swap it in between: the kernel verified one
 * path and opened another bloody one (voce 179 A, TOCTOU). */
/* What the last piece of a path was BEFORE it was put in order (0.409,
 * listabug K5 and K6): "file/" and "folder/." lose there exactly what Linux
 * looks at. rmdir("folder/.") used to delete the folder. */
#define CODA_BARRA  1u      /* ends with '/' */
#define CODA_PUNTO  2u      /* the last name is "." */
#define CODA_DUE    4u      /* ".." */
#define NOME_MAX    255u    /* one name, as every filesystem here */

/* 0, or -ENAMETOOLONG for a single name too long (it was EIO) */
static int32_t percorso_coda(const char *p, uint32_t *coda)
{
    uint32_t n = 0, ult = 0, i, c = 0;

    for (i = 0; p[i]; i++) {
        if (p[i] == '/') { n = 0; continue; }
        if (n++ == 0) ult = i;
        if (n > NOME_MAX) return ERR(ENAMETOOLONG);
    }
    if (i > 0 && p[i - 1] == '/') c |= CODA_BARRA;
    if (p[ult] == '.') {
        if (p[ult + 1] == '\0' || p[ult + 1] == '/') c |= CODA_PUNTO;
        else if (p[ult + 1] == '.' && (p[ult + 2] == '\0' || p[ult + 2] == '/')) c |= CODA_DUE;
    }
    *coda = c;
    return 0;
}

/* "x/" and "x/." want x to be a folder. What is not there is not judged:
 * mkdir("new/") is right, and who opens it says ENOENT by itself. */
static int32_t percorso_cartella(const char *abs, uint32_t coda)
{
    VfsStat st;

    if (!(coda & (CODA_BARRA | CODA_PUNTO))) return 0;
    if (vfs_stat_utente(abs, &st) == 0 && !st.is_dir) return ERR(ENOTDIR);
    return 0;
}

static int32_t risolvi_coda(const char *u, char *out, uint32_t max, uint32_t *coda);

static int32_t risolvi_utente(const char *u, char *out, uint32_t max)
{
    uint32_t coda;
    int32_t  r = risolvi_coda(u, out, max, &coda);

    return r != 0 ? r : percorso_cartella(out, coda);
}

static int32_t risolvi_coda(const char *u, char *out, uint32_t max, uint32_t *coda)
{
    const char *rad = radice_corrente();
    const char *cwd;
    char        primo;
    uint32_t    i = 0;
    int         n;

    if (max < 2 || copia_da_utente(&primo, u, 1) != 0) return ERR(EFAULT);
    /* ! NO NAME IS NOT "HERE" (0.409): open("") opened the current folder,
     * and a program with an empty variable went to work on it */
    if (primo == '\0') return ERR(ENOENT);
    if (primo == '/') {
        if (rad[0] == '/' && rad[1] != '\0') while (*rad && i < max - 1) out[i++] = *rad++;
        if (*rad && i >= max - 1) return ERR(ENAMETOOLONG);
    } else {
        cwd = cwd_corrente();
        while (*cwd && i < max - 1) out[i++] = *cwd++;
        if (i > 0 && out[i - 1] != '/' && i < max - 1) out[i++] = '/';
    }
    /* the first byte stays the one that chose the way above: read again, a
     * '/' gone in between would glue the name to the chroot's root */
    if (i + 2u > max) return ERR(ENAMETOOLONG);
    out[i] = primo;
    n = stringa_da_utente(out + i + 1, u + 1, max - i - 1);
    if (n < 0) return (int32_t)n;
    if ((n = percorso_coda(out + i, coda)) != 0) return (int32_t)n;
    path_normalizza_in(out, radice_corrente());
    return 0;
}

/* =============================================================================
 * SYS_EXIT (1) -- Termina il processo corrente
 *
 * ebx = exit_code
 * ============================================================================= */
int32_t sys_exit(InterruptFrame *frame)
{
    int32_t code = (int32_t)FR_A1(frame);
    klog(LOG_INFO, "SYSCALL exit(%d) PID=%u", code,
         proc_get_current()->pid);

    /* Riversa su disco quello che il processo ha modificato.
     *
     * PERCHÉ QUI (luglio 2026): dopo il passaggio della cache a
     * write-back, le operazioni sul filesystem restano in RAM finché
     * qualcuno non le riversa. Sincronizzare dentro ogni singola
     * operazione (fat12_delete lo faceva) costa 32 settori per file e
     * rende inutilizzabile qualunque comando che ne tocchi molti:
     * /bin/delete con un modello jolly cancellava 10 file in 60 secondi.
     *
     * L'uscita del processo è il punto giusto: un comando qualsiasi
     * finisce, e a quel punto tutto il suo lavoro va su disco in una
     * volta sola. Se non ha modificato nulla, fat12_sync() non fa niente
     * — controlla i flag e i settori sporchi — quindi `ls` non paga
     * alcun costo.
     *
     * Va PRIMA di proc_exit(), che non ritorna e fa il cambio di
     * contesto: qui siamo ancora in un normale contesto di processo con
     * gli interrupt abilitati, che è ciò che il driver FDC richiede per
     * le sue attese su g_ticks e IRQ6.
     *
     * Nota: un processo terminato da un fault non passa di qui, quindi le
     * sue modifiche possono andare perse. È il comportamento atteso — un
     * programma che si schianta non ha garantito nulla. */
    vfs_sync();

    proc_exit(code);
    /* Non ritorna */
    return 0;
}

/* =============================================================================
 * SYS_READ (3) -- Legge da un file descriptor
 *
 * ebx = fd
 * ecx = buf*  (indirizzo buffer utente)
 * edx = count (byte da leggere)
 *
 * Ritorna: byte letti, o errore negativo
 * ============================================================================= */
/* The devices with no driver behind them, after resolve_path: an FD_NULL
 * whose inode says which (0.382). Until 0.381 only /dev/null existed, and
 * LibreOffice died at its first random number: "rtl_random_getBytes():
 * cannot read random device" - it opens /dev/urandom by name, as half of
 * the ported world does (getentropy was there, the file was not). */
#define DEVN_NULL   0u      /* end of file to read, a bin to write */
#define DEVN_ZERO   1u      /* zeros to read, a bin to write */
#define DEVN_CASO   2u      /* /dev/random and /dev/urandom: entropia.c */

static int nome_e(const char *p, const char *n)
{
    int i;

    for (i = 0; n[i]; i++) if (p[i] != n[i]) return 0;
    return p[i] == '\0';
}

/* -1, or the DEVN_ of the path */
static int dev_speciale(const char *p)
{
    if (nome_e(p, "/dev/null"))    return (int)DEVN_NULL;
    if (nome_e(p, "/dev/zero"))    return (int)DEVN_ZERO;
    if (nome_e(p, "/dev/urandom") || nome_e(p, "/dev/random")) return (int)DEVN_CASO;
    return -1;
}

/* ! ONE RANDOM DEVICE, TWO NAMES, as Linux since 5.6: both wait only until
 * the generator has been seeded once (entropia_preleva tries the TSC jitter
 * itself first), then never. A signal cuts the wait; O_NONBLOCK gets EAGAIN
 * at once. Pieces of 4 KB, as SYS_RANDOM. */
static int32_t dev_caso_leggi(uint8_t *buf, uint32_t count, int nonblocca)
{
    uint32_t fatti = 0;

    while (fatti < count) {
        uint32_t chiedo = count - fatti;
        int      n;

        if (chiedo > 4096u) chiedo = 4096u;
        n = entropia_preleva(buf + fatti, chiedo);
        if (n > 0) { fatti += (uint32_t)n; continue; }
        if (fatti > 0) break;
        if (nonblocca) return ERR(EAGAIN);
        if (proc_da_interrompere()) return ERR(EINTR);
        sched_sleep(20);
    }
    return (int32_t)fatti;
}

/* (0.366) "/proc/self/fd/N" or "/proc/<own pid>/fd/N" -> N, anything else -1.
 * Digits only, as dev_pty_nome. */
static int proc_fd_proprio(const char *p, uint32_t pid)
{
    static const char pr[] = "/proc/";
    int      i, j;
    uint32_t n = 0, chi = 0;

    for (i = 0; pr[i]; i++) if (p[i] != pr[i]) return -1;
    if (p[i] == 's' && p[i+1] == 'e' && p[i+2] == 'l' && p[i+3] == 'f') {
        i += 4;
    } else {
        for (j = i; p[i] >= '0' && p[i] <= '9' && i - j < 10; i++)
            chi = chi * 10u + (uint32_t)(p[i] - '0');
        if (i == j || chi != pid) return -1;
    }
    if (p[i] != '/' || p[i+1] != 'f' || p[i+2] != 'd' || p[i+3] != '/') return -1;
    i += 4;
    if (p[i] < '0' || p[i] > '9' || (p[i] == '0' && p[i+1] != '\0')) return -1;
    for (j = i; p[i] >= '0' && p[i] <= '9' && i - j < 9; i++)
        n = n * 10u + (uint32_t)(p[i] - '0');
    return p[i] == '\0' ? (int)n : -1;
}

/* (kernel 0.318) "/dev/ptmx" -> -1, "/dev/pts/N" -> N, anything else -> -2.
 * The names of the pseudo-terminals: see pty_apri_ptmx in kernel/ipc/pty.c.
 * ! N IS DIGITS ONLY, no sign, no leading zeros beyond "0": "/dev/pts/07"
 * would otherwise be a second name for /dev/pts/7. */
static int32_t dev_pty_nome(const char *p)
{
    static const char mx[] = "/dev/ptmx", pts[] = "/dev/pts/";
    uint32_t n = 0;
    int i, k;

    for (i = 0; mx[i] && p[i] == mx[i]; i++) ;
    if (mx[i] == '\0' && p[i] == '\0') return -1;
    for (i = 0; pts[i]; i++) if (p[i] != pts[i]) return -2;
    if (p[i] < '0' || p[i] > '9' || (p[i] == '0' && p[i + 1] != '\0')) return -2;
    for (k = 0; p[i] >= '0' && p[i] <= '9'; i++, k++) {
        if (k >= 9) return -2;                  /* no overflow */
        n = n * 10u + (uint32_t)(p[i] - '0');
    }
    return p[i] == '\0' ? (int32_t)n : -2;
}

/* =============================================================================
 * THE POSITION OF A FILE, ONE THREAD AT A TIME (24 October 2026)
 *
 * See posizione_di in sched.h. Whoever finds it taken yields the CPU and
 * looks again: the holder is in a disk operation of a few milliseconds, and
 * a second thread on the same descriptor is the rare case. Re-entrant for the
 * same pid (a page fault inside the read cannot come back here, but cheap to
 * allow). Only FD_FILE has a position.
 * ============================================================================= */
/* ! SINCE 0.326 THE POSITION AND ITS LOCK ARE THE OPEN FILE'S (VfsPosizione,
 * shared by dup/spawn/fork), not the descriptor's: see vfs.c. The lock is
 * now held across PROCESSES, so a holder that is gone (it cannot be, a
 * syscall ends before its process does - but if it ever is) must not lock
 * the file for everybody else forever: a dead holder is taken over. */
static uint64_t *fd_pos(FileDescriptor *d)
{
    VfsPosizione *v = (d->type == FD_FILE) ? vfs_posizione((int)d->inode) : NULL;

    return v ? &v->pos : &d->offset;
}

static volatile uint32_t *fd_pos_di(FileDescriptor *d)
{
    VfsPosizione *v = (d->type == FD_FILE) ? vfs_posizione((int)d->inode) : NULL;

    return v ? &v->di : &d->posizione_di;
}

static int fd_posizione_prendi(FileDescriptor *d)
{
    Process           *io = proc_get_current();
    uint32_t           me = (io != NULL) ? io->pid : 0xFFFFFFFFu;
    volatile uint32_t *di = fd_pos_di(d);

    for (;;) {
        uintptr_t fl;
        uint32_t  chi;

        __asm__ volatile ("pushf; pop %0; cli" : "=r"(fl) : : "memory");
        chi = *di;
        if (chi != 0 && chi != me) {
            Process *t = proc_get_by_pid(chi);

            if (t == NULL || t->state == PROC_UNUSED || t->state == PROC_ZOMBIE) chi = 0;
        }
        if (chi == 0 || chi == me) {
            int mio = (chi == me);

            *di = me;
            if (fl & 0x200u) __asm__ volatile ("sti" : : : "memory");
            return mio;             /* 1: it was already ours, do not let go */
        }
        if (fl & 0x200u) __asm__ volatile ("sti" : : : "memory");
        if (io == NULL) return 1;   /* no process: nothing to wait for */
        sched_yield();
    }
}

static void fd_posizione_lascia(FileDescriptor *d, int era_mio)
{
    if (!era_mio) *fd_pos_di(d) = 0;
}

static void unix_orfani_via(void);     /* SCM_RIGHTS, see UnixAllegato */

/* a memfd's bytes at a 64-bit position (0.408): it ends before 4 GB */
static int32_t shm_a(uint32_t h, uint64_t pos, void *buf, uint32_t n, int scrivi)
{
    if (pos > 0xFFFFFFFFull) return scrivi ? ERR(EFBIG) : 0;
    return shmfd_copia((int)h, (uint32_t)pos, buf, n, scrivi);
}

/* The count of a read or a write, cut where the program's memory ends: as
 * Linux, what fits goes through, and -EFAULT (0 here) only if nothing does. */
static int conto_utente(const void *buf, uint32_t *count, int scrivi)
{
    uint32_t n;

    if (!utente_intervallo((uintptr_t)buf, *count)) {
        /* a count past the end of the space is not a bad pointer yet */
        if (!utente_intervallo((uintptr_t)buf, 0)) return 0;
        *count = (uint32_t)(USER_SPACE_END - (uintptr_t)buf);
    }
    if (*count == 0) return 1;
    n = (uint32_t)utente_fin_dove(buf, *count, scrivi);
    if (n == 0) return 0;
    *count = n;
    return 1;
}

/* =============================================================================
 * RLIMIT_FSIZE (0.409, listabug K9): `ulimit -f` was a promise nobody kept.
 *
 * A write that starts past the limit is SIGXFSZ and EFBIG, one that crosses
 * it is cut there, as Linux. Kept in the descriptor table (sched.h), so it is
 * the program's and not the thread's; fork, spawn and exec keep it.
 * ============================================================================= */
#define SIGXFSZ_    25

static int32_t limite_supera(Process *p)
{
    interrupts_disable();
    segnali_manda_locked(p, SIGXFSZ_);
    interrupts_enable();
    return ERR(EFBIG);
}

static int32_t limite_file(Process *p, uint64_t pos, uint32_t *count)
{
    uint64_t l = p->fdt->fsize;

    if (l == FSIZE_INFINITO || *count == 0) return 0;
    if (pos >= l) return limite_supera(p);
    if (*count > l - pos) *count = (uint32_t)(l - pos);
    return 0;
}

static int32_t leggi_da(Process *proc, int32_t fd, char *buf, uint32_t count);

int32_t sys_read(InterruptFrame *frame)
{
    int32_t   fd    = (int32_t)FR_A1(frame);
    char     *buf   = (char *)FR_A2(frame);
    uint32_t  count = UT_CONTO(FR_A3(frame));
    Process  *proc  = proc_get_current();

    if (fd < 0 || fd >= FD_N(proc))                     return ERR(EBADF);
    if (!conto_utente(buf, &count, 1))                   return ERR(EFAULT);
    return leggi_da(proc, fd, buf, count);
}

/* the read itself: `buf` is checked already, or is the kernel's (readv) */
static int32_t leggi_da(Process *proc, int32_t fd, char *buf, uint32_t count)
{
    if (FDV(proc, fd).type == FD_UNUSED)                return ERR(EBADF);
    if (FDV(proc, fd).type == FD_NULL) {
        if (FDV(proc, fd).inode == DEVN_ZERO) {
            uint32_t i;

            for (i = 0; i < count; i++) buf[i] = 0;
            return (int32_t)count;
        }
        if (FDV(proc, fd).inode == DEVN_CASO)
            return dev_caso_leggi((uint8_t *)buf, count, (FDV(proc, fd).flags & O_NONBLOCK) != 0);
        return 0;                                       /* end of file */
    }
    /* a socket/epoll/shm number: the libc serves it, never the kernel */
    if (FDV(proc, fd).type == FD_SERVIZIO)              return ERR(EBADF);
    if (FDV(proc, fd).type == FD_SHM) {                 /* memfd as a file (D45) */
        int32_t r;

        if ((FDV(proc, fd).flags & 3u) == O_WRONLY) return ERR(EBADF);
        r = shm_a(FDV(proc, fd).inode, *fd_pos(&FDV(proc, fd)), buf, count, 0);
        if (r > 0) *fd_pos(&FDV(proc, fd)) += (uint32_t)r;
        return r;
    }

    /* stdin: tastiera, tramite il driver TTY compilato staticamente nel
     * kernel (drivers/tty/tty.c, inizializzato al PASSO 14 con
     * extern drv_init() -- non e' un modulo dinamico nel driver manager,
     * quindi le sue funzioni sono simboli globali del kernel). */
    if (FDV(proc, fd).type == FD_STDIN || FDV(proc, fd).type == FD_TTY) {
        extern int drv_read(void *buf, size_t n);
        int32_t fg = sched_console_fg(proc->console);

        /* ! O_NONBLOCK (0.389, voce 173): nothing waiting = EAGAIN, as
         * Linux - FreeBASIC's INKEY reads so and returned only at a key */
        if (FDV(proc, fd).flags & O_NONBLOCK) {
            uint32_t fl = read_eflags();
            int      c;

            interrupts_disable();
            c = tty_input_pronto_locked(proc->console);
            if (fl & 0x200u) interrupts_enable();
            if (!c) return ERR(EAGAIN);
        }

        /* =================================================================
         * JOB CONTROL: la tastiera e' di chi sta in primo piano.
         *
         * Un processo lanciato con '&' che prova a leggere trova la fine
         * dell'input, e si comporta di conseguenza — di solito esce. Non
         * e' una restrizione arbitraria: il driver tastiera serve
         * l'ULTIMO che ha chiesto una riga, quindi senza questo controllo
         * un job in background sostituirebbe la shell come lettore, e la
         * shell resterebbe bloccata per sempre in attesa di una riga che
         * nessuno le consegnerebbe piu'. Il prompt sparirebbe e la
         * console con lui.
         *
         * Unix in questo caso ferma il processo con SIGTTIN e lo lascia
         * riprendibile con 'fg'. Qui non ci sono segnali: la fine
         * dell'input e' l'unica risposta possibile, ed e' comunque
         * un'informazione vera — quel programma, in background, input non
         * ne avra' mai.
         *
         * fg == 0 significa "nessuno ha dichiarato il primo piano": legge
         * chi vuole, che e' il comportamento di prima dei job. Serve
         * perche' il sistema funzioni anche prima che una shell abbia
         * detto la sua.
         * ================================================================= */
        /* ! THE PROCESS, NOT THE THREAD (0.348, 18/11/2026): fg is the pid
         * of a process, and a thread's pid is its own. VLC's text interface
         * reads the keyboard from a thread of its own: poll said ready, the
         * read said end of input, and the keys stayed for the shell. */
        if (!fg_ammette(fg, proc)) return 0;    /* or a group: L11 */

        int32_t n = drv_read(buf, count);
        return n;
    }

    /* Estremita' di lettura di una pipe. ! Puo' BLOCCARE: se la pipe e'
     * vuota e c'e' ancora uno scrittore, si aspetta. Ritorna 0 solo
     * quando non c'e' piu' nessuno che possa scrivere. Vedi
     * kernel/ipc/pipe.c. */
    /* An end of a unix socket pair reads its incoming pipe (0.358) */
    if (FDV(proc, fd).type == FD_UNIX) {
        int32_t r = pipe_leggi((int)FDV(proc, fd).inode, buf, count,
                               (FDV(proc, fd).flags & O_NONBLOCK) != 0);
        unix_orfani_via();          /* read() closes what came with the bytes */
        return r;
    }

    if (FDV(proc, fd).type == FD_PIPE_R) {
        return pipe_leggi((int)FDV(proc, fd).inode, buf, count,
                          (FDV(proc, fd).flags & O_NONBLOCK) != 0);
    }
    if (FDV(proc, fd).type == FD_UNIX_PRESA) return ERR(ENOTCONN);   /* 0.382 */
    if (FDV(proc, fd).type == FD_INOTIFY)       /* 0.373: whole events */
        return inotify_leggi((int)FDV(proc, fd).inode, buf, count,
                             (FDV(proc, fd).flags & O_NONBLOCK) != 0);
    if (FDV(proc, fd).type == FD_EVENTFD)       /* 0.386: the 8-byte counter */
        return eventfd_leggi((int)FDV(proc, fd).inode, buf, count,
                             (FDV(proc, fd).flags & O_NONBLOCK) != 0);

    /* ! Leggere dall'estremita' SBAGLIATA e' un errore, non un'attesa. */
    if (FDV(proc, fd).type == FD_PIPE_W) return ERR(EBADF);

    /* Le due estremita' di un pty. Sono due strade diverse e non una con un
     * flag: vedi FD_PTY_M in sched.h. */
    if (FDV(proc, fd).type == FD_PTY_M)
        return pty_leggi_master((int)FDV(proc, fd).inode, buf, count,
                                (FDV(proc, fd).flags & O_NONBLOCK) != 0);
    if (FDV(proc, fd).type == FD_PTY_S) {
        if ((FDV(proc, fd).flags & 3u) == O_WRONLY) return ERR(EBADF);
        return pty_leggi_slave((int)FDV(proc, fd).inode, buf, count,
                               (FDV(proc, fd).flags & O_NONBLOCK) != 0);
    }

    /* file FAT12 */
    if (FDV(proc, fd).type == FD_FILE) {
        /* (0.330, analisi voce 46) opened for writing only: no reading */
        if ((FDV(proc, fd).flags & 3u) == O_WRONLY) return ERR(EBADF);
        /* Il driver scrivera' dentro `buf`: le sue pagine devono essere
         * gia' in RAM, o il fault avverrebbe con il lucchetto del VFS in
         * mano. Vedi vm_precarica_utente(). */
        vm_precarica_utente(IN_NUMERO(buf), count);
        {
            FileDescriptor *d   = &FDV(proc, fd);
            int             mio = fd_posizione_prendi(d);
            uint64_t       *pos = fd_pos(d);
            int32_t         n   = vfs_read((int)d->inode, buf, count, *pos);

            if (n >= 0) *pos += (uint32_t)n;
            fd_posizione_lascia(d, mio);
            return n;
        }
    }

    return ERR(EBADF);
}

/* =============================================================================
 * @EXTASKBAR (0.255): the output of background services, kept for the bar
 *
 * The user (16 October 2026): what the services print in the background -
 * WiFi, USB, automount - makes the command line unusable. While a collector
 * (/bin/extaskbar) is registered and alive, what a process marked
 * `sottofondo` writes on its console or terminal is put here instead, one
 * record per write, and the collector reads it with EXTB_LEGGI. With no
 * collector, or one that has died, nothing is captured: everything goes back
 * to the screen, which is what the user asked for when the bar is not there.
 *
 * A plain buffer, records one after the other; full, the oldest go (counted
 * in the next record's `persi`). Taken with interrupts off: writers are any
 * process, at any time.
 * ============================================================================= */
#include "extaskbar_abi.h"

static uint8_t  g_extb[EXTB_ANELLO_BYTE];
static uint32_t g_extb_usati;
static uint32_t g_extb_pid;             /* the collector, 0 = none */
static uint32_t g_extb_persi;

static void extb_sposta(uint8_t *d, const uint8_t *o, uint32_t n)
{
    uint32_t i;

    for (i = 0; i < n; i++) d[i] = o[i];        /* d < o always: forward is safe */
}

static int extb_raccoglitore_vivo(void)
{
    Process *r;

    if (g_extb_pid == 0) return 0;
    r = proc_get_by_pid(g_extb_pid);
    if (r == NULL || r->state == PROC_UNUSED || r->state == PROC_ZOMBIE) {
        g_extb_pid = 0;
        g_extb_usati = 0;
        return 0;
    }
    return 1;
}

static int extb_cattura(Process *p, const char *buf, uint32_t count)
{
    uintptr_t   eflags;
    const char *nome, *s;
    uint32_t    n, k, tot;

    if (p == NULL || !p->sottofondo || count == 0) return 0;
    if (p->pid == g_extb_pid || !extb_raccoglitore_vivo()) return 0;

    /* the program's name: the last part of its path, without ".drv" */
    for (nome = s = p->name; *s; s++) if (*s == '/') nome = s + 1;

    __asm__ volatile ("pushf; pop %0" : "=r"(eflags));
    __asm__ volatile ("cli");
    while (count > 0) {
        ExtbRecord r;

        n = count > EXTB_TESTO_MAX ? EXTB_TESTO_MAX : count;
        tot = (uint32_t)sizeof(r) + n;
        while (g_extb_usati + tot > EXTB_ANELLO_BYTE && g_extb_usati > 0) {
            const ExtbRecord *v = (const ExtbRecord *)g_extb;
            uint32_t vn = (uint32_t)sizeof(*v) + v->len;

            extb_sposta(g_extb, g_extb + vn, g_extb_usati - vn);
            g_extb_usati -= vn;
            g_extb_persi++;
        }
        r.pid   = p->pid;
        r.len   = (unsigned short)n;
        r.persi = (unsigned short)(g_extb_persi > 0xffff ? 0xffff : g_extb_persi);
        g_extb_persi = 0;
        for (k = 0; k < sizeof(r.nome) - 1 && nome[k] && !(nome[k] == '.' && nome[k + 1] == 'd'); k++)
            r.nome[k] = nome[k];
        for (; k < sizeof(r.nome); k++) r.nome[k] = 0;
        extb_sposta(g_extb + g_extb_usati, (const uint8_t *)&r, sizeof(r));
        extb_sposta(g_extb + g_extb_usati + sizeof(r), (const uint8_t *)buf, n);
        g_extb_usati += tot;
        buf += n;
        count -= n;
    }
    if (eflags & (1u << 9)) __asm__ volatile ("sti");
    return 1;
}

/* =============================================================================
 * SYS_EXTASKBAR (26) -- ebx = op, ecx, edx (lib/include/extaskbar_abi.h)
 * ============================================================================= */
int32_t sys_extaskbar(InterruptFrame *frame)
{
    uint32_t  op = (uint32_t)FR_A1(frame);
    uintptr_t a2 = (uintptr_t)FR_A2(frame);
    uint32_t  a3 = (uint32_t)FR_A3(frame);
    Process  *self = proc_get_current();
    uintptr_t eflags;

    if (self == NULL) return ERR(ESRCH);
    switch (op) {
    case EXTB_REGISTRA:
        if (self->uid != 0) return ERR(EPERM);
        if (extb_raccoglitore_vivo() && g_extb_pid != self->pid) return ERR(EBUSY);
        g_extb_pid = self->pid;
        g_extb_usati = 0;
        g_extb_persi = 0;
        self->sottofondo = 0;           /* its own output is never captured */
        return 0;
    case EXTB_LASCIA:
        if (g_extb_pid != self->pid) return ERR(EPERM);
        g_extb_pid = 0;
        g_extb_usati = 0;
        return 0;
    case EXTB_LEGGI: {
        uint8_t *dst = (uint8_t *)a2;
        uint32_t dati = 0, vn;

        if (g_extb_pid != self->pid) return ERR(EPERM);
        if (!syscall_verify_scrivi(dst, a3)) return ERR(EFAULT);
        /* ! COPIED WITH INTERRUPTS ON into a kernel bounce, never straight
         * from the ring while it may move: here the ring is only read and
         * shifted with interrupts off, record by record. */
        for (;;) {
            static uint8_t rimbalzo[sizeof(ExtbRecord) + EXTB_TESTO_MAX];
            uint32_t k;

            __asm__ volatile ("pushf; pop %0" : "=r"(eflags));
            __asm__ volatile ("cli");
            if (g_extb_usati == 0) { if (eflags & (1u << 9)) __asm__ volatile ("sti"); break; }
            vn = (uint32_t)sizeof(ExtbRecord) + ((const ExtbRecord *)g_extb)->len;
            if (dati + vn > a3) { if (eflags & (1u << 9)) __asm__ volatile ("sti"); break; }
            extb_sposta(rimbalzo, g_extb, vn);
            extb_sposta(g_extb, g_extb + vn, g_extb_usati - vn);
            g_extb_usati -= vn;
            if (eflags & (1u << 9)) __asm__ volatile ("sti");
            for (k = 0; k < vn; k++) dst[dati + k] = rimbalzo[k];
            dati += vn;
        }
        return (int32_t)dati;
    }
    case EXTB_BARRA: {
        static uint16_t celle[80];
        uint32_t k;

        if (self->uid != 0) return ERR(EPERM);
        if (a3 > 80) a3 = 80;
        if (a3 && !syscall_verify_ptr((const void *)a2, (uintptr_t)a3 * 2)) return ERR(EFAULT);
        for (k = 0; k < a3; k++) celle[k] = ((const uint16_t *)a2)[k];
        vga_barra(celle, a3);
        return 0;
    }
    case EXTB_SOTTOFONDO:
        self->sottofondo = a2 ? 1 : 0;
        return 0;
    default:
        return ERR(EINVAL);
    }
}

/* A blocking write() on a pipe or a unix end goes on until every byte is in
 * (0.388, as Linux): pipe_scrivi takes what fits now. A
 * signal or the reader gone stops it: what was written, if any, else the
 * error. Non-blocking: one call, whole up to PIPE_BUF or EAGAIN. */
static int32_t scrivi_flusso(int h, const void *buf, uint32_t n, int nonblocca)
{
    uint32_t fatto = 0;

    for (;;) {
        int32_t r = pipe_scrivi(h, (const uint8_t *)buf + fatto, n - fatto, nonblocca);

        if (r < 0) return fatto ? (int32_t)fatto : r;
        fatto += (uint32_t)r;
        if (fatto >= n || nonblocca) return (int32_t)fatto;
    }
}

/* =============================================================================
 * SYS_WRITE (4) -- Scrive su un file descriptor
 *
 * ebx = fd
 * ecx = buf*  (indirizzo buffer utente)
 * edx = count (byte da scrivere)
 *
 * Ritorna: byte scritti, o errore negativo
 * ============================================================================= */
static int32_t scrivi_su(Process *proc, int32_t fd, const char *buf, uint32_t count);

int32_t sys_write(InterruptFrame *frame)
{
    int32_t        fd    = (int32_t)FR_A1(frame);
    const char    *buf   = (const char *)FR_A2(frame);
    uint32_t       count = UT_CONTO(FR_A3(frame));
    Process       *proc  = proc_get_current();

    if (fd < 0 || fd >= FD_N(proc))          return ERR(EBADF);
    if (!conto_utente(buf, &count, 0))      return ERR(EFAULT);
    return scrivi_su(proc, fd, buf, count);
}

/* the write itself: `buf` is checked already, or is the kernel's (writev) */
static int32_t scrivi_su(Process *proc, int32_t fd, const char *buf, uint32_t count)
{
    uint32_t       i;

    if (FDV(proc, fd).type == FD_UNUSED)     return ERR(EBADF);
    if (FDV(proc, fd).type == FD_NULL) {
        /* what is written to the random device is stirred into the pool,
         * credited with nothing (as Linux); the others keep nothing */
        if (FDV(proc, fd).inode == DEVN_CASO) entropia_mescola((const uint8_t *)buf, count);
        return (int32_t)count;
    }
    if (FDV(proc, fd).type == FD_SERVIZIO)   return ERR(EBADF);   /* the libc's, see sys_read */
    if (FDV(proc, fd).type == FD_SHM) {      /* memfd as a file (D45): it grows */
        int32_t r;

        if ((FDV(proc, fd).flags & 3u) == O_RDONLY) return ERR(EBADF);
        r = shm_a(FDV(proc, fd).inode, *fd_pos(&FDV(proc, fd)), (void *)buf, count, 1);
        if (r > 0) *fd_pos(&FDV(proc, fd)) += (uint32_t)r;
        return r;
    }

    /* stdout / stderr: scrivi sulla console DEL PROCESSO, non su quella
     * visibile. Un programma che gira su una console nascosta continua a
     * disegnare nel proprio buffer e si ritrova lo schermo intatto
     * quando l'utente ci torna sopra con Alt+Fn. */
    if (FDV(proc, fd).type == FD_STDOUT ||
        FDV(proc, fd).type == FD_STDERR || FDV(proc, fd).type == FD_TTY) {
        if (extb_cattura(proc, buf, count)) return (int32_t)count;
        for (i = 0; i < count; i++) {
            vga_putchar_su(proc->console, buf[i]);
        }
        return (int32_t)count;
    }

    /* Estremita' di scrittura di una pipe. ! Puo' BLOCCARE se il buffer
     * e' pieno, e ritorna -EPIPE se non c'e' piu' nessun lettore. Blocking,
     * it ends when all is written (0.388, scrivi_flusso), as Linux. */
    /* ... and writes the other one, the one the other end reads (0.358) */
    if (FDV(proc, fd).type == FD_UNIX_PRESA) return ERR(ENOTCONN);   /* 0.382 */
    if (FDV(proc, fd).type == FD_EVENTFD)       /* 0.386: adds to the counter */
        return eventfd_scrivi((int)FDV(proc, fd).inode, buf, count,
                              (FDV(proc, fd).flags & O_NONBLOCK) != 0);
    if (FDV(proc, fd).type == FD_UNIX) {
        return scrivi_flusso((int)FDV(proc, fd).inode2, buf, count,
                             (FDV(proc, fd).flags & O_NONBLOCK) != 0);
    }

    if (FDV(proc, fd).type == FD_PIPE_W) {
        return scrivi_flusso((int)FDV(proc, fd).inode, buf, count,
                             (FDV(proc, fd).flags & O_NONBLOCK) != 0);
    }

    /* ! Scrivere sull'estremita' SBAGLIATA e' un errore. */
    if (FDV(proc, fd).type == FD_PIPE_R) return ERR(EBADF);

    /* ! SCRIVERE NEL MASTER VUOL DIRE BATTERE UN TASTO, non stampare: quei
     * byte passano dalla disciplina di linea. Scrivere nello slave e' l'uscita
     * di un programma, e non viene toccata da nessuno. */
    if (FDV(proc, fd).type == FD_PTY_M)
        return pty_scrivi_master((int)FDV(proc, fd).inode, buf, count);
    if (FDV(proc, fd).type == FD_PTY_S) {
        if ((FDV(proc, fd).flags & 3u) == O_RDONLY) return ERR(EBADF);
        if (extb_cattura(proc, buf, count)) return (int32_t)count;
        return pty_scrivi_slave((int)FDV(proc, fd).inode, buf, count);
    }

    /* file FAT12 */
    if (FDV(proc, fd).type == FD_FILE) {
        /* =====================================================================
         * O_APPEND: si scrive sempre IN FONDO, e la posizione si rilegge a
         * ogni scrittura.
         *
         * ! IL FLAG ERA ACCETTATO E NON FACEVA NIENTE. vfs_open lo ammetteva
         * fra i flag validi, sys_open lo copiava nel descrittore, e poi la
         * posizione partiva da zero come per ogni altro file: `>>` della shell
         * SOVRASCRIVEVA invece di accodare. Un flag accettato e ignorato e' la
         * forma peggiore di questo difetto — chi lo passa ha ogni ragione di
         * credere che sia stato onorato, e se ne accorge dai dati persi.
         *
         * ! SI RILEGGE LA DIMENSIONE A OGNI WRITE invece di posizionarsi una
         * volta all'apertura. Costa una fstat per scrittura e in cambio fa la
         * cosa che O_APPEND promette: due processi che accodano allo stesso
         * file di registro non si sovrascrivono a vicenda. Con la posizione
         * fissata all'apertura, il secondo scriverebbe sopra il primo — e solo
         * quando i due capitano insieme, cioe' di rado e senza un motivo
         * visibile.
         * ===================================================================== */
        /* ! OPENED READ-ONLY WAS WRITABLE (0.330, analisi voce 46): open
         * /boot/utenti with O_RDONLY, then write() went through, and anyone
         * was root. O_RDONLY is 0: compare the access bits, not the flag. */
        if ((FDV(proc, fd).flags & 3u) == O_RDONLY) return ERR(EBADF);
        /* Stessa ragione di sys_read, dall'altro verso: il driver LEGGE
         * da `buf`, e una pagina assente farebbe faultare lui. */
        vm_precarica_utente(IN_NUMERO(buf), count);
        {
            FileDescriptor *d   = &FDV(proc, fd);
            int             mio = fd_posizione_prendi(d);
            uint64_t       *pos = fd_pos(d);
            int32_t         n;

            if (d->flags & O_APPEND) {
                n = vfs_accoda((int)d->inode, buf, count, pos, proc->fdt->fsize);
                if (n == ERR(EFBIG) && *pos >= proc->fdt->fsize) n = limite_supera(proc);
            } else if ((n = limite_file(proc, *pos, &count)) == 0)
                n = vfs_write((int)d->inode, buf, count, *pos);
            if (n >= 0) *pos += (uint32_t)n;
            fd_posizione_lascia(d, mio);
            return n;
        }
    }

    return ERR(EBADF);
}

/* =============================================================================
 * SYS_OPEN (5) -- Apre/crea un file
 *
 * ebx = path*  (stringa percorso, null-terminated)
 * ecx = flags  (O_RDONLY, O_WRONLY, O_RDWR, O_CREAT, ...)
 * edx = mode   (permessi, non usati per ora)
 *
 * Ritorna: fd >= 0 successo, errore negativo
 * ============================================================================= */
static uint32_t umask_di(Process *p);     /* below, with SYS_UMASK (0.388) */

int32_t sys_open(InterruptFrame *frame)
{
    const char *path  = (const char *)FR_A1(frame);
    uint32_t    flags = FR_A2(frame);
    Process    *proc  = proc_get_current();
    int         free_fd;
    int         inode;

    free_fd = find_free_fd(proc);
    if (free_fd < 0) return ERR(EMFILE);

    /* ! find_free_fd ALREADY TOOK IT (22/11, see fd_libero): the lines below
     * only say it again. */
    /* ! THE NUMBER IS TAKEN NOW, BEFORE vfs_open (kernel 0.294). vfs_open can
     * sleep on the filesystem lock, the descriptor table belongs to the whole
     * process, and a slot still FD_UNUSED was handed to a second thread. Two
     * threads then shared one number: the first close gave the other EBADF,
     * and SQLite said "disk I/O error" (Firefox on the CQ60,
     * tools/prova_sqlite_io.sh with 4 threads). FD_SERVIZIO: taken, not
     * usable, and read and write answer EBADF until it is a file. */
    FDV(proc, free_fd).type        = FD_SERVIZIO;
    FDV(proc, free_fd).flags       = 0;
    FDV(proc, free_fd).offset      = 0;
    FDV(proc, free_fd).inode       = 0;
    FDV(proc, free_fd).driver_data = NULL;

    /* Risolvi eventuali percorsi relativi contro la directory corrente */
    {
        char abs[PERCORSO_MAX];
        uint32_t coda;
        int32_t  e = risolvi_coda(path, abs, sizeof(abs), &coda);

        /* O_CREAT makes files, and "new/" cannot be one: as Linux */
        if (e == 0 && (flags & O_CREAT) && (coda & (CODA_BARRA | CODA_PUNTO | CODA_DUE))) e = ERR(EISDIR);
        if (e == 0) e = percorso_cartella(abs, coda);
        if (e != 0) {
            FDV(proc, free_fd).type = FD_UNUSED;
            fd_rilasciato(proc, free_fd);
            return e;
        }
        /* ! /dev/tty (0.389, voce 173): the controlling terminal, by the
         * rule /proc's tty_nr uses. Since L11 the real one, wherever fds 0-2
         * point; a program without (a daemon after setsid) is ENXIO. */
        if (nome_e(abs, "/dev/tty")) {
            uint32_t tty = tty_di_controllo(proc);

            if (tty == 0 || (TTY_E_PTY(tty) && !pty_esiste(tty - 0x10000u))) {
                FDV(proc, free_fd).type = FD_UNUSED;
                fd_rilasciato(proc, free_fd);
                return ERR(ENXIO);
            }
            if (TTY_E_PTY(tty)) {
                pty_apri_riferimento((int)(tty - 0x10000u), 0);
                FDV(proc, free_fd).type = FD_PTY_S;
                FDV(proc, free_fd).inode = tty - 0x10000u;
            } else {
                FDV(proc, free_fd).type = FD_TTY;
                FDV(proc, free_fd).inode = tty - 1u;
            }
            FDV(proc, free_fd).flags       = (uint32_t)flags;
            FDV(proc, free_fd).offset      = 0;
            FDV(proc, free_fd).inode2      = 0;
            FDV(proc, free_fd).driver_data = NULL;
            return free_fd;
        }
        if (dev_speciale(abs) >= 0) {
            FDV(proc, free_fd).type   = FD_NULL;
            FDV(proc, free_fd).flags  = flags;
            FDV(proc, free_fd).offset = 0;
            FDV(proc, free_fd).inode  = (uint32_t)dev_speciale(abs);
            return free_fd;
        }
        /* ! /proc/self/fd/N OF A MEMORY DESCRIPTOR IS THAT MEMORY AGAIN
         * (0.366, voce 115), as on Linux: Gecko makes its "frozen" read-only
         * handle exactly so, and hands it to a content process. The access
         * can only shrink - a read-only one does not open for writing
         * (EACCES) - and its pages map PG_CONDIVISA_RO. Other kinds keep
         * the /proc text file they had. */
        {
            int n = proc_fd_proprio(abs, proc->pid);

            if (n >= 0 && n < FD_N(proc) && FDV(proc, n).type == FD_SHM) {
                uint32_t ha = FDV(proc, n).flags & 3u, vuole = flags & 3u;

                if (vuole != O_RDONLY && ha == O_RDONLY) {
                    FDV(proc, free_fd).type = FD_UNUSED;
                    fd_rilasciato(proc, free_fd);
                    return ERR(EACCES);
                }
                shmfd_apri((int)FDV(proc, n).inode);
                FDV(proc, free_fd).flags  = vuole | (flags & O_CLOEXEC);
                FDV(proc, free_fd).offset = 0;
                FDV(proc, free_fd).inode  = FDV(proc, n).inode;
                FDV(proc, free_fd).inode2 = 0;
                FDV(proc, free_fd).type   = FD_SHM;
                return free_fd;
            }
        }
        /* (0.318) /dev/ptmx: a new pair, its master; /dev/pts/N: the slave
         * of pair N, once unlocked. See dev_pty_nome. */
        {
            int32_t n = dev_pty_nome(abs);
            int     h;
            int32_t r;

            if (n != -2) {
                if (n == -1) r = pty_apri_ptmx(&h);
                else { r = pty_apri_slave((uint32_t)n, (uint32_t)flags & 3u); h = (int)n; }
                if (r < 0) {
                    FDV(proc, free_fd).type = FD_UNUSED;
                    fd_rilasciato(proc, free_fd);
                    return r;
                }
                FDV(proc, free_fd).type        = (n == -1) ? FD_PTY_M : FD_PTY_S;
                /* the master both ways; the slave as asked (0.367): the
                 * permission was checked for that, no more */
                FDV(proc, free_fd).flags       = (n == -1) ? ((flags & ~(uint32_t)0x3u) | O_RDWR) : (uint32_t)flags;
                FDV(proc, free_fd).offset      = 0;
                FDV(proc, free_fd).inode       = (uint32_t)h;
                FDV(proc, free_fd).driver_data = NULL;
                FDV(proc, free_fd).flags      &= ~(uint32_t)O_NOCTTY;
                /* the first terminal a session leader opens is its own (L11) */
                if (n != -1 && !(flags & O_NOCTTY)) sessione_prende_tty(proc, TTY_PTY(h));
                return free_fd;
            }
        }
        /* ! A NAMED FIFO IS A PIPE (0.388, D29): every open of the node is
         * an end of the same pipe, with Linux's waits (pipe_fifo_apri).
         * O_CREAT|O_EXCL on it is still EEXIST, from vfs_open. */
        if (!((flags & O_CREAT) && (flags & O_EXCL))) {
            VfsStat st;

            if (vfs_stat_utente(abs, &st) == 0 && (st.modo & 0xF000u) == 0x1000u) {
                uint32_t acc  = flags & 3u;
                int      modo = acc == O_WRONLY ? PIPE_FIFO_W : acc == O_RDWR ? PIPE_FIFO_RW : PIPE_FIFO_R;
                int32_t  h    = vfs_puo(abs, acc == O_WRONLY ? 2u : acc == O_RDWR ? 6u : 4u);

                if (h == 0) h = pipe_fifo_apri(st.ident, modo, (flags & O_NONBLOCK) != 0);
                if (h < 0) {
                    FDV(proc, free_fd).type = FD_UNUSED;
                    fd_rilasciato(proc, free_fd);
                    return h;
                }
                FDV(proc, free_fd).flags       = flags;
                FDV(proc, free_fd).offset      = 0;
                FDV(proc, free_fd).inode       = (uint32_t)h;
                /* read-write: an FD_UNIX end whose two pipes are the same one
                 * (a socketpair's never are: fstat tells them by that) */
                FDV(proc, free_fd).inode2      = (uint32_t)h;
                FDV(proc, free_fd).driver_data = NULL;
                FDV(proc, free_fd).type        = modo == PIPE_FIFO_R ? FD_PIPE_R :
                                                 modo == PIPE_FIFO_W ? FD_PIPE_W : FD_UNIX;
                return free_fd;
            }
        }
        {
            uint32_t m = FR_A3(frame);          /* the mode, with EXOS_MODO_DATO (0.388) */

            m = ((m & EXOS_MODO_TAG) == EXOS_MODO_DATO ? (m & 07777u) : 0666u) & ~umask_di(proc);
            inode = vfs_open_modo(abs, (uint32_t)flags & ~(uint32_t)O_CLOEXEC, m);
        }
    }
    if (inode < 0) {                       /* Propaga errore */
        FDV(proc, free_fd).type = FD_UNUSED;
        fd_rilasciato(proc, free_fd);
        return (int32_t)inode;
    }

    FDV(proc, free_fd).type   = FD_FILE;
    FDV(proc, free_fd).flags  = flags;
    FDV(proc, free_fd).offset = 0;
    FDV(proc, free_fd).inode  = (uint32_t)inode;

    klog(LOG_DEBUG, "SYSCALL open('%s') -> fd=%d", path, free_fd);
    return free_fd;
}

/* What a descriptor holds goes back: the VFS reference of a file, one end of
 * a pipe, one side of a pty. The slot itself is left to the caller, who is
 * about to overwrite it (dup2, the redirections of sys_spawn).
 *
 * ! WITHOUT IT A CGI LEFT THE ERROR LOG OPEN FOR EVER (28 October 2026).
 * sys_spawn first gives the child the parent's 0, 1 and 2 with a reference
 * each, then applies the redirections the caller asked for over them; the
 * inherited reference was never given back. Apache runs every CGI with its
 * three std descriptors redirected while its own 2 is logs/error_log: one
 * reference more per request, and after `httpd -k stop` the disk would not
 * unmount ("in use"). */
/* One more descriptor on an end of a unix pair (dup, fork, spawn): both of
 * its pipes count it, or the first close would tell the other end «gone». */
static void unix_conta(const FileDescriptor *d)
{
    pipe_apri_lettore((int)d->inode);
    pipe_apri_scrittore((int)d->inode2);
}

/* =============================================================================
 * ! DESCRIPTORS ON THE WAY (SCM_RIGHTS, 0.358, voce 115)
 *
 * sendmsg on a unix end copies the descriptors into an attachment of the
 * pipe (pipe.h, PipeAllegato) with one more reference each, as dup would
 * take: from that moment the sender may close its own, and what it points to
 * stays alive until the receiver has it, or until nobody can receive it any
 * more. recvmsg puts them into the receiver's table, numbers of its own.
 *
 * Only what the kernel holds can travel. An epoll set, a zone of the libc
 * (FD_SERVIZIO) are tables of the sender's libc: in another process the
 * number would mean nothing. Those give EOPNOTSUPP, said in the log, not a
 * number that points nowhere. ! A SOCKET OF ip.drv TRAVELS AS A TICKET
 * (0.397, vsftpd): the libc puts BIGLIETTO_BIT | id in the array in place
 * of its number, see kernel/include/biglietto.h; here it is a FD_SERVIZIO
 * whose inode is the ticket.
 *
 * ! A cycle (an end sent over itself and never received) is not collected,
 * as Linux does with its garbage collector: those pipes stay until reboot.
 * ! SO THERE IS A CEILING (0.367, debug/bug_UNIX001): the descriptors on the
 * way, per uid, no more than its RLIMIT_NOFILE, as Linux's
 * too_many_unix_fds, and no more than one per 128 KB of RAM: here
 * RLIMIT_NOFILE is one per 2 KB, and a cycle keeps two pipes of 4 KB in
 * the kernel, so that alone would let a user pin four times the RAM. With
 * this, at most ~1/16 of it; Firefox has a few dozen on the way. Until 0.367 four calls in a loop filled the kernel's
 * memory, pages that never go to swap, and nothing could start any more.
 * Counted from the kmalloc of an attachment to its kfree, the two places
 * below; root is not counted. The collection is 4.2 of that file.
 * ============================================================================= */
typedef struct {
    PipeAllegato   t;               /* t.n descriptors follow */
    uint32_t       uid, contati;    /* whose, and how many it counts (0.367) */
    FileDescriptor d[];
} UnixAllegato;

typedef struct UnixVolo {
    struct UnixVolo *dopo;
    uint32_t         uid, n;
} UnixVolo;
static UnixVolo *g_unix_volo;       /* one per uid that ever sent; never freed */

static UnixVolo *unix_volo(uint32_t uid, int crea)
{
    UnixVolo *v;

    for (v = g_unix_volo; v != NULL; v = v->dopo)
        if (v->uid == uid) return v;
    if (!crea) return NULL;
    v = (UnixVolo *)kmalloc(sizeof(*v));
    if (v == NULL) return NULL;
    v->uid = uid;
    v->n = 0;
    v->dopo = g_unix_volo;
    g_unix_volo = v;
    return v;
}

/* the attachment goes: its descriptors no longer count for its sender */
static void unix_volo_rendi(UnixAllegato *a)
{
    UnixVolo *v;

    if (a->contati == 0) return;
    v = unix_volo(a->uid, 0);
    if (v) v->n = v->n > a->contati ? v->n - a->contati : 0;
    a->contati = 0;
}

/* one more reference to what d points to; 0 or -errno */
static int32_t fd_riferimento(const FileDescriptor *d)
{
    switch (d->type) {
    case FD_FILE:   { int r = vfs_dup((int)d->inode); return r < 0 ? r : 0; }
    case FD_PIPE_R: pipe_apri_lettore((int)d->inode);          return 0;
    case FD_PIPE_W: pipe_apri_scrittore((int)d->inode);        return 0;
    case FD_UNIX:   unix_conta(d);                             return 0;
    case FD_SHM:    shmfd_apri((int)d->inode);                 return 0;
    case FD_INOTIFY: inotify_apri((int)d->inode);              return 0;
    case FD_EVENTFD: eventfd_apri((int)d->inode);              return 0;
    case FD_UNIX_PRESA: unixn_apri((int)d->inode);             return 0;
    case FD_PTY_M:  pty_apri_riferimento((int)d->inode, 1);    return 0;
    case FD_PTY_S:  pty_apri_riferimento((int)d->inode, 0);    return 0;
    case FD_NULL: case FD_STDIN: case FD_STDOUT: case FD_STDERR: case FD_TTY: return 0;
    default:        return ERR(EOPNOTSUPP);    /* FD_SERVIZIO, FD_DRIVER */
    }
}

/* ... and that reference given back, with no process to give it back for */
static void fd_riferimento_via(const FileDescriptor *d)
{
    switch (d->type) {
    case FD_FILE:   vfs_close((int)d->inode);                  break;
    case FD_PIPE_R: pipe_chiudi_lettore((int)d->inode);        break;
    case FD_PIPE_W: pipe_chiudi_scrittore((int)d->inode);      break;
    case FD_UNIX:   pipe_chiudi_lettore((int)d->inode);
                    pipe_chiudi_scrittore((int)d->inode2);     break;
    case FD_SHM:    shmfd_chiudi((int)d->inode);               break;
    case FD_INOTIFY: inotify_chiudi((int)d->inode);            break;
    case FD_EVENTFD: eventfd_chiudi((int)d->inode);            break;
    case FD_UNIX_PRESA: unixn_chiudi((int)d->inode);           break;
    case FD_PTY_M:  pty_chiudi((int)d->inode, 1);              break;
    case FD_PTY_S:  pty_chiudi((int)d->inode, 0);              break;
    case FD_SERVIZIO: bigl_perso(d->inode);                    break;   /* only on the way */
    default:        break;
    }
}

static void unix_allegato_via(UnixAllegato *a)
{
    uint32_t i;

    pipe_allegato_aspetta(&a->t);
    for (i = 0; i < a->t.n; i++) fd_riferimento_via(&a->d[i]);
    unix_volo_rendi(a);
    kfree(a);
}

/* The attachments nobody will receive (pipe_allegati_orfani). Interrupts
 * on: closing them takes other locks, and may make new orphans (an end that
 * travelled was the last reader of another pipe), hence the loop. */
static void unix_orfani_via(void)
{
    PipeAllegato *l;

    while ((l = pipe_allegati_orfani()) != NULL) {
        while (l) {
            PipeAllegato *dopo = l->dopo;

            unix_allegato_via((UnixAllegato *)l);
            l = dopo;
        }
    }
}

static void fd_lascia(Process *p, int fd)
{
    asinc_dimentica(p->fdt, fd);        /* its owner and signal (0.394) */
    switch (FDV(p, fd).type) {
    case FD_UNIX:
        pipe_chiudi_lettore((int)FDV(p, fd).inode);
        pipe_chiudi_scrittore((int)FDV(p, fd).inode2);
        unix_orfani_via();          /* what was on its way to this end */
        break;
    case FD_SHM:    shmfd_chiudi((int)FDV(p, fd).inode);          break;
    case FD_INOTIFY: inotify_chiudi((int)FDV(p, fd).inode);       break;
    case FD_EVENTFD: eventfd_chiudi((int)FDV(p, fd).inode);       break;
    case FD_UNIX_PRESA: unixn_chiudi((int)FDV(p, fd).inode);      break;
    case FD_FILE:   vfs_close_di((int)FDV(p, fd).inode, p->fdt);  break;
    case FD_PIPE_R: pipe_chiudi_lettore((int)FDV(p, fd).inode);   break;
    case FD_PIPE_W: pipe_chiudi_scrittore((int)FDV(p, fd).inode); break;
    case FD_PTY_M:  pty_chiudi((int)FDV(p, fd).inode, 1);         break;
    case FD_PTY_S:  pty_chiudi((int)FDV(p, fd).inode, 0);         break;
    default:        break;
    }
}

/* =============================================================================
 * SYS_CLOSE (6) -- Chiude un file descriptor
 *
 * ebx = fd
 * ============================================================================= */
int32_t sys_close(InterruptFrame *frame)
{
    int32_t  fd   = (int32_t)FR_A1(frame);
    Process *proc = proc_get_current();

    if (fd < 0 || fd >= FD_N(proc))      return ERR(EBADF);
    if (FDV(proc, fd).type == FD_UNUSED) return ERR(EBADF);
    /* Non chiudere stdin/stdout/stderr */
    if (fd <= 2)                          return ERR(EBADF);

    /* ! CHIUDERE UN'ESTREMITA' DI PIPE NON E' SOLO CONTABILITA': e' anche
     * cio' che sveglia chi dorme dall'altra parte. Senza, `cmd1 | cmd2`
     * con cmd1 che finisce lascia cmd2 fermo per sempre ad aspettare byte
     * che nessuno scrivera'. Vedi kernel/ipc/pipe.c. */
    fd_lascia(proc, fd);

    FDV(proc, fd).type        = FD_UNUSED;
    FDV(proc, fd).flags       = 0;
    FDV(proc, fd).offset      = 0;
    FDV(proc, fd).inode       = 0;
    FDV(proc, fd).driver_data = NULL;
    fd_rilasciato(proc, fd);

    return 0;
}

/* =============================================================================
 * SYS_DUP (41) / SYS_DUP2 (63) / SYS_FCNTL (55)
 *
 * PERCHE' ESISTONO. Sono la prima cosa che ha chiesto del codice di terzi
 * vero: `ar`, `objcopy` e `arsup` di binutils fanno tutti e tre lo stesso
 * gesto — `fd = dup(fd)` prima di chiudere l'oggetto BFD che possiede
 * l'originale — per tenere il file aperto oltre la close() di qualcun
 * altro. Senza dup() quel file si chiude e il rinomina finale scrive in un
 * descrittore morto.
 *
 * ! DALLA 0.326 LA POSIZIONE E' CONDIVISA, come su POSIX: sta nell'handle
 * del VFS (VfsPosizione), che dup gia' condivide. Quel che segue e' com'era
 * prima, e perche' andava cambiato (voce 94).
 *
 * Qui l'offset sta nel descrittore del processo (FileDescriptor.offset),
 * non in un oggetto "file aperto" intermedio: due fd duplicati condividono
 * il FILE — cioe' l'handle VFS, che e' quel che serve perche' resti aperto
 * — ma ognuno si ricorda dove era arrivato. Su Linux una read() da uno dei
 * due sposta anche l'altro.
 *
 * Non e' una svista: metterlo in comune vorrebbe dire spostare l'offset
 * dentro VfsFile, e quindi cambiare la firma di vfs_read/vfs_write e la
 * gestione della posizione di fat12.c, che la tiene per conto suo
 * nell'handle. Il codice che ci gira sopra oggi non se ne accorge —
 * binutils, nell'unico punto in cui legge da un fd duplicato, fa prima un
 * lseek(SEEK_SET) esplicito (rename.c: simple_copy). Il giorno che
 * arrivera' una pipe, o una shell che scrive in append da due fd, questa
 * diventera' la cosa da sistemare per prima.
 * ============================================================================= */

/* Il corpo comune: mette in `nuovo` una copia del descrittore `vecchio`.
 * Chiude cio' che c'era in `nuovo`, come vuole dup2. */
static int32_t fd_duplica(Process *proc, int vecchio, int nuovo)
{
    if (vecchio < 0 || vecchio >= FD_N(proc) || nuovo < 0)
        return ERR(EBADF);
    /* dup2 onto a number the table does not reach yet: it grows to it, as
     * long as it stays under the program's limit (POSIX says EBADF). */
    if (nuovo >= FD_N(proc) && fd_assicura(proc, nuovo) < 0)
        return ERR(EBADF);
    if (FDV(proc, vecchio).type == FD_UNUSED) return ERR(EBADF);
    if (vecchio == nuovo) return nuovo;

    /* Il riferimento in piu' si prende PRIMA di chiudere il vecchio
     * contenuto di `nuovo`: se i due fd guardassero lo stesso file, farlo
     * al contrario lo chiuderebbe e il dup successivo troverebbe un handle
     * morto. */
    if (FDV(proc, vecchio).type == FD_FILE) {
        int r = vfs_dup((int)FDV(proc, vecchio).inode);
        if (r < 0) return (int32_t)r;
    }
    /* Le pipe hanno il loro conteggio, uno per estremita': duplicare un
     * descrittore di pipe senza incrementarlo farebbe credere alla pipe di
     * avere meno estremita' aperte di quante ne ha, e la prima close()
     * annuncerebbe la fine dei dati a chi legge. */
    if (FDV(proc, vecchio).type == FD_PIPE_R)
        pipe_apri_lettore((int)FDV(proc, vecchio).inode);
    if (FDV(proc, vecchio).type == FD_PIPE_W)
        pipe_apri_scrittore((int)FDV(proc, vecchio).inode);
    if (FDV(proc, vecchio).type == FD_UNIX) unix_conta(&FDV(proc, vecchio));
    if (FDV(proc, vecchio).type == FD_SHM)  shmfd_apri((int)FDV(proc, vecchio).inode);
    if (FDV(proc, vecchio).type == FD_INOTIFY) inotify_apri((int)FDV(proc, vecchio).inode);
    if (FDV(proc, vecchio).type == FD_EVENTFD) eventfd_apri((int)FDV(proc, vecchio).inode);
    if (FDV(proc, vecchio).type == FD_UNIX_PRESA) unixn_apri((int)FDV(proc, vecchio).inode);
    /* and a pty counts its descriptors too (it was missing until 0.283) */
    if (FDV(proc, vecchio).type == FD_PTY_M)
        pty_apri_riferimento((int)FDV(proc, vecchio).inode, 1);
    if (FDV(proc, vecchio).type == FD_PTY_S)
        pty_apri_riferimento((int)FDV(proc, vecchio).inode, 0);

    /* Qui `nuovo` puo' essere 0, 1 o 2: e' il caso della redirezione, ed e'
     * l'unico modo di farla. sys_close li rifiuta apposta, perche' un
     * programma che chiude stdout e basta resterebbe senza uscita; chi
     * arriva da dup2 una sostituzione ce l'ha gia' pronta. */
    fd_lascia(proc, nuovo);

    FDV(proc, nuovo) = FDV(proc, vecchio);
    FDV(proc, nuovo).flags &= ~(uint32_t)O_CLOEXEC;    /* POSIX: dup clears it */
    return nuovo;
}

/* =============================================================================
 * SYS_PIPE (42) — due descrittori collegati
 *
 * ebx = int fd[2]*, dove finiscono lettura (fd[0]) e scrittura (fd[1]).
 *
 * ! I DUE DESCRITTORI SI ASSEGNANO INSIEME O NON SI ASSEGNANO. Se il
 * secondo non si trova, il primo va restituito: lasciarne uno appeso
 * consumerebbe un posto in tabella e terrebbe viva una pipe che nessuno
 * puo' piu' usare.
 *
 * ! E SI SCRIVONO NELLA MEMORIA UTENTE PER ULTIMI, dopo che tutto il
 * resto e' riuscito: un fallimento a meta' lascerebbe il chiamante con un
 * numero valido e uno no, senza modo di sapere quale.
 * ============================================================================= */
int32_t sys_pipe(InterruptFrame *frame)
{
    int32_t *ufd  = (int32_t *)FR_A1(frame);
    Process *proc = proc_get_current();
    int      h, r = -1, w = -1;

    if (!syscall_verify_scrivi(ufd, 2 * sizeof(int32_t))) return ERR(EFAULT);

    h = pipe_crea();
    if (h < 0) return (int32_t)h;

    r = find_free_fd(proc);
    if (r < 0) {
        pipe_chiudi_lettore(h);
        pipe_chiudi_scrittore(h);
        return ERR(EMFILE);
    }
    /* Si occupa subito il posto, o find_free_fd lo ridarebbe una seconda
     * volta per l'estremita' di scrittura. */
    FDV(proc, r).type        = FD_PIPE_R;
    FDV(proc, r).flags       = O_RDONLY;
    FDV(proc, r).offset      = 0;
    FDV(proc, r).inode       = (uint32_t)h;
    FDV(proc, r).driver_data = NULL;

    w = find_free_fd(proc);
    if (w < 0) {
        FDV(proc, r).type = FD_UNUSED;
        fd_rilasciato(proc, r);
        pipe_chiudi_lettore(h);
        pipe_chiudi_scrittore(h);
        return ERR(EMFILE);
    }
    FDV(proc, w).type        = FD_PIPE_W;
    FDV(proc, w).flags       = O_WRONLY;
    FDV(proc, w).offset      = 0;
    FDV(proc, w).inode       = (uint32_t)h;
    FDV(proc, w).driver_data = NULL;

    ufd[0] = r;
    ufd[1] = w;

    klog(LOG_DEBUG, "SYSCALL pipe: PID %u -> fd %d (lettura) e %d (scrittura), "
         "pipe %d", proc->pid, r, w, h);
    return 0;
}

/* =============================================================================
 * SYS_SOCKETPAIR (276) - two connected ends of a unix socket (0.358, voce 115)
 *
 * Two pipes: `ab` carries what end A writes to B, `ba` the other way. Each
 * pipe is born with one reader and one writer, which are exactly the two
 * ends: A reads ba and writes ab, B reads ab and writes ba. See FD_UNIX in
 * sched.h.
 * ============================================================================= */
int32_t sys_socketpair(InterruptFrame *frame)
{
    int32_t *ufd  = (int32_t *)FR_A1(frame);
    uint32_t fl   = FR_A2(frame) & (O_NONBLOCK | O_CLOEXEC);
    Process *proc = proc_get_current();
    int      ab, ba, a, b;

    if (!syscall_verify_scrivi(ufd, 2 * sizeof(int32_t))) return ERR(EFAULT);

    ab = pipe_crea();
    if (ab < 0) return (int32_t)ab;
    ba = pipe_crea();
    if (ba < 0) {
        pipe_chiudi_lettore(ab);
        pipe_chiudi_scrittore(ab);
        return (int32_t)ba;
    }

    a = find_free_fd(proc);
    if (a < 0) goto senza_posto;
    FDV(proc, a).type        = FD_UNIX;    /* taken now, or b would get it */
    FDV(proc, a).flags       = O_RDWR | fl;
    FDV(proc, a).offset      = 0;
    FDV(proc, a).inode       = (uint32_t)ba;
    FDV(proc, a).inode2      = (uint32_t)ab;
    FDV(proc, a).driver_data = NULL;

    b = find_free_fd(proc);
    if (b < 0) {
        FDV(proc, a).type = FD_UNUSED;
        fd_rilasciato(proc, a);
        goto senza_posto;
    }
    FDV(proc, b).type        = FD_UNIX;
    FDV(proc, b).flags       = O_RDWR | fl;
    FDV(proc, b).offset      = 0;
    FDV(proc, b).inode       = (uint32_t)ab;
    FDV(proc, b).inode2      = (uint32_t)ba;
    FDV(proc, b).driver_data = NULL;

    ufd[0] = a;
    ufd[1] = b;
    klog(LOG_DEBUG, "SYSCALL socketpair: PID %u -> fd %d e %d (pipe %d, %d)",
         proc->pid, a, b, ab, ba);
    return 0;

senza_posto:
    pipe_chiudi_lettore(ab);
    pipe_chiudi_scrittore(ab);
    pipe_chiudi_lettore(ba);
    pipe_chiudi_scrittore(ba);
    return ERR(EMFILE);
}

/* =============================================================================
 * SYS_UNIX_PRESA (294) - unix sockets with a name (0.382): see syscall.h and
 * kernel/include/unixnome.h
 * ============================================================================= */

/* the sockaddr_un's path made into the key: an absolute path (relative to the
 * cwd, as Linux), or the abstract name with its leading zero as it is */
static int32_t unixp_chiave(const char *nome, uint32_t l, char *chiave, uint32_t *lchiave)
{
    char     p[PERCORSO_MAX];
    uint32_t i;

    if (l == 0 || l > 108u) return ERR(EINVAL);
    if (!syscall_verify_ptr(nome, l)) return ERR(EFAULT);
    if (nome[0] == '\0') {
        for (i = 0; i < l; i++) chiave[i] = nome[i];
        *lchiave = l;
        return 0;
    }
    for (i = 0; i < l && nome[i]; i++) p[i] = nome[i];
    p[i] = '\0';
    if (i == 0) return ERR(EINVAL);
    if (resolve_path(p, chiave, PERCORSO_MAX) != 0) return ERR(EINVAL);
    for (i = 0; chiave[i]; i++) ;
    *lchiave = i;
    return 0;
}

int32_t sys_unix_presa(InterruptFrame *frame)
{
    Process *proc = proc_get_current();
    uint32_t op   = FR_A1(frame);
    int32_t  fd   = (int32_t)FR_A2(frame);
    char     chiave[PERCORSO_MAX];
    uint32_t lchiave = 0;
    int32_t  r;
    int      leggi, scrivi;

    if (op == UNIXP_CREA) {
        uint32_t fl = FR_A2(frame);
        int      h, nfd;

        if (fl & ~(uint32_t)(O_NONBLOCK | O_CLOEXEC)) return ERR(EINVAL);
        if ((h = unixn_crea()) < 0) return (int32_t)h;
        nfd = find_free_fd(proc);
        if (nfd < 0) { unixn_chiudi(h); return ERR(EMFILE); }
        FDV(proc, nfd).type        = FD_UNIX_PRESA;
        FDV(proc, nfd).flags       = O_RDWR | fl;
        FDV(proc, nfd).offset      = 0;
        FDV(proc, nfd).inode       = (uint32_t)h;
        FDV(proc, nfd).inode2      = 0;
        FDV(proc, nfd).driver_data = NULL;
        return nfd;
    }

    if (fd < 0 || fd >= FD_N(proc) || FDV(proc, fd).type == FD_UNUSED) return ERR(EBADF);

    if (op == UNIXP_SPEGNI) {
        uint32_t come = FR_A3(frame);

        if (FDV(proc, fd).type == FD_UNIX_PRESA) return ERR(ENOTCONN);
        if (FDV(proc, fd).type != FD_UNIX) return ERR(ENOTSOCK);
        if (come > 2) return ERR(EINVAL);
        if (come == 0 || come == 2) pipe_spegni((int)FDV(proc, fd).inode, 0);
        if (come == 1 || come == 2) pipe_spegni((int)FDV(proc, fd).inode2, 1);
        return 0;
    }
    if (op == UNIXP_PARI) {
        if (FDV(proc, fd).type == FD_UNIX) return 0;
        return FDV(proc, fd).type == FD_UNIX_PRESA ? ERR(ENOTCONN) : ERR(ENOTSOCK);
    }
    if (op == UNIXP_ASCOLTA_E) {
        if (FDV(proc, fd).type == FD_UNIX) return 0;
        if (FDV(proc, fd).type != FD_UNIX_PRESA) return ERR(ENOTSOCK);
        interrupts_disable();
        r = unixn_ascolta_locked((int)FDV(proc, fd).inode);
        interrupts_enable();
        return r;
    }
    if (op == UNIXP_NOME) {
        char    *buf  = (char *)FR_A3(frame);
        uint32_t room = FR_A4(frame);

        if (FDV(proc, fd).type == FD_UNIX) return 0;    /* an end: unnamed */
        if (FDV(proc, fd).type != FD_UNIX_PRESA) return ERR(ENOTSOCK);
        if (room > 108u) room = 108u;
        if (room && !syscall_verify_scrivi(buf, room)) return ERR(EFAULT);
        r = (int32_t)unixn_nome((int)FDV(proc, fd).inode, chiave, room);
        { int32_t i; for (i = 0; i < r; i++) buf[i] = chiave[i]; }
        return r;
    }

    if (FDV(proc, fd).type == FD_UNIX)
        return (op == UNIXP_CONNETTI) ? ERR(EISCONN) : ERR(EINVAL);
    if (FDV(proc, fd).type != FD_UNIX_PRESA) return ERR(ENOTSOCK);

    switch (op) {
    case UNIXP_LEGA:
        r = unixp_chiave((const char *)FR_A3(frame), FR_A4(frame), chiave, &lchiave);
        if (r < 0) return r;
        {
            const char *dato = (const char *)FR_A3(frame);
            uint32_t    ldato = 0, l = FR_A4(frame);

            /* the name as given, for getsockname: up to its terminator */
            if (dato[0] == '\0') ldato = l;
            else while (ldato < l && dato[ldato]) ldato++;
            return unixn_lega((int)FDV(proc, fd).inode, chiave, lchiave, dato, ldato);
        }

    case UNIXP_ASCOLTA:
        return unixn_ascolta((int)FDV(proc, fd).inode, (int32_t)FR_A3(frame));

    case UNIXP_CONNETTI:
        r = unixp_chiave((const char *)FR_A3(frame), FR_A4(frame), chiave, &lchiave);
        if (r < 0) return r;
        interrupts_disable();
        r = unixn_ascolta_locked((int)FDV(proc, fd).inode);
        interrupts_enable();
        if (r) return ERR(EINVAL);                      /* a listener does not connect */
        r = unixn_connetti(chiave, lchiave, &leggi, &scrivi);
        if (r < 0) return r;
        /* the descriptor (still ours: a thread may have closed it meanwhile)
         * becomes the connected end */
        if (fd >= FD_N(proc) || FDV(proc, fd).type != FD_UNIX_PRESA) {
            pipe_chiudi_lettore(leggi);
            pipe_chiudi_scrittore(scrivi);
            return ERR(EBADF);
        }
        unixn_chiudi((int)FDV(proc, fd).inode);
        FDV(proc, fd).type   = FD_UNIX;
        FDV(proc, fd).inode  = (uint32_t)leggi;
        FDV(proc, fd).inode2 = (uint32_t)scrivi;
        return 0;

    case UNIXP_ACCETTA: {
        uint32_t fl = FR_A3(frame);
        int      nfd;

        if (fl & ~(uint32_t)(O_NONBLOCK | O_CLOEXEC)) return ERR(EINVAL);
        r = unixn_accetta((int)FDV(proc, fd).inode,
                          (FDV(proc, fd).flags & O_NONBLOCK) != 0, &leggi, &scrivi);
        if (r < 0) return r;
        nfd = find_free_fd(proc);
        if (nfd < 0) {
            pipe_chiudi_lettore(leggi);
            pipe_chiudi_scrittore(scrivi);
            return ERR(EMFILE);
        }
        FDV(proc, nfd).type        = FD_UNIX;
        FDV(proc, nfd).flags       = O_RDWR | fl;
        FDV(proc, nfd).offset      = 0;
        FDV(proc, nfd).inode       = (uint32_t)leggi;
        FDV(proc, nfd).inode2      = (uint32_t)scrivi;
        FDV(proc, nfd).driver_data = NULL;
        return nfd;
    }

    default:
        return ERR(EINVAL);
    }
}

/* SYS_SHMFD_CREA (279): an empty FD_SHM, see syscall.h and shmfd.h */
int32_t sys_shmfd_crea(InterruptFrame *frame)
{
    Process *proc = proc_get_current();
    int      h    = shmfd_crea((FR_A1(frame) & SHMFD_SIGILLABILE) ? 0u : F_SEAL_SEAL);
    int      fd;

    if (h < 0) return (int32_t)h;
    fd = find_free_fd(proc);
    if (fd < 0) { shmfd_chiudi(h); return ERR(EMFILE); }
    FDV(proc, fd).type        = FD_SHM;
    FDV(proc, fd).flags       = O_RDWR | (FR_A1(frame) & O_CLOEXEC);
    FDV(proc, fd).offset      = 0;
    FDV(proc, fd).inode       = (uint32_t)h;
    FDV(proc, fd).inode2      = 0;
    FDV(proc, fd).driver_data = NULL;
    return fd;
}

/* SYS_EVENTFD (297, 0.386): ebx = the initial count, ecx = EFD_SEMAPHORE
 * (1), O_NONBLOCK, O_CLOEXEC. See kernel/include/eventfd.h. */
int32_t sys_eventfd(InterruptFrame *frame)
{
    Process *proc = proc_get_current();
    uint32_t ini  = FR_A1(frame);
    uint32_t fl   = FR_A2(frame);
    int      h, fd;

    if (fl & ~(uint32_t)(EFD_SEMAPHORE | O_NONBLOCK | O_CLOEXEC)) return ERR(EINVAL);
    if ((h = eventfd_crea(ini, (fl & EFD_SEMAPHORE) != 0)) < 0) return (int32_t)h;
    fd = find_free_fd(proc);
    if (fd < 0) { eventfd_chiudi(h); return ERR(EMFILE); }
    FDV(proc, fd).type        = FD_EVENTFD;
    FDV(proc, fd).flags       = O_RDWR | (fl & (O_NONBLOCK | O_CLOEXEC));
    FDV(proc, fd).offset      = 0;
    FDV(proc, fd).inode       = (uint32_t)h;
    FDV(proc, fd).inode2      = 0;
    FDV(proc, fd).driver_data = NULL;
    return fd;
}

/* SYS_INOTIFY_CREA, _GUARDA, _TOGLI (289-291, 0.373): see syscall.h and
 * kernel/include/inotify.h */
int32_t sys_inotify_crea(InterruptFrame *frame)
{
    Process *proc = proc_get_current();
    uint32_t fl   = FR_A1(frame);
    int      h, fd;

    if (fl & ~(uint32_t)(O_NONBLOCK | O_CLOEXEC)) return ERR(EINVAL);
    if ((h = inotify_crea()) < 0) return (int32_t)h;
    fd = find_free_fd(proc);
    if (fd < 0) { inotify_chiudi(h); return ERR(EMFILE); }
    FDV(proc, fd).type        = FD_INOTIFY;
    FDV(proc, fd).flags       = O_RDONLY | (fl & (O_NONBLOCK | O_CLOEXEC));
    FDV(proc, fd).offset      = 0;
    FDV(proc, fd).inode       = (uint32_t)h;
    FDV(proc, fd).inode2      = 0;
    FDV(proc, fd).driver_data = NULL;
    return fd;
}

static int32_t inotify_di(Process *proc, int32_t fd)
{
    if (fd < 0 || fd >= FD_N(proc) || FDV(proc, fd).type == FD_UNUSED) return ERR(EBADF);
    if (FDV(proc, fd).type != FD_INOTIFY) return ERR(EINVAL);
    return (int32_t)FDV(proc, fd).inode;
}

int32_t sys_inotify_guarda(InterruptFrame *frame)
{
    Process    *proc = proc_get_current();
    const char *path = (const char *)FR_A2(frame);
    uint32_t    mask = FR_A3(frame);
    char        abs[PERCORSO_MAX];
    VfsStat     st;
    int32_t     h = inotify_di(proc, (int32_t)FR_A1(frame)), r;

    if (h < 0) return h;
    {
        int32_t e_ = risolvi_utente(path, abs, sizeof(abs));

        if (e_ != 0) return e_;
    }
    if ((r = vfs_stat_utente(abs, &st)) != 0) return r;
    if ((mask & IN_ONLYDIR) && !st.is_dir) return ERR(ENOTDIR);
    if ((r = vfs_puo(abs, 4)) != 0) return r;              /* read, as Linux */
    return inotify_guarda((int)h, abs, mask);
}

int32_t sys_inotify_togli(InterruptFrame *frame)
{
    int32_t h = inotify_di(proc_get_current(), (int32_t)FR_A1(frame));

    return h < 0 ? h : inotify_togli((int)h, (int32_t)FR_A2(frame));
}

/* SYS_UNIX_MANDA, SYS_UNIX_RICEVI (277, 278): see syscall.h. The UnixMsg is
 * copied in first: the program may change it while we sleep. */
static int32_t unix_msg_prendi(InterruptFrame *frame, UnixMsg *m, FileDescriptor **d)
{
    Process *proc = proc_get_current();
    int      fd   = (int)FR_A1(frame);
    UnixMsg *um   = (UnixMsg *)FR_A2(frame);

    if (!syscall_verify_ptr(um, sizeof(UnixMsg))) return ERR(EFAULT);
    *m = *um;
    if (fd < 0 || fd >= FD_N(proc) || FDV(proc, fd).type == FD_UNUSED)
        return ERR(EBADF);
    if (FDV(proc, fd).type != FD_UNIX) return ERR(ENOTSOCK);
    if (m->lung && !syscall_verify_ptr((void *)(uintptr_t)m->buf, m->lung))
        return ERR(EFAULT);
    *d = &FDV(proc, fd);
    return 0;
}

int32_t sys_unix_manda(InterruptFrame *frame)
{
    UnixMsg         m;
    FileDescriptor *d;
    UnixAllegato   *a = NULL;
    int32_t         r = unix_msg_prendi(frame, &m, &d);

    if (r < 0) return r;
    if (m.nfds) {                       /* SCM_RIGHTS: see UnixAllegato */
        Process *proc = proc_get_current();
        int32_t  k[UNIX_FDS_MAX];
        uint32_t i;

        if (m.nfds > UNIX_FDS_MAX) return ERR(EINVAL);
        if (!syscall_verify_ptr((void *)(uintptr_t)m.fds, m.nfds * sizeof(int32_t)))
            return ERR(EFAULT);
        for (i = 0; i < m.nfds; i++) k[i] = ((const int32_t *)(uintptr_t)m.fds)[i];
        /* (0.367) the ceiling: see UnixAllegato */
        if (proc->uid != 0) {
            UnixVolo *v = unix_volo(proc->uid, 1);

            if (v == NULL) return ERR(ENOMEM);
            uint32_t tetto = pmm_get_total_pages() / 32u;

            if (tetto < 64u) tetto = 64u;
            if (tetto > proc->fdt->limite) tetto = proc->fdt->limite;
            if (v->n + m.nfds > tetto) {
                static uint32_t detto_uid = 0xFFFFFFFFu;

                if (detto_uid != proc->uid) {
                    klog(LOG_WARN, "SYSCALL sendmsg: uid %u ha %u descrittori in viaggio, "
                         "il limite e' %u: ETOOMANYREFS",
                         proc->uid, v->n, tetto);
                    detto_uid = proc->uid;
                }
                return ERR(ETOOMANYREFS);
            }
        }
        a = (UnixAllegato *)kmalloc(sizeof(UnixAllegato) +
                                    m.nfds * sizeof(FileDescriptor));
        if (a == NULL) return ERR(ENOMEM);
        a->t.n = 0;
        a->t.mani = 0;
        a->uid = proc->uid;
        a->contati = proc->uid != 0 ? m.nfds : 0;
        if (a->contati) unix_volo(proc->uid, 0)->n += a->contati;
        for (i = 0; i < m.nfds; i++) {
            if ((uint32_t)k[i] & BIGLIETTO_BIT) {           /* a socket: its ticket */
                uint32_t id = (uint32_t)k[i] & ~BIGLIETTO_BIT, j;

                if (!bigl_parte(id)) { r = ERR(EBADF); break; }
                for (j = 0; j < sizeof(a->d[i]); j++) ((uint8_t *)&a->d[i])[j] = 0;
                a->d[i].type  = FD_SERVIZIO;
                a->d[i].flags = FD_SERV_PRESA;
                a->d[i].inode = id;
                a->t.n = i + 1;
                continue;
            }
            if (k[i] < 0 || k[i] >= FD_N(proc) || FDV(proc, k[i]).type == FD_UNUSED) {
                r = ERR(EBADF);
                break;
            }
            r = fd_riferimento(&FDV(proc, k[i]));
            if (r < 0) {
                klog(LOG_WARN, "SYSCALL sendmsg: PID %u, il fd %d (tipo %d) non "
                     "puo' viaggiare: e' della libc o di un driver", proc->pid,
                     k[i], (int)FDV(proc, k[i]).type);
                break;
            }
            a->d[i] = FDV(proc, k[i]);
            a->d[i].flags       &= ~(uint32_t)O_CLOEXEC;   /* per number */
            a->d[i].posizione_di = 0;
            a->t.n = i + 1;
        }
        if (r < 0) { unix_allegato_via(a); return r; }
    }
    r = pipe_scrivi_con((int)d->inode2, (const void *)(uintptr_t)m.buf, m.lung,
                        (m.flags & UNIX_NONBLOCCA) || (d->flags & O_NONBLOCK),
                        a ? &a->t : NULL);
    if (r <= 0 && a) unix_allegato_via(a);     /* not taken: still ours */
    /* a blocking send ends when all is in, as write (0.409): one trip of the
     * ring was all it did, and the libc's sendmsg returned a piece */
    if (r > 0 && (uint32_t)r < m.lung && !(m.flags & UNIX_NONBLOCCA) && !(d->flags & O_NONBLOCK)) {
        int32_t q = scrivi_flusso((int)d->inode2, (const uint8_t *)(uintptr_t)m.buf + r,
                                  m.lung - (uint32_t)r, 0);

        if (q > 0) r += q;
    }
    unix_orfani_via();
    return r;
}

/* MSG_PEEK (0.409, listabug L12): the bytes stay, and the descriptors of the
 * first one come out in copy, as on Linux: whoever peeks twice gets them
 * twice. ! A socket of ip.drv cannot: its ticket is one and says who owns the
 * connection. It is not given (MSG_CTRUNC) and waits for the real read. */
static int32_t unix_guarda(FileDescriptor *d, const UnixMsg *m, UnixMsg *um)
{
    Process      *proc = proc_get_current();
    PipeAllegato *pa   = NULL;
    uint32_t      i, presi = 0;
    int           troncati = 0;
    int32_t       r = pipe_sbircia((int)d->inode, (void *)(uintptr_t)m->buf, m->lung,
                                   (m->flags & UNIX_NONBLOCCA) || (d->flags & O_NONBLOCK), &pa);

    if (pa) {
        UnixAllegato *a = (UnixAllegato *)pa;

        for (i = 0; i < a->t.n; i++) {
            int nfd = -1;

            if (a->d[i].type != FD_SERVIZIO && presi < m->nfds) nfd = find_free_fd(proc);
            if (nfd < 0) { troncati = 1; continue; }
            if (fd_riferimento(&a->d[i]) < 0) {
                FDV(proc, nfd).type = FD_UNUSED;
                fd_rilasciato(proc, nfd);
                troncati = 1;
                continue;
            }
            FDV(proc, nfd) = a->d[i];
            if (m->flags & UNIX_CLOEXEC) FDV(proc, nfd).flags |= O_CLOEXEC;
            ((int32_t *)(uintptr_t)m->fds)[presi++] = nfd;
        }
        pipe_allegato_molla(pa);
    }
    um->presi = presi;
    if (troncati) um->flags |= UNIX_TRONCATI;
    return r;
}

int32_t sys_unix_ricevi(InterruptFrame *frame)
{
    UnixMsg         m;
    PipeAllegato   *pa = NULL;
    FileDescriptor *d;
    UnixMsg        *um = (UnixMsg *)FR_A2(frame);
    int32_t         r  = unix_msg_prendi(frame, &m, &d);

    if (r < 0) return r;
    /* recvmsg writes in both: "readable" is not enough, the damn message
     * landed in read-only pages (0.403) */
    if (!syscall_verify_scrivi(um, sizeof(UnixMsg)) ||
        (m.lung && !syscall_verify_scrivi((void *)(uintptr_t)m.buf, m.lung))) return ERR(EFAULT);
    if (m.nfds > UNIX_FDS_MAX) m.nfds = UNIX_FDS_MAX;
    if (m.nfds && !syscall_verify_scrivi((void *)(uintptr_t)m.fds, m.nfds * sizeof(int32_t)))
        return ERR(EFAULT);
    if (m.flags & UNIX_GUARDA) return unix_guarda(d, &m, um);
    r = pipe_leggi_con((int)d->inode, (void *)(uintptr_t)m.buf, m.lung,
                       (m.flags & UNIX_NONBLOCCA) || (d->flags & O_NONBLOCK), &pa);
    if (pa) pipe_allegato_aspetta(pa);          /* somebody may be looking at it */
    um->presi = 0;
    if (pa) {                           /* SCM_RIGHTS: numbers of its own */
        Process      *proc = proc_get_current();
        UnixAllegato *a    = (UnixAllegato *)pa;
        uint32_t      i, presi = 0;
        int           troncati = 0;

        for (i = 0; i < a->t.n; i++) {
            int nfd = presi < m.nfds ? find_free_fd(proc) : -1;

            if (nfd < 0) {              /* no room in fds, or in the table */
                fd_riferimento_via(&a->d[i]);
                troncati = 1;
                continue;
            }
            FDV(proc, nfd) = a->d[i];
            if (a->d[i].type == FD_SERVIZIO) {      /* the libc makes the socket */
                bigl_arriva(a->d[i].inode);
                um->flags |= UNIX_PRESE;
            } else if (m.flags & UNIX_CLOEXEC) FDV(proc, nfd).flags |= O_CLOEXEC;
            ((int32_t *)(uintptr_t)m.fds)[presi++] = nfd;
        }
        unix_volo_rendi(a);
        kfree(a);
        um->presi = presi;
        if (troncati) um->flags |= UNIX_TRONCATI;
    }
    unix_orfani_via();
    return r;
}

/* SYS_BIGLIETTO (325): kernel/include/biglietto.h */
int32_t sys_biglietto(InterruptFrame *frame)
{
    Process *proc = proc_get_current();
    void    *dati;
    uint32_t n;

    switch (FR_A1(frame)) {
    case BIGLIETTO_CREA:
        dati = (void *)FR_A2(frame);
        n    = FR_A3(frame);
        if (n > BIGLIETTO_DATI_MAX) return ERR(EINVAL);
        if (n == 0 || !syscall_verify_ptr(dati, n)) return ERR(EFAULT);
        return bigl_crea(dati, n);
    case BIGLIETTO_LEGGI: {
        int      fd = (int)FR_A2(frame);

        dati = (void *)FR_A3(frame);
        n    = FR_A4(frame);
        if (n > BIGLIETTO_DATI_MAX) n = BIGLIETTO_DATI_MAX;
        if (n && !syscall_verify_scrivi(dati, n)) return ERR(EFAULT);
        if (fd < 0 || fd >= FD_N(proc) || FDV(proc, fd).type != FD_SERVIZIO ||
            FDV(proc, fd).inode == 0) return ERR(EBADF);
        return bigl_leggi(FDV(proc, fd).inode, dati, n);
    }
    case BIGLIETTO_STATO: return bigl_stato(FR_A2(frame));
    case BIGLIETTO_VIA:   return bigl_via(FR_A2(frame));
    }
    return ERR(EINVAL);
}

int32_t sys_dup(InterruptFrame *frame)
{
    Process *proc = proc_get_current();
    int      fd   = (int)FR_A1(frame);
    int      libero;

    if (fd < 0 || fd >= FD_N(proc) || FDV(proc, fd).type == FD_UNUSED)
        return ERR(EBADF);

    libero = find_free_fd(proc);
    if (libero < 0) return ERR(EMFILE);

    {
        /* find_free_fd took it (FD_SERVIZIO, 22/11): back if dup fails */
        int32_t n = fd_duplica(proc, fd, libero);
        if (n < 0 && FDV(proc, libero).type == FD_SERVIZIO) {
            FDV(proc, libero).type = FD_UNUSED;
            fd_rilasciato(proc, libero);
        }
        return n;
    }
}

int32_t sys_dup2(InterruptFrame *frame)
{
    Process *proc = proc_get_current();

    return fd_duplica(proc, (int)FR_A1(frame), (int)FR_A2(frame));
}

/* =============================================================================
 * SYS_FD_RISERVA (256) / SYS_FD_LIMITE (257) - see syscall.h (0.281)
 * ============================================================================= */
int32_t sys_fd_riserva(InterruptFrame *frame)
{
    Process  *proc = proc_get_current();
    uint32_t  tipo = FR_A1(frame);
    int       da   = (int)FR_A2(frame);
    int       fd;

    if (tipo < FD_SERV_PRESA || tipo > FD_SERV_SHM) return ERR(EINVAL);
    fd = fd_libero(proc, da < 0 ? 0 : da);
    if (fd < 0) return ERR(EMFILE);
    FDV(proc, fd).type        = FD_SERVIZIO;
    FDV(proc, fd).flags       = tipo;
    FDV(proc, fd).offset      = 0;
    FDV(proc, fd).inode       = 0;
    FDV(proc, fd).driver_data = NULL;
    return fd;
}

int32_t sys_fd_limite(InterruptFrame *frame)
{
    Process   *proc = proc_get_current();
    uint32_t   op   = FR_A1(frame);
    FdLimite  *u    = (FdLimite *)FR_A2(frame);
    FdTabella *t    = proc->fdt;
    FdLimite   l;

    if (op == 2 || op == 3) {                   /* RLIMIT_FSIZE (0.409) */
        FsizeLimite *uf = (FsizeLimite *)FR_A2(frame), lf;

        if (!syscall_verify_scrivi(uf, sizeof(FsizeLimite))) return ERR(EFAULT);
        if (op == 2) { uf->cur = t->fsize; uf->max = t->fsize_max; return 0; }
        lf = *uf;
        if (lf.cur > lf.max) return ERR(EINVAL);
        if (lf.max > t->fsize_max && proc->uid != 0) return ERR(EPERM);
        t->fsize_max = lf.max;
        t->fsize     = lf.cur;
        return 0;
    }
    if (!syscall_verify_scrivi(u, sizeof(FdLimite))) return ERR(EFAULT);
    if (op == 0) {
        u->cur = t->limite;
        u->max = t->limite_max;
        return 0;
    }
    if (op != 1) return ERR(EINVAL);
    l = *u;
    if (l.cur > l.max) return ERR(EINVAL);
    /* raising the hard limit is root's, and never past the system's */
    if (l.max > t->limite_max) {
        if (proc->uid != 0)               return ERR(EPERM);
        if (l.max > fd_limite_sistema())  return ERR(EPERM);
    }
    /* ! Lowering under a number in use is allowed (POSIX: the open ones
     * stay, only new ones are refused), and FD_IPC never counts. */
    if (l.cur < 3) return ERR(EINVAL);
    t->limite_max = l.max;
    t->limite     = l.cur;
    return 0;
}

/* =============================================================================
 * SYS_FSYNC (258) - see syscall.h (0.284)
 * ============================================================================= */
/* SYS_TEMPI (285, 0.373): see syscall.h and vfs_tempi. */
int32_t sys_tempi(InterruptFrame *frame)
{
    const char *path = (const char *)FR_A1(frame);
    int32_t     fd   = (int32_t)FR_A2(frame);
    VfsTempi   *u    = (VfsTempi *)FR_A3(frame);
    Process    *proc = proc_get_current();
    VfsTempi    t;
    char        abs[PERCORSO_MAX];

    if (!syscall_verify_ptr(u, sizeof(VfsTempi))) return ERR(EFAULT);
    t = *u;
    if (path != NULL) {
        {
            int32_t e_ = risolvi_utente(path, abs, sizeof(abs));

            if (e_ != 0) return e_;
        }
        return vfs_tempi(abs, -1, &t);
    }
    if (fd < 0 || fd >= FD_N(proc) || FDV(proc, fd).type == FD_UNUSED) return ERR(EBADF);
    if (FDV(proc, fd).type != FD_FILE) return ERR(ENOSYS);   /* pipes, ptys: no dates kept */
    return vfs_tempi(NULL, (int)FDV(proc, fd).inode, &t);
}

/* Linux's struct statfs (x86_64) and statfs64 (i386, packed at 4): the
 * same fields, longs at 64 bit, 32-bit words and 64-bit counts at 32 */
#if defined(__x86_64__)
typedef struct {
    int64_t  f_type, f_bsize;
    uint64_t f_blocks, f_bfree, f_bavail, f_files, f_ffree;
    int32_t  f_fsid[2];
    int64_t  f_namelen, f_frsize, f_flags, f_spare[4];
} StatfsLinux;
_Static_assert(sizeof(StatfsLinux) == 120, "struct statfs of x86_64");
#else
typedef struct __attribute__((packed, aligned(4))) {
    uint32_t f_type, f_bsize;
    uint64_t f_blocks, f_bfree, f_bavail, f_files, f_ffree;
    int32_t  f_fsid[2];
    uint32_t f_namelen, f_frsize, f_flags, f_spare[4];
} StatfsLinux;
_Static_assert(sizeof(StatfsLinux) == 84, "struct statfs64 of i386");
#endif

/* SYS_STATFS (284, voce 131): see syscall.h. A path is resolved like any
 * other (relative to the cwd); with ebx NULL, ecx is an open file. */
int32_t sys_statfs(InterruptFrame *frame)
{
    const char *path = (const char *)FR_A1(frame);
    int32_t     fd   = (int32_t)FR_A2(frame);
    VfsSpazio  *u    = (VfsSpazio *)FR_A3(frame);
    uint32_t    tag  = (uint32_t)FR_A4(frame);
    /* (0.373) the type only to who asks: a 0.372 libc's struct ends before it */
    uint32_t    dim  = tag == VFS_SPAZIO_LINUX ? (uint32_t)sizeof(StatfsLinux)
                     : tag == VFS_SPAZIO_TIPO
                     ? (uint32_t)sizeof(VfsSpazio) : (uint32_t)__builtin_offsetof(VfsSpazio, tipo);
    Process    *proc = proc_get_current();
    VfsSpazio   s;
    char        abs[PERCORSO_MAX];
    int         r;

    if (!syscall_verify_scrivi(u, dim)) return ERR(EFAULT);
    if (path != NULL) {
        {
            int32_t e_ = risolvi_utente(path, abs, sizeof(abs));

            if (e_ != 0) return e_;
        }
        r = vfs_statfs(abs, &s);
    } else {
        if (fd < 0 || fd >= FD_N(proc) || FDV(proc, fd).type == FD_UNUSED) return ERR(EBADF);
        if (FDV(proc, fd).type != FD_FILE) return ERR(ENOSYS);   /* pipes, ptys: no volume */
        r = vfs_fstatfs((int)FDV(proc, fd).inode, &s);
    }
    if (r != 0) return r;
    if (tag == VFS_SPAZIO_LINUX) {
        StatfsLinux l;

        __builtin_memset(&l, 0, sizeof(l));
        l.f_type    = s.tipo;
        l.f_bsize   = s.dim_blocco;
        l.f_frsize  = s.dim_blocco;
        l.f_blocks  = s.blocchi;
        l.f_bfree   = s.liberi;
        l.f_bavail  = s.disponibili;
        l.f_files   = s.inode;
        l.f_ffree   = s.inode_liberi;
        l.f_namelen = s.nome_max;
        l.f_flags   = 0x20u | (s.sola_lettura ? 1u : 0u);   /* ST_VALID, ST_RDONLY */
        __builtin_memcpy(u, &l, sizeof(l));
        return 0;
    }
    __builtin_memcpy(u, &s, dim);
    return 0;
}

int32_t sys_fsync(InterruptFrame *frame)
{
    Process *proc = proc_get_current();
    int      fd   = (int)FR_A1(frame);

    if (fd < 0 || fd >= FD_N(proc) || FDV(proc, fd).type == FD_UNUSED)
        return ERR(EBADF);
    if (FDV(proc, fd).type != FD_FILE) return ERR(EINVAL);
    return vfs_fsync((int)FDV(proc, fd).inode);
}

int32_t sys_sync(InterruptFrame *frame)
{
    (void)frame;
    fm_riscrivi_tutti();        /* the shared mappings' pages first (0.388) */
    vfs_sync();
    return 0;
}

/* The file locks of fcntl: the table is in vfs.c.
 *
 * ! F_SETLKW POLLS, ONE TICK AT A TIME, and does not queue: whoever waits looks
 * again after 10 ms. The lock may go away by a close, by the end of a process
 * or by a kill, and all of them would have to wake a queue. The price is that
 * nobody is first in line, and that two programs waiting for each other wait
 * for ever: there is no EDEADLK. A signal gets them out (EINTR).
 *
 * ! SOMETHING THAT IS NOT A FILE (a pipe, the console) HAS NOTHING TO LOCK and
 * answers yes, as it always has here. */
static int32_t fd_lucchetto(Process *p, int fd, uint32_t cmd, KFlock *u)
{
    KFlock   k;
    uint64_t da, a;
    int      tipo, h, r;

    if (!(cmd == F_GETLK ? syscall_verify_scrivi(u, sizeof(KFlock)) : syscall_verify_ptr(u, sizeof(KFlock)))) return ERR(EFAULT);
    k = *u;
    tipo = k.tipo;
    if (tipo != F_RDLCK && tipo != F_WRLCK && tipo != F_UNLCK) return ERR(EINVAL);
    if (k.inizio < 0 || k.lung < 0) return ERR(EINVAL);
    da = (uint64_t)k.inizio;
    a  = k.lung == 0 ? ~(uint64_t)0 : da + (uint64_t)k.lung - 1;

    if (FDV(p, fd).type != FD_FILE) {
        if (cmd == F_GETLK) u->tipo = F_UNLCK;
        return 0;
    }
    h = (int)FDV(p, fd).inode;

    if (cmd == F_GETLK) {
        uint32_t pid = 0;

        if (tipo == F_UNLCK) return ERR(EINVAL);
        r = vfs_luc_chi(h, p->fdt, &tipo, &da, &a, &pid);
        if (r < 0) return r;
        u->tipo = tipo;
        if (tipo != F_UNLCK) {
            u->pid    = (int32_t)pid;
            u->inizio = (int64_t)da;
            u->lung   = a == ~(uint64_t)0 ? 0 : (int64_t)(a - da + 1);
        }
        return 0;
    }

    for (;;) {
        r = vfs_lucchetto(h, p->fdt, p->pid, tipo, da, a);
        if (r != ERR(EAGAIN) || cmd == F_SETLK) return r;
        if (proc_da_interrompere()) return ERR(EINTR);
        sched_sleep(10);
    }
}

/* =============================================================================
 * SYS_FLOCK (329, 0.409, listabug K3) - ebx = fd, ecx = LOCK_SH 1, LOCK_EX 2,
 * LOCK_UN 8, with LOCK_NB 4
 *
 * ! THE OWNER IS THE OPEN FILE, not the process: two open() of one program
 * exclude each other, dup and fork share the lock, closing ANOTHER
 * descriptor of the file leaves it alone. Until 0.407 the libc made it out of
 * fcntl's locks and got all three wrong. The VFS handle is the open file
 * description (vfs_dup), so its position's address is the owner's name; the
 * locks go with the handle's last close. flock and fcntl do not see each
 * other, as on Linux.
 * ============================================================================= */
int32_t sys_flock(InterruptFrame *frame)
{
    Process *proc = proc_get_current();
    int      fd   = (int)FR_A1(frame);
    uint32_t come = FR_A2(frame);
    int      h, r, tipo;

    if (fd < 0 || fd >= FD_N(proc) || FDV(proc, fd).type == FD_UNUSED) return ERR(EBADF);
    switch (come & ~4u) {
    case 1u: tipo = F_RDLCK; break;
    case 2u: tipo = F_WRLCK; break;
    case 8u: tipo = F_UNLCK; break;
    default: return ERR(EINVAL);
    }
    if (FDV(proc, fd).type != FD_FILE) return 0;    /* nothing to lock, as fcntl's */
    h = (int)FDV(proc, fd).inode;
    for (;;) {
        r = vfs_flock(h, proc->pid, tipo);
        if (r != ERR(EAGAIN) || (come & 4u)) return r;
        if (proc_da_interrompere()) return ERR(EINTR);
        sched_sleep(10);                            /* as fd_lucchetto, and why */
    }
}

int32_t sys_fcntl(InterruptFrame *frame)
{
    Process *proc = proc_get_current();
    int      fd   = (int)FR_A1(frame);
    uint32_t cmd  = FR_A2(frame);
    uint32_t arg  = FR_A3(frame);

    if (fd < 0 || fd >= FD_N(proc) || FDV(proc, fd).type == FD_UNUSED)
        return ERR(EBADF);

    if (cmd == F_GETLK || cmd == F_SETLK || cmd == F_SETLKW)
        return fd_lucchetto(proc, fd, cmd, (KFlock *)(uintptr_t)FR_A3(frame));

    switch (cmd) {
    case F_GETPIPE_SZ:                  /* 0.409: fixed, F_SETPIPE_SZ is not there */
        return (FDV(proc, fd).type == FD_PIPE_R || FDV(proc, fd).type == FD_PIPE_W)
               ? (int32_t)PIPE_DIM : ERR(EBADF);
    case F_DUPFD:
    case F_DUPFD_CLOEXEC: {
        /* "il piu' basso libero da `arg` in su", che non e' find_free_fd:
         * chi lo chiede vuole stare SOPRA i descrittori standard. */
        int     i;
        int32_t n;
        if (arg >= proc->fdt->limite) return ERR(EINVAL);
        i = fd_libero(proc, (int)arg);
        if (i < 0) return ERR(EMFILE);
        n = fd_duplica(proc, fd, i);
        if (n < 0 && FDV(proc, i).type == FD_SERVIZIO) {   /* taken by fd_libero */
            FDV(proc, i).type = FD_UNUSED;
            fd_rilasciato(proc, i);
        }
        if (n >= 0 && cmd == F_DUPFD_CLOEXEC) FDV(proc, n).flags |= O_CLOEXEC;
        return n;
    }

    /* FD_CLOEXEC is the O_CLOEXEC bit of flags (0.349, see syscall.h) */
    case F_GETFD:  return (FDV(proc, fd).flags & O_CLOEXEC) ? FD_CLOEXEC : 0;
    case F_SETFD:
        if (arg & FD_CLOEXEC) FDV(proc, fd).flags |= O_CLOEXEC;
        else                  FDV(proc, fd).flags &= ~(uint32_t)O_CLOEXEC;
        return 0;

    case F_GETFL:  return (int32_t)(FDV(proc, fd).flags & ~(uint32_t)O_CLOEXEC);

    case F_SETFL: {
        /* La modalita' di accesso di un file aperto non si cambia: e' cio'
         * che dice POSIX, e qui sarebbe anche una bugia — il driver ha
         * gia' aperto il file come gli e' stato chiesto.
         * O_ASYNC (0.394, D67): SIGIO to the owner when it becomes ready,
         * see kernel/include/asincrono.h */
        int32_t r = asinc_attiva(proc, fd, (arg & O_ASYNC) != 0);
        if (r < 0) return r;
        FDV(proc, fd).flags = (FDV(proc, fd).flags & ~(O_APPEND | O_NONBLOCK))
                            | (arg & (O_APPEND | O_NONBLOCK));
        return 0;
    }

    /* who gets SIGIO, and which signal (0.394, D67) */
    case F_SETOWN: return asinc_padrone(proc, fd, (int32_t)arg);
    case F_GETOWN: return asinc_padrone_di(proc, fd);
    /* ! F_GETOWN OF A GROUP IS NEGATIVE, and a negative return is an errno:
     * the libc asks with F_GETOWN_EX, as glibc does. {type, pid}: F_OWNER_TID
     * 0 and F_OWNER_PID 1 are the process, F_OWNER_PGRP 2 the group. */
    case F_SETOWN_EX:
    case F_GETOWN_EX: {
        int32_t *u = (int32_t *)(uintptr_t)FR_A3(frame);
        int32_t  v;
        if (!(cmd == F_GETOWN_EX ? syscall_verify_scrivi(u, 8) : syscall_verify_ptr(u, 8))) return ERR(EFAULT);
        if (cmd == F_SETOWN_EX) {
            if (u[0] < 0 || u[0] > 2 || u[1] < 0) return ERR(EINVAL);
            return asinc_padrone(proc, fd, u[0] == 2 ? -u[1] : u[1]);
        }
        v = asinc_padrone_di(proc, fd);
        u[0] = v < 0 ? 2 : 1;
        u[1] = v < 0 ? -v : v;
        return 0;
    }
    case F_SETSIG: return asinc_segnale(proc, fd, (int)arg);
    case F_GETSIG: return asinc_segnale_di(proc, fd);

    /* memfd seals (0.396): only memory that is a descriptor has them */
    case F_ADD_SEALS:                   /* Linux's order: not writable, then not memfd */
        if ((FDV(proc, fd).flags & 3u) == O_RDONLY) return ERR(EPERM);
        if (FDV(proc, fd).type != FD_SHM) return ERR(EINVAL);
        return shmfd_sigilla((int)FDV(proc, fd).inode, (uint32_t)arg);
    case F_GET_SEALS:
        if (FDV(proc, fd).type != FD_SHM) return ERR(EINVAL);
        return (int32_t)shmfd_sigilli((int)FDV(proc, fd).inode);

    default:
        return ERR(EINVAL);
    }
}

/* proc_reap_zombie e' definita in kernel/sched/sched.c (accede al pool PCB
 * e ai moduli paging/kmalloc); sched.h la dichiara, qui usiamo solo il
 * prototipo gia' incluso via sched.h. */

/* =============================================================================
 * SYS_WAITPID (7) -- Attende terminazione di un processo figlio
 *
 * ebx = pid  (-1 = qualsiasi figlio)
 * ecx = status* (puntatore dove scrivere exit code, può essere NULL)
 * edx = options: WNOHANG, WNOWAIT (0.348: the zombie stays, for waitid)
 *
 * Ritorna: pid del figlio terminato, o errore
 * ============================================================================= */
static int32_t attendi_figlio(InterruptFrame *frame, int unix_);

int32_t sys_waitpid(InterruptFrame *frame)
{
    return attendi_figlio(frame, 0);
}

/* SYS_ATTENDI_UNIX (308, D44): waitpid with the status as Unix encodes it -
 * exit code << 8, or the signal number - for the libc's W* macros. The old
 * number keeps the old status: every static program built until now has the
 * old macros inside (WEXITSTATUS = s & 0xFF would read 0 from 3 << 8). */
int32_t sys_attendi_unix(InterruptFrame *frame)
{
    return attendi_figlio(frame, 1);
}

static int32_t attendi_figlio(InterruptFrame *frame, int unix_)
{
    int32_t   pid_wait = (int32_t)FR_A1(frame);
    int32_t  *status   = (int32_t *)FR_A2(frame);
    uint32_t  options  = FR_A3(frame);
    Process  *current  = proc_get_current();
    uint32_t  i;

    if (options & ~WAIT_NOTE) return ERR(EINVAL);
    if (status && !syscall_verify_scrivi(status, sizeof(int32_t)))
        return ERR(EFAULT);

    /* Cerca un figlio ZOMBIE */
    for (;;) {
        uint32_t figli_vivi = 0;
        /* ! LOOK AND SLEEP WITH INTERRUPTS OFF (analisi voce 7): the timer
         * between the scan and sched_block let the child exit while we were
         * still READY, its wakeup found nobody blocked, and the shell slept
         * for ever after the command had finished. As sys_poll does. */
        uint32_t fl = read_eflags();

        interrupts_disable();
        for (i = 0; i < g_proc_posti; i++) {
            Process *p = PROC_POSTO(i);

            if (p->state == PROC_UNUSED)  continue;

            /* ! UN FILO NON E' UN FIGLIO, e va detto qui perche' e' qui che
             * costava. Il ppid di un filo e' quello del suo capogruppo (o di
             * chi lo sta aspettando con thread_attendi, che si fa trovare come
             * padre prima di dormire): senza questa riga la waitpid del
             * capogruppo si porterebbe via un filo che qualcun altro del
             * gruppo sta aspettando, e prima del 7 settembre 2026 — quando il
             * ppid di un filo era quello del PADRE del capogruppo — se lo
             * portava via addirittura la SHELL, che tornava al prompt con il
             * programma ancora vivo. Un filo si aspetta con thread_attendi, e
             * con nient'altro. */
            if (p->tgid  != p->pid)       continue;

            /* ! A CHILD OF THE PROCESS, NOT ONLY OF THIS THREAD (0.313).
             * spawn names the thread that called it as the parent, fork the
             * process (getppid must say the pid of the process); POSIX lets
             * any thread wait for any child. */
            if (p->ppid != current->pid && p->ppid != current->tgid) {
                Process *pa = proc_get_by_pid(p->ppid);

                if (pa == NULL || pa->tgid != current->tgid) continue;
            }
            if (pid_wait > 0 && (int32_t)p->pid != pid_wait) continue;
            /* 0: the children in my group; -n: those in group n (L11) */
            if (pid_wait == 0 && p->pgid != gruppo_di(current)) continue;
            if (pid_wait < -1 && p->pgid != (uint32_t)-pid_wait) continue;

            if (p->state != PROC_ZOMBIE) { figli_vivi++; continue; }

            int32_t  child_exit = unix_ ? p->stato_unix : p->exit_code;
            uint32_t child_pid  = p->pid;

            /* interrupts back on before touching user memory or the disk */
            if (fl & 0x200u) interrupts_enable();

            /* ! WNOWAIT ONLY LOOKS: forkfd asks which child ended before it
             * knows whose it is, and the owner reaps it afterwards */
            if (options & WNOWAIT) {
                if (status) *status = child_exit;
                return (int32_t)child_pid;
            }
            /* ! REAPED FIRST, THEN THE STATUS WRITTEN (0.393): a dead child
             * keeps its RAM until it is reaped, and the parent's status word
             * sits on a stack page that can be in the swap. Under pressure
             * the child had taken every page, the swap found nobody alive to
             * evict, and the parent - the shell of system() - was killed for
             * "a bad pointer" while copying out its child's status
             * (tools/prova_swapmem.sh, bloccaprova at 32 bit). Linux frees
             * the memory at exit; here the reap frees it, so it goes first. */
            proc_reap_zombie(p);
            if (status) *status = child_exit;

            klog(LOG_DEBUG, "SYSCALL waitpid: raccolto PID %u, code=%d",
                 child_pid, child_exit);
            return (int32_t)child_pid;
        }

        /* =================================================================
         * Nessuno zombie da raccogliere. Tre casi diversi, e prima ce
         * n'era uno solo — si bloccava e basta.
         *
         * ECHILD: non esiste nemmeno un figlio VIVO che corrisponda alla
         * richiesta. Bloccarsi qui significherebbe aspettare per sempre
         * un evento che non puo' accadere, e ci si arriva facilmente:
         * basta un 'fg' su un job gia' terminato e raccolto. Prima la
         * shell ci moriva dentro.
         *
         * WNOHANG: il chiamante ha detto che non vuole aspettare. Serve a
         * 'jobs', che deve poter dire quali sono finiti senza fermarsi
         * sul primo ancora in esecuzione.
         * ================================================================= */
        if (figli_vivi == 0 || (options & WNOHANG)) {
            if (fl & 0x200u) interrupts_enable();
            return figli_vivi == 0 ? ERR(ECHILD) : 0;
        }
        /* After the scan, not before: the SIGCHLD that woke a program with a
         * handler comes with the child it announces, and that child is
         * returned above, not lost behind an EINTR. */
        if (proc_da_interrompere()) {
            if (fl & 0x200u) interrupts_enable();
            return ERR(EINTR);
        }

        current->aspetta_figli = 1;         /* see sveglia_chi_aspetta_figli */
        sched_block(PROC_BLOCKED);          /* entered with IF off, leaves it on */
        current->aspetta_figli = 0;
        /* ! INTERRUPTED, IT DOES NOT GO BACK TO WAIT (25 October 2026), as in
         * pipe_leggi: the exit happens on the way out of the syscall, and a
         * waitpid that blocked again never got there. telnetd interrupted the
         * shell of a session whose client had left, the shell was waiting for
         * gfedit, and both stayed alive holding a pty. */
        if (proc_interrotto()) return ERR(EINTR);
        /* Svegliato da proc_exit di un figlio (o da un segnale preso, che
         * esce in cima dopo il giro) → riprova */
    }
}

/* =============================================================================
 * I FILI — SYS_THREAD_CREA (201), SYS_THREAD_ESCI (202), SYS_THREAD_ATTENDI (203)
 *
 * ! IL tid E' UN pid, e cosi' l'attesa di un filo puo' essere quasi la stessa
 * cosa dell'attesa di un figlio: si guarda lo stesso pool, si raccoglie lo
 * stesso zombie. Quel che cambia e' il legame — non «e' mio figlio?» ma «e'
 * del mio gruppo?» — perche' un filo lo puo' aspettare qualunque altro filo,
 * non solo chi l'ha creato.
 * ============================================================================= */
/* =============================================================================
 * SYS_FORK (263, kernel 0.313, voce 33) -- a copy of the calling process
 *
 * No arguments. Returns the pid of the child to the parent, 0 to the child,
 * -errno to the parent if there is no child.
 *
 * The child is a new process (its own pid, tgid = pid, ppid = the pid of
 * the parent PROCESS, not of the thread that called) with:
 *   memory       the parent's, copy-on-write (paging_copia_spazio): the same
 *                frames read-only, the first write copies. shm zones and
 *                MAP_SHARED memory stay the same memory (PG_CONDIVISA).
 *   one thread   the caller's: its registers (the int 0x80 frame, 0 in
 *                EAX/RAX), its stack and TLS slot, its signal mask and
 *                alternate stack, its FPU state. POSIX: the other threads do
 *                not exist in the child; their stacks are there, unused.
 *   descriptors  every one, with one reference more on what it holds: a file
 *                (vfs_dup), each end of a pipe, each side of a pty. Close in
 *                one, the other still has it.
 *   the rest     name, uid/gid, console, background flag, priority, current
 *                directory, environment, signal handlers, heap bounds, the
 *                executable (its own handle, for the pages still to load),
 *                the TLS image. Not: pending signals, the IPC mailbox and
 *                its services, I/O ports, IRQs (a driver does not fork).
 *
 * ! THE LOCK OF THE SPACE IS HELD DURING THE COPY (proc_spazio_prendi): no
 * mmap, munmap or sbrk of another thread of the parent in the middle.
 *
 * ! OTHER THREADS OF THE PARENT MAY BE RUNNING ON OTHER PROCESSORS (0.321:
 * up to 0.320 sched_puo_qui never ran two threads of one directory at the
 * same time). Their TLB still says "writable" for the pages just made
 * copy-on-write: paging_copia_spazio reloads CR3 here and sends one TLB
 * round to them at the end (paging_tlb_altrove).
 * ============================================================================= */
int32_t sys_fork(InterruptFrame *frame)
{
    Process *io   = proc_get_current();
    Process *capo = proc_spazio_capo(io);
    Process *figlio;
    int32_t  r;
    int      fd, n;
    uint32_t k;

    if (io == NULL || capo == NULL) return ERR(ESRCH);
    if (capo->is_driver) {
        /* ports, IRQs and DMA buffers have ONE owner: a copy of a driver
         * would drive the same card at the same time */
        klog(LOG_WARN, "SYSCALL fork: PID %u e' un driver, fork rifiutata", capo->pid);
        return ERR(EPERM);
    }

    figlio = proc_create(capo->name, 0, io->priority, 0);
    if (figlio == NULL) return ERR(EAGAIN);         /* no PCB, no memory */

    /* --- who it is ------------------------------------------------------ */
    figlio->ppid       = capo->pid;
    figlio->uid        = capo->uid;
    figlio->umask      = umask_di(capo);           /* (0.388) */
    figlio->traccia    = io->traccia;               /* SYS_TRACCIA (0.382) */
    seccomp_eredita(figlio, io);                    /* D42: the filters */
    ioport_eredita(figlio, io);                     /* ioperm's ports (0.389) */
    figlio->gid        = capo->gid;
    figlio->ruid = capo->ruid; figlio->suid = capo->suid;   /* POSIX ids (0.397) */
    figlio->rgid = capo->rgid; figlio->sgid = capo->sgid;
    gruppi_eredita(figlio, capo);
    figlio->console    = io->console;
    sessione_eredita(figlio, capo);                 /* L11 */
    figlio->sottofondo = io->sottofondo;
    kstrcpy(figlio->cwd, capo->cwdt ? capo->cwdt : capo->cwd, sizeof(figlio->cwd));
    kstrcpy(figlio->radice, capo->radicet ? capo->radicet : "", sizeof(figlio->radice));

    /* --- the memory around the copy ------------------------------------- */
    figlio->heap_start       = capo->heap_start;
    figlio->heap_end         = capo->heap_end;
    figlio->heap_max         = capo->heap_max;
    figlio->user_stack_base  = io->user_stack_base;
    figlio->user_stack_top   = io->user_stack_top;
    figlio->pila_esegue      = capo->pila_esegue;
    figlio->user_stack_limit = io->user_stack_limit;
    figlio->filo_posto       = io->filo_posto;     /* its stack is in that slot */
    figlio->fili_banda       = capo->fili_banda;
    figlio->tls_tp           = io->tls_tp;
    figlio->tls_base         = io->tls_base;
    figlio->tls_off          = capo->tls_off;
    figlio->tls_filesz       = capo->tls_filesz;
    figlio->tls_dim          = capo->tls_dim;
    figlio->n_vma            = capo->n_vma;
    for (k = 0; k < capo->n_vma && k < PROC_MAX_VMA; k++) figlio->vma[k] = capo->vma[k];
    if (capo->exe_handle >= 0) {
        figlio->exe_chiave    = capo->exe_chiave;
        figlio->exe_chiave_ok = capo->exe_chiave_ok;
        if (vfs_dup(capo->exe_handle) >= 0) figlio->exe_handle = capo->exe_handle;
        else figlio->n_vma = 0;                     /* nothing left to load */
    }

    /* --- signals: the handlers of the process, the mask of the thread --- */
    figlio->seg_ingresso = capo->seg_ingresso;
    for (k = 0; k < 32; k++) {
        figlio->seg_flag[k]        = capo->seg_flag[k];
        figlio->seg_maschera_az[k] = capo->seg_maschera_az[k];
    }
    figlio->seg_bloccati  = io->seg_bloccati;
    figlio->seg_pila_base = io->seg_pila_base;
    figlio->seg_pila_dim  = io->seg_pila_dim;
    figlio->seg_pendenti  = 0;

    /* --- the FPU: FNSAVE empties it, so it is put back at once --------- */
    fpu_save(figlio->fpu_state);
    fpu_restore(figlio->fpu_state);

    /* --- the descriptors -------------------------------------------------- */
    n = FD_N(io);
    figlio->fdt_mia.limite     = io->fdt->limite;
    figlio->fdt_mia.limite_max = io->fdt->limite_max;
    figlio->fdt_mia.fsize      = io->fdt->fsize;
    figlio->fdt_mia.fsize_max  = io->fdt->fsize_max;
    if (n > 0 && fd_assicura(figlio, n - 1) < 0) { r = ERR(ENOMEM); goto via; }
    for (fd = 0; fd < n; fd++) {
        FileDescriptor d = FDV(io, fd);

        if (d.type == FD_UNUSED) continue;
        if (d.type == FD_FILE && vfs_dup((int)d.inode) < 0) continue;   /* lost: closed */
        if (d.type == FD_PIPE_R) pipe_apri_lettore((int)d.inode);
        if (d.type == FD_PIPE_W) pipe_apri_scrittore((int)d.inode);
        if (d.type == FD_UNIX)   unix_conta(&d);
        if (d.type == FD_SHM)    shmfd_apri((int)d.inode);
        if (d.type == FD_INOTIFY) inotify_apri((int)d.inode);
        if (d.type == FD_EVENTFD) eventfd_apri((int)d.inode);
        if (d.type == FD_UNIX_PRESA) unixn_apri((int)d.inode);
        if (d.type == FD_PTY_M)  pty_apri_riferimento((int)d.inode, 1);
        if (d.type == FD_PTY_S)  pty_apri_riferimento((int)d.inode, 0);
        d.posizione_di = 0;
        FDV(figlio, fd) = d;
    }
    figlio->fdt_mia.libero_da = 0;

    /* --- the address space ------------------------------------------------ */
    proc_spazio_prendi(capo);
    r = paging_copia_spazio(capo, figlio->page_directory);
    if (r == 0) r = shm_fork(capo, figlio);
    if (r == 0) r = zone_copia(figlio, capo);   /* (0.371) */
    proc_spazio_lascia(capo);
    if (r != 0) goto via;

    /* --- and it runs: from the same int 0x80, with 0 ---------------------- */
    proc_prepara_fork(figlio, frame);
    proc_set_ready(figlio);

    klog(LOG_INFO, "SYSCALL fork: PID %u (filo %u) -> figlio PID %u",
         capo->pid, io->pid, figlio->pid);
    return (int32_t)figlio->pid;

via:
    klog(LOG_ERROR, "SYSCALL fork: PID %u, figlio non creato (%d)", capo->pid, r);
    proc_kill(figlio->pid);
    proc_reap_zombie(figlio);
    return r;
}

/* The group's detached threads that ended (their PCB is init's reaper's):
 * collected now, how many. Not the caller, never another group's. */
static int filo_staccati_raccogli(uint32_t tgid)
{
    Process *io = proc_get_current();
    uint32_t i;
    int      n = 0;

    if (g_init_task == NULL) return 0;
    for (i = 0; i < g_proc_posti; i++) {
        Process *p = PROC_POSTO(i);

        if (p == io || p->state != PROC_ZOMBIE || p->tgid != tgid) continue;
        if (p->pid == tgid || !p->staccato || p->ppid != g_init_task->pid) continue;
        proc_reap_zombie(p);
        n++;
    }
    return n;
}

int32_t sys_thread_crea(InterruptFrame *frame)
{
    uint32_t entry = FR_A1(frame);
    uint32_t arg   = FR_A2(frame);

    /* ! LA PARTENZA DEVE STARE NELLO SPAZIO UTENTE, e si guarda qui: un
     * indirizzo kernel messo li' dentro sarebbe codice privilegiato eseguito
     * su richiesta di un programma. */
    if (entry == 0 || entry >= USER_SPACE_END) return ERR(EFAULT);

    {
        /* ! UN FILO ALLA VOLTA PER GRUPPO (7 ottobre 2026). proc_thread_crea
         * sceglie la piazzola guardando i PCB che ci sono, ma il PCB del filo
         * nuovo nasce in fondo, dopo aver mappato lo stack e letto l'immagine
         * TLS dal file — e quella lettura puo' cedere la CPU. Due fili dello
         * stesso programma che ne creano uno nello stesso momento ricevevano la
         * STESSA piazzola (e lo stesso buffer TLS, che e' uno solo): il primo
         * che finiva smontava lo stack sotto i piedi dell'altro. E' lo stesso
         * lucchetto di mmap e sbrk, perche' e' la stessa cosa: lo spazio di
         * indirizzamento del gruppo. */
        Process *self = proc_get_current();
        Process *capo = self ? proc_spazio_capo(self) : NULL;
        int32_t  tid;
        Process *filo;

        if (capo != NULL) proc_spazio_prendi(capo);
        tid = proc_thread_crea(entry, arg);
        if (capo != NULL) proc_spazio_lascia(capo);
        /* ! DETACHED THREADS THAT ENDED HOLD THEIR SLOT UNTIL init's REAPER
         * PASSES, every 100 ms (voce 180 D, found by forkfiliprova at 64
         * bit): a thread spawning detached ones in a loop ran out of slots,
         * and pthread_create said EAGAIN with every thread already over.
         * Linux frees them at the exit. So, out of slots, the group's own
         * detached zombies are collected here - as thread_attendi collects
         * a joined one; proc_reap_zombie's compare-and-swap leaves each to
         * one reaper - and the creation tried again. */
        if (tid == ERR(EAGAIN) && capo != NULL && filo_staccati_raccogli(capo->tgid) > 0) {
            proc_spazio_prendi(capo);
            tid = proc_thread_crea(entry, arg);
            proc_spazio_lascia(capo);
        }
        filo = (tid > 0) ? proc_get_by_pid((uint32_t)tid) : NULL;

        /* A new thread inherits its creator's signal mask (POSIX). Its
         * alternate stack and pending set start empty. */
        if (filo != NULL && self != NULL) filo->seg_bloccati = self->seg_bloccati;
        return tid;
    }
}

int32_t sys_thread_esci(InterruptFrame *frame)
{
    /* proc_exit sa gia' distinguere: se chi esce e' un filo non porta via ne'
     * la memoria ne' i descrittori del gruppo. Non ritorna. */
    proc_exit((int32_t)FR_A1(frame));
    return 0;
}

int32_t sys_thread_attendi(InterruptFrame *frame)
{
    uint32_t  tid    = FR_A1(frame);
    int32_t  *codice = (int32_t *)FR_A2(frame);
    Process  *self   = proc_get_current();
    uint32_t  i;

    if (codice && !syscall_verify_scrivi(codice, sizeof(int32_t)))
        return ERR(EFAULT);
    if (tid == self->pid) return ERR(EINVAL);   /* aspettare se stessi: mai */

    for (;;) {
        Process *filo = NULL;
        uint32_t fl = read_eflags();     /* look and sleep with IF off: voce 7 */

        interrupts_disable();
        for (i = 0; i < g_proc_posti; i++) {
            Process *p = PROC_POSTO(i);

            if (p->state == PROC_UNUSED) continue;
            if (p->pid != tid)           continue;
            /* ! DEVE ESSERE DEL NOSTRO GRUPPO. Aspettare un task qualunque
             * sarebbe un modo per sapere quando muore un programma altrui. */
            if (p->tgid != self->tgid) { filo = NULL; i = g_proc_posti + 1; break; }
            filo = p;
            break;
        }
        if (filo == NULL || filo->staccato) {
            /* not ours / gone: ESRCH; detached: its PCB is init's reaper's */
            int32_t e = (filo == NULL) ? ERR(ESRCH) : ERR(EINVAL);

            if (fl & 0x200u) interrupts_enable();
            return e;
        }

        if (filo->state == PROC_ZOMBIE) {
            int32_t ex = filo->exit_code;

            if (fl & 0x200u) interrupts_enable();
            if (codice) *codice = ex;
            proc_reap_zombie(filo);
            return 0;
        }

        /* ! CI SI FA TROVARE COME PADRE PRIMA DI DORMIRE: proc_exit di un filo
         * sveglia il suo ppid, e senza questa riga chi aspetta non verrebbe
         * svegliato da nessuno — resterebbe bloccato con il filo gia' morto. */
        filo->ppid = self->pid;
        sched_block(PROC_BLOCKED);
        if (proc_interrotto()) return ERR(EINTR);   /* see sys_waitpid */
    }
}

/* =============================================================================
 * L'ATTESA CHE DORME — SYS_ATTESA_DORMI (204), SYS_ATTESA_SVEGLIA (205)
 *
 * ! IL VALORE ATTESO CHIUDE LA CORSA, ed e' l'unica ragione per cui questa
 * chiamata ha tre argomenti invece di due. Senza, fra il momento in cui chi
 * aspetta guarda il lucchetto e quello in cui si addormenta ci sta una
 * finestra: se il padrone lo lascia proprio li' in mezzo, la sveglia arriva
 * prima che ci sia qualcuno da svegliare e il filo dorme per sempre. Qui il
 * confronto lo fa il KERNEL, a interruzioni spente: o il valore e' ancora
 * quello e allora si dorme, o e' cambiato e allora non si dorme affatto.
 *
 * ! E LA PAGINA SI TOCCA PRIMA DI SPEGNERE LE INTERRUZIONI. Leggere memoria
 * utente puo' far scattare un page fault che vuole il disco, e un disco che si
 * aspetta a interruzioni spente e' una macchina ferma. Si legge una volta
 * fuori — che e' cio' che la fa caricare — e poi si rilegge dentro, dove il
 * confronto conta.
 * ============================================================================= */
int32_t sys_attesa_dormi(InterruptFrame *frame)
{
    uintptr_t dove   = FR_A1(frame);
    int32_t   atteso = (int32_t)FR_A2(frame);
    uint32_t  ms     = FR_A3(frame);
    Process  *self   = proc_get_current();
    int32_t   ora;

    if (!syscall_verify_ptr((void *)dove, sizeof(int32_t))) return ERR(EFAULT);

    ora = *(volatile int32_t *)dove;        /* fuori dal cli: fa caricare la pagina */

    interrupts_disable();
    if (*(volatile int32_t *)dove != atteso) {
        interrupts_enable();
        return ERR(EAGAIN);                 /* e' gia' cambiato: non si dorme */
    }
    (void)ora;

    /* ! E QUI SI RACCOGLIE LA SCROLLATA, dentro lo stesso `cli` che protegge il
     * valore atteso e per la stessa identica ragione: qualcuno puo' aver
     * chiesto a questo filo di fermarsi FRA la sua ultima occhiata e adesso.
     * Se dormisse, la richiesta resterebbe senza lettore. Si consuma — vedi
     * `scuoti` in sched.h: una scrollata sola, non un «non dormire mai piu'». */
    if (self->scuoti) {
        self->scuoti = 0;
        interrupts_enable();
        return ERR(EINTR);
    }

    proc_attesa_metti(self, (uint32_t)dove);   /* voce 22: into its bucket */
    self->block_until = 0;
    self->scade_us    = ms ? tempo_fra((uint64_t)ms * 1000u) : 0;

    sched_block(PROC_BLOCKED);              /* riaccende lui le interruzioni */

    /* Svegliati: o da proc_attesa_sveglia, o dalla scadenza, o da un segnale.
     * The last two leave it in the bucket. */
    interrupts_disable();
    proc_attesa_togli(self);
    self->attesa_dove = 0;
    self->block_until = 0;
    interrupts_enable();
    return 0;
}

int32_t sys_attesa_sveglia(InterruptFrame *frame)
{
    uintptr_t dove  = FR_A1(frame);
    int32_t  quanti = (int32_t)FR_A2(frame);
    int32_t  n;

    if (!syscall_verify_ptr((void *)dove, sizeof(int32_t))) return ERR(EFAULT);

    interrupts_disable();
    n = proc_attesa_sveglia(dove, quanti);
    interrupts_enable();
    return n;
}

/* =============================================================================
 * THE WAIT BETWEEN PROCESSES — SYS_ATTESA_DORMI_COMUNE (287), _SVEGLIA (288)
 * (0.373, sem_open for Qt's QSystemSemaphore)
 *
 * The same as above, keyed by the PHYSICAL address of the word: two
 * processes see a shared page at different addresses, the same frame.
 * ! ONLY ON A SHARED PAGE (PG_CONDIVISA, or a frame with more than one
 * owner): those never go to the disk, so the frame cannot change under a
 * sleeper. A private page could, and the wake-up would be lost: EINVAL.
 * ============================================================================= */
static int32_t attesa_fis_di(Process *self, uintptr_t dove, paddr_t *fis)
{
    uintptr_t pte;
    paddr_t   f;

    if (!syscall_verify_ptr((void *)dove, sizeof(int32_t)) || (dove & 3u)) return ERR(EFAULT);
    (void)*(volatile int32_t *)dove;            /* bring the page in, outside the cli */
    pte = paging_pte_leggi(self->page_directory, (vaddr_t)(dove & ~(uintptr_t)0xFFF));
    f   = paging_get_physical(self->page_directory, (vaddr_t)(dove & ~(uintptr_t)0xFFF));
    if (!(pte & PG_PRESENT) || f == 0) return ERR(EFAULT);
    if (!(pte & PG_CONDIVISA) && pmm_ref_count(f) < 2) return ERR(EINVAL);
    *fis = f | (paddr_t)(dove & 0xFFFu);
    return 0;
}

int32_t sys_attesa_dormi_comune(InterruptFrame *frame)
{
    uintptr_t dove   = FR_A1(frame);
    int32_t   atteso = (int32_t)FR_A2(frame);
    uint32_t  ms     = FR_A3(frame);
    Process  *self   = proc_get_current();
    paddr_t   fis;
    int32_t   r;

    if (self == NULL) return ERR(ESRCH);
    if ((r = attesa_fis_di(self, dove, &fis)) != 0) return r;

    interrupts_disable();
    if (*(volatile int32_t *)dove != atteso) { interrupts_enable(); return ERR(EAGAIN); }
    if (self->scuoti) { self->scuoti = 0; interrupts_enable(); return ERR(EINTR); }
    proc_attesa_metti_comune(self, fis);
    self->block_until = 0;
    self->scade_us    = ms ? tempo_fra((uint64_t)ms * 1000u) : 0;
    sched_block(PROC_BLOCKED);
    interrupts_disable();
    proc_attesa_togli(self);
    self->attesa_dove = 0;
    self->attesa_fis  = 0;
    self->block_until = 0;
    interrupts_enable();
    return 0;
}

int32_t sys_attesa_sveglia_comune(InterruptFrame *frame)
{
    uintptr_t dove   = FR_A1(frame);
    int32_t   quanti = (int32_t)FR_A2(frame);
    Process  *self   = proc_get_current();
    paddr_t   fis;
    int32_t   n;

    if (self == NULL) return ERR(ESRCH);
    if ((n = attesa_fis_di(self, dove, &fis)) != 0) return n;
    interrupts_disable();
    n = proc_attesa_sveglia_comune(fis, quanti);
    interrupts_enable();
    return n;
}

/* =============================================================================
 * LA CANCELLAZIONE ORDINATA — SYS_THREAD_FERMA (206), SYS_THREAD_FERMARSI (207)
 *
 * Il perche' sta in proc_filo_ferma(), in kernel/sched/sched.c: qui non
 * succede niente che valga la pena raccontare due volte.
 * ============================================================================= */
int32_t sys_thread_ferma(InterruptFrame *frame)
{
    uint32_t tid = FR_A1(frame);
    int32_t  r;

    interrupts_disable();
    r = proc_filo_ferma(tid);
    interrupts_enable();
    return r;
}

/* ! E' UNA LETTURA, E COSTA UNA CHIAMATA DI SISTEMA. Il filo la fa dove
 * decide lui — a ogni giro di un ciclo che lavora, la spesa e' quella di una
 * `int 0x80` ogni volta che si fa un pezzo di lavoro vero, e si vede solo se
 * il pezzo di lavoro e' piu' corto della chiamata. La strada per toglierla,
 * il giorno che qualcuno la misuri, e' che il kernel scriva il messaggio in
 * una parola del blocco TLS invece che nel PCB: il filo la leggerebbe con un
 * `movl %gs:...` e nessuna chiamata. Costa una parola di ABI del blocco TLS,
 * cioe' una decisione che non si torna indietro a prendere: non si paga
 * un'ABI per un'ottimizzazione che nessuno ha ancora misurato. */
int32_t sys_thread_fermarsi(InterruptFrame *frame)
{
    Process *self = proc_get_current();

    (void)frame;
    return self ? (int32_t)self->ferma : 0;
}

/* =============================================================================
 * I FILI STACCATI E LA PILA — SYS_THREAD_STACCA (217), SYS_THREAD_PILA (218)
 *
 * ! LA PILA LA DICE IL KERNEL perche' e' lui che l'ha piazzata: SpiderMonkey
 * misura quanto puo' ancora scendere prima di fermare una ricorsione di
 * JavaScript, e su un numero inventato scriverebbe nella guardia — o sotto.
 * ============================================================================= */
int32_t sys_thread_stacca(InterruptFrame *frame)
{
    uint32_t tid = FR_A1(frame);
    int32_t  r;

    interrupts_disable();
    r = proc_filo_stacca(tid);
    interrupts_enable();
    return r;
}

int32_t sys_thread_pila(InterruptFrame *frame)
{
    uint32_t  tid  = FR_A1(frame);
    uint32_t *out  = (uint32_t *)FR_A2(frame);
    Process  *self = proc_get_current();
    Process  *p;

    if (!syscall_verify_scrivi(out, 2 * sizeof(uint32_t))) return ERR(EFAULT);
    p = tid ? proc_get_by_pid(tid) : self;
    if (p == NULL || p->state == PROC_ZOMBIE) return ERR(ESRCH);
    if (p->tgid != self->tgid)                return ERR(ESRCH);
    if (p->user_stack_limit == 0)             return ERR(ENOSYS);
    out[0] = p->user_stack_limit;
    out[1] = p->user_stack_top;
    return 0;
}

/* SYS_PROC_GRUPPO (164): il tgid di un pid. Vedi syscall.h. */
int32_t sys_proc_gruppo(InterruptFrame *frame)
{
    uint32_t pid = FR_A1(frame);
    Process *p   = pid ? proc_get_by_pid(pid) : proc_get_current();

    if (p == NULL) return ERR(ESRCH);
    return (int32_t)p->tgid;
}

/* =============================================================================
 * SYS_CONSOLE_SETFG (232) -- Dichiara il processo in primo piano
 *
 * ebx = pid (0 = nessuno)
 *
 * Lo chiama la shell: se stessa quando torna al prompt, il figlio quando
 * ne aspetta uno in primo piano. Vale per la console DEL CHIAMANTE — non
 * si puo' toccare il primo piano di una console altrui, che sarebbe un
 * modo per rubare la tastiera a un'altra shell.
 * ============================================================================= */
/* Who may be named "in the foreground" (the one Ctrl+C stops): nobody (0),
 * or a live process of the same user; root names anybody. ! A pty and a
 * byte 3 used to stop any process, a root daemon or ip.drv included
 * (analisi voci 52 and 43). Kernel tasks never. */
static int32_t primo_piano_permesso(Process *self, uint32_t pid)
{
    Process *q;

    if (pid == 0) return 0;
    q = proc_get_by_pid(pid);
    if (q == NULL || q->state == PROC_ZOMBIE)   return ERR(ESRCH);
    if (q->nel_kernel)                          return ERR(EPERM);
    if (self->uid != 0 && q->uid != self->uid)  return ERR(EPERM);
    return 0;
}

int32_t sys_console_setfg(InterruptFrame *frame)
{
    uint32_t pid  = FR_A1(frame);
    Process *proc = proc_get_current();
    int32_t  e    = primo_piano_permesso(proc, pid);

    if (e != 0) return e;
    sched_set_console_fg(proc->console, fg_nomina(proc, pid));
    return 0;
}

/* =============================================================================
 * SYS_CONSOLE_GRAFICA (233) -- Chi rivendica la console della grafica
 *
 * ebx = 0 chiedi, 1 prendi (quella del chiamante), 2 lascia
 *
 * ! SERVE PERCHE' UNA CONSOLE SENZA NESSUNO SOPRA NON E' UN POSTO DOVE
 * ANDARE. La grafica sta sull'ultima console, e finche' il server non c'e'
 * quella console e' uno schermo nero con una shell che nessuno guarda:
 * portarcisi con Alt+Fn vuol dire sparire dentro il nulla e non capire come
 * tornare indietro. Con questa voce il driver di tastiera sa se quel tasto ha
 * un senso adesso, e se non ce l'ha non fa niente — che e' la risposta giusta
 * a un tasto che non porta da nessuna parte.
 *
 * ! E LO STATO STA NEL KERNEL, non nel server: quando il server MUORE — anche
 * male, anche ucciso — il kernel deve poter dire «li' non c'e' piu' niente».
 * Un flag tenuto dal server morirebbe con lui, lasciando la porta aperta su
 * una stanza vuota. Chi la teneva si ricontrolla a ogni domanda: se quel
 * processo non c'e' piu', la console torna libera da sola.
 * ============================================================================= */
static int32_t g_console_grafica = -1;   /* quale console, -1 = nessuna */
static uint32_t g_console_grafica_pid = 0;
/* (0.392, voce 184) the holder let go of the screen for a mode change: its
 * framebuffer is not mapped, and SYS_VIDEO_CAMBIA is allowed. Back to 0 when
 * the holder resumes, or dies. */
static uint32_t g_console_grafica_pausa = 0;

/* The holder's group leader, NULL when nobody holds the graphics. */
static Process *fb_capo_tenente(void)
{
    Process *p;

    if (g_console_grafica < 0 || g_console_grafica_pid == 0) return NULL;
    p = proc_get_by_pid(g_console_grafica_pid);
    if (p == NULL || p->state == PROC_ZOMBIE) return NULL;
    return proc_spazio_capo(p) ? proc_spazio_capo(p) : p;
}

/* The screen's pages out of c's space; the virtual pages stay taken. */
static void fb_smappa(Process *c)
{
    uint32_t i;

    if (c == NULL || !c->fb_mappato || c->page_directory == NULL) { if (c) c->fb_mappato = 0; return; }
    for (i = 0; i < c->fb_mappato; i++)
        paging_unmap_page(c->page_directory, (uint32_t)c->fb_va + i * PAGE_SIZE);
    c->fb_mappato = 0;
}

/* ! VGA.C ASKS THIS FOR EVERY CHARACTER WRITTEN ON THE VISIBLE CONSOLE, so
 * the liveness check happens here too, and a zombie counts as dead: a
 * server that crashed must give its console back to the text, or whatever
 * is printed there afterwards would stay invisible for good. The lookup runs
 * only while a graphics console exists. */
int32_t console_grafica_attuale(void)
{
    if (g_console_grafica >= 0 && g_console_grafica_pid != 0) {
        Process *p = proc_get_by_pid(g_console_grafica_pid);

        if (p == NULL || p->state == PROC_ZOMBIE) {
            g_console_grafica       = -1;
            g_console_grafica_pid   = 0;
            g_console_grafica_pausa = 0;
        }
    }
    return g_console_grafica;
}

/* =============================================================================
 * SYS_CONSOLE_CTRLC (216) — who Ctrl+C stops on a text console
 *
 * The keyboard driver asks it when Ctrl+C arrives in cooked mode, then asks
 * the USER («fermo il programma?») and stops it with SYS_INTERROMPI. See
 * sched_console_ctrlc in sched.h and ctrl_c() in drivers/kbd/kbd.c.
 *
 * ! A PID THAT IS GONE ANSWERS 0: the shell clears the value when it is back
 * at the prompt, but a shell killed while it waited never does, and pids are
 * reused — the next Ctrl+C would offer to stop a stranger.
 * ============================================================================= */
int32_t sys_console_ctrlc(InterruptFrame *frame)
{
    uint32_t console = FR_A1(frame);
    uint32_t pid;
    Process *self = proc_get_current();
    Process *p;

    if (self == NULL || self->uid != 0) return ERR(EPERM);
    if (console >= VGA_N_CONSOLE) return ERR(EINVAL);
    {
        int32_t fg = sched_console_ctrlc(console);

        if (fg == 0) return 0;
        /* a group: one of its programs stands for it, sys_interrompi takes
         * them all (L11) */
        pid = fg > 0 ? (uint32_t)fg : gruppo_portavoce((uint32_t)-fg);
    }
    p = proc_get_by_pid(pid);
    if (p == NULL || p->state == PROC_ZOMBIE) {
        sched_set_console_ctrlc(console, 0);
        return 0;
    }
    return (int32_t)pid;
}

int32_t sys_console_grafica(InterruptFrame *frame)
{
    uint32_t azione = FR_A1(frame);
    Process *proc   = proc_get_current();

    /* Chi la teneva e' ancora vivo? Se no, la console e' libera. */
    if (g_console_grafica >= 0 && g_console_grafica_pid != 0 &&
        proc_get_by_pid(g_console_grafica_pid) == NULL) {
        g_console_grafica       = -1;
        g_console_grafica_pid   = 0;
        g_console_grafica_pausa = 0;
    }

    /* ! 3 PAUSE, 4 RESUME, 5 WHO (0.392, voce 184): the desktop changes the
     * screen's mode while it runs. 3, by the holder only: its framebuffer
     * goes out of its space and the card's driver may call video_cambia
     * (EBUSY otherwise); 4 ends it (the desktop maps the new screen with
     * fb_map); 5 says the holder's pid, so a card's driver serves a mode
     * request from the one sitting at the screen, or from root. */
    if (azione == 3 || azione == 4) {
        Process *capo = fb_capo_tenente();

        if (capo == NULL || capo != (proc_spazio_capo(proc) ? proc_spazio_capo(proc) : proc))
            return ERR(EPERM);
        if (azione == 3) { fb_smappa(capo); g_console_grafica_pausa = 1; }
        else             g_console_grafica_pausa = 0;
        return 0;
    }
    if (azione == 5) return fb_capo_tenente() ? (int32_t)g_console_grafica_pid : 0;

    if (azione == 1) {
        g_console_grafica     = (int32_t)proc->console;
        g_console_grafica_pid = proc->pid;
        vga_registro_semina(proc->console);   /* @EXWIN-LOG: the lines before */
        return g_console_grafica;
    }
    if (azione == 2) {
        /* La lascia solo chi l'aveva presa: un altro processo non deve poter
         * dichiarare spenta una grafica che sta girando. */
        if (g_console_grafica_pid == proc->pid) {
            g_console_grafica       = -1;
            g_console_grafica_pid   = 0;
            g_console_grafica_pausa = 0;
        }
        return 0;
    }
    return g_console_grafica;
}

/* =============================================================================
 * SYS_CONSOLE_TESTO (214) -- the text of the graphics console (@EXWIN-LOG)
 *
 * ebx = buffer, ecx = size. Returns the bytes written, or -1 when there is no
 * graphics. Same user as the holder, or root: see syscall.h.
 * ============================================================================= */
int32_t sys_console_testo(InterruptFrame *frame)
{
    char     *buf  = (char *)FR_A1(frame);
    uint32_t  max  = FR_A2(frame);
    Process  *proc = proc_get_current();
    Process  *chi;

    if (max == 0) return 0;
    if (!syscall_verify_scrivi(buf, max)) return ERR(EFAULT);

    if (g_console_grafica < 0 || g_console_grafica_pid == 0) return -1;
    chi = proc_get_by_pid(g_console_grafica_pid);
    if (chi == NULL || chi->state == PROC_ZOMBIE) return -1;
    if (proc->uid != 0 && proc->uid != chi->uid) return ERR(EPERM);

    return (int32_t)vga_console_testo((uint32_t)g_console_grafica, buf, max);
}

/* SYS_CONSOLE_REGISTRO (215): the log ring, with the same rules as above. */
int32_t sys_console_registro(InterruptFrame *frame)
{
    char     *buf  = (char *)FR_A1(frame);
    uint32_t  max  = FR_A2(frame);
    Process  *proc = proc_get_current();
    Process  *chi;

    if (max == 0) return 0;
    if (!syscall_verify_scrivi(buf, max)) return ERR(EFAULT);

    if (g_console_grafica < 0 || g_console_grafica_pid == 0) return -1;
    chi = proc_get_by_pid(g_console_grafica_pid);
    if (chi == NULL || chi->state == PROC_ZOMBIE) return -1;
    if (proc->uid != 0 && proc->uid != chi->uid) return ERR(EPERM);

    return (int32_t)vga_console_registro(buf, max);
}

/* Riferimento al pool PCB globale (definito in sched.c) */

/* =============================================================================
 * SYS_GETPID (20) -- Ritorna il PID del processo corrente
 * ============================================================================= */
int32_t sys_getpid(InterruptFrame *frame)
{
    (void)frame;
    return (int32_t)proc_get_current()->pid;
}

/* =============================================================================
 * SYS_GETPPID (64) -- Ritorna il PPID del processo corrente
 * ============================================================================= */
int32_t sys_getppid(InterruptFrame *frame)
{
    Process *self = proc_get_current();

    (void)frame;

    /* ! PER UN FILO E' IL PADRE DEL GRUPPO, non il suo. Dal 7 settembre 2026
     * il ppid di un filo sta dentro il gruppo (vedi proc_thread_crea), e
     * quello serve al kernel per sapere chi svegliare: a chi CHIEDE «chi mi
     * ha lanciato» la risposta giusta resta una sola, la stessa che avrebbe
     * il processo. */
    if (self->tgid != self->pid) {
        Process *capo = proc_get_by_pid(self->tgid);

        if (capo != NULL) return (int32_t)capo->ppid;
    }

    return (int32_t)self->ppid;
}

/* =============================================================================
 * SYS_MMAP (90) -- Mappa memoria virtuale nel processo
 *
 * ebx = puntatore a struct MmapParams
 *
 * Gestisce:
 *   MAP_ANONYMOUS: alloca pagine fisiche nuove
 *   MAP_FIXED:     mappa a indirizzo esatto richiesto
 *   (MAP_FILE non implementato -- richiede Fase 3)
 *
 * Ritorna: indirizzo virtuale mappato, o errore negativo
 * ============================================================================= */
static int32_t mmap_dentro(InterruptFrame *frame, uint32_t *pagine);

/* (0.395, D64 point 2) whatever mmap gave - a hole, heap_end, MAP_FIXED - is
 * no longer a hole of the space */
int32_t sys_mmap(InterruptFrame *frame)
{
    Process *proc   = proc_get_current();
    Process *c      = proc_spazio_capo(proc);
    uint32_t pagine = 0;
    int32_t  r      = mmap_dentro(frame, &pagine);

    if ((uint32_t)r != 0 && (uint32_t)r < 0xFFFFF001u && pagine != 0)
        buchi_togli(c ? c : proc, (uint32_t)r, (uint32_t)r + pagine * PAGE_SIZE);
    return r;
}

static int32_t mmap_dentro(InterruptFrame *frame, uint32_t *pagine)
{
    MmapParams *p    = (MmapParams *)FR_A1(frame);
    Process    *proc = proc_get_current();
    uint64_t    da_file;                /* the offset in the file */
    uint32_t    pages;
    uint32_t    vaddr;
    uint32_t    i;
    uint32_t    pg_flags;

    if (!syscall_verify_ptr(p, sizeof(MmapParams))) return ERR(EFAULT);

    if (p->length == 0) return ERR(EINVAL);
    /* (0.409, listabug K7) before MAP_FIXED takes anything away */
    if (!(p->flags & (MAP_SHARED | MAP_PRIVATE))) return ERR(EINVAL);
    if (!(p->flags & MAP_ANONYMOUS) &&
        (p->fd < 0 || p->fd >= FD_N(proc) || FDV(proc, p->fd).type == FD_UNUSED)) return ERR(EBADF);
    da_file = (p->flags & MAP_IN_PAGINE) ? (uint64_t)p->offset * PAGE_SIZE : p->offset;

    pages = ALIGN_UP(p->length, PAGE_SIZE) / PAGE_SIZE;
    *pagine = pages;

    /* Determina indirizzo virtuale */
    if (p->flags & MAP_FIXED) {
        uint32_t fine;

        vaddr = p->addr & 0xFFFFF000;
        if (vaddr < USER_SPACE_BASE || vaddr >= USER_SPACE_END)
            return ERR(EINVAL);

        if (pages > (USER_SPACE_END - vaddr) / PAGE_SIZE) return ERR(EINVAL);
        fine = vaddr + pages * PAGE_SIZE;

        /* ! MAP_FIXED NON PUO' PRENDERSI LA ZONA DEL KERNEL (0.156).
         *
         * Su POSIX MAP_FIXED sostituisce cio' che trova, e va bene finche'
         * si tratta di roba del processo. Il blocco TLS e la riserva dello
         * stack non lo sono: il kernel ci tiene degli invarianti sopra —
         * tls_tp punta dentro il primo, e page_fault_handler conta di
         * poter mappare lui le pagine della seconda. Rimpiazzarli non da'
         * un errore, da' un processo che legge variabili __thread altrui o
         * uno stack che smette di crescere. Chi lo chiede si sbaglia, e
         * qui glielo si dice invece di ubbidire. */
        if (proc->heap_max != 0 && fine > proc->heap_max) {
            klog(LOG_WARN, "SYSCALL mmap: PID %u chiede MAP_FIXED a "
                 "0x%08x-0x%08x, oltre il tetto 0x%08x",
                 proc->pid, vaddr, fine, proc->heap_max);
            return ERR(EINVAL);
        }
    } else if ((vaddr = buchi_cerca(proc_spazio_capo(proc) ? proc_spazio_capo(proc) : proc,
                                    pages)) != 0) {
        /* (0.395, D64 point 2) a hole munmap left below heap_end: the space
         * is used again before heap_end grows (sys_mmap takes it off) */
    } else {
        /* Alloca nel heap utente (cresce verso l'alto) */
        vaddr = ALIGN_UP(proc->heap_end, PAGE_SIZE);
        if (vaddr < USER_SPACE_BASE) vaddr = USER_SPACE_BASE;

        /* Lo stesso tetto di sbrk, e per la stessa ragione: questa via
         * fa crescere heap_end, quindi senza controllo mmap scavalcherebbe
         * il confine che sbrk rispetta. Vedi kernel/include/sched.h. */
        if (proc->heap_max == 0) {
            klog(LOG_ERROR, "SYSCALL mmap: PID %u non ha uno heap", proc->pid);
            return ERR(ENOMEM);
        }
        if (vaddr > proc->heap_max ||
            pages > (proc->heap_max - vaddr) / PAGE_SIZE) {
            klog(LOG_WARN, "SYSCALL mmap: PID %u chiede %u pagine a 0x%08x, "
                 "il tetto e' 0x%08x", proc->pid, pages, vaddr, proc->heap_max);
            return ERR(ENOMEM);
        }
    }

    /* Flag pagine. PROT_NONE is a present page without PG_USER: the frame is
     * there, ring 3 cannot touch it until mprotect says so (paging_proteggi
     * explains why it is not "not present"). */
    pg_flags = PG_PRESENT;
    if (p->prot & (PROT_READ | PROT_WRITE | PROT_EXEC)) pg_flags |= PG_USER;
    if (p->prot & PROT_WRITE) pg_flags |= PG_WRITABLE;
    if (!(p->prot & PROT_EXEC)) pg_flags |= PG_NOEXEC;

    /* ! MAP_FIXED SOPRA PAGINE GIA' MAPPATE LE LIBERA PRIMA (kernel 0.234).
     * paging_map_page sostituisce la PTE e basta: la pagina fisica di prima
     * restava allocata e irraggiungibile. Il JIT di SpiderMonkey impegna e
     * restituisce la sua memoria proprio cosi' (mmap MAP_FIXED sopra la
     * riserva), migliaia di volte: era una perdita a ogni giro. Le pagine
     * condivise (librerie: pmm_ref_count > 1) si staccano senza liberarle. */
    if (p->flags & MAP_FIXED) {
        for (i = 0; i < pages; i++) {
            uint32_t va = vaddr + i * PAGE_SIZE;
            paddr_t  pa = paging_get_physical(proc->page_directory, va);
            if (pa) pmm_free_page(pa & ~(paddr_t)(PAGE_SIZE - 1));
            paging_unmap_page(proc->page_directory, va);
        }
        zona_togli(proc, vaddr, pages);         /* a zone there is gone too (0.371) */
    }

    /* =====================================================================
     * ! MEMORY THAT IS A DESCRIPTOR (FD_SHM, 0.358, voce 115): its pages, the
     * same ones every process that holds it maps (shmfd.h). Only MAP_SHARED:
     * MAP_PRIVATE of it would want copy on write of shared pages, and nobody
     * asks it (Gecko maps its zones shared) - EINVAL, said in the log. A
     * read-only descriptor does not map for writing (EACCES, as POSIX says).
     * ===================================================================== */
    if (!(p->flags & MAP_ANONYMOUS) && p->fd >= 0 && p->fd < FD_N(proc) &&
        FDV(proc, p->fd).type == FD_SHM) {
        int32_t r;

        if (!(p->flags & MAP_SHARED)) {
            klog(LOG_WARN, "SYSCALL mmap: PID %u, MAP_PRIVATE di una memoria "
                 "condivisa (fd %d): non c'e'", proc->pid, p->fd);
            return ERR(EINVAL);
        }
        if ((p->prot & PROT_WRITE) && (FDV(proc, p->fd).flags & 3u) == O_RDONLY)
            return ERR(EACCES);
        if ((p->offset & (PAGE_SIZE - 1)) || (p->flags & MAP_IN_PAGINE)) return ERR(EINVAL);
        r = shmfd_mappa((int)FDV(proc, p->fd).inode, proc, vaddr, pages,
                        p->offset / PAGE_SIZE,
                        pg_flags | ((FDV(proc, p->fd).flags & 3u) == O_RDONLY
                                    ? PG_CONDIVISA_RO : 0u));
        if (r < 0) return r;
        if (vaddr + pages * PAGE_SIZE > proc->heap_end)
            proc->heap_end = vaddr + pages * PAGE_SIZE;
        return (int32_t)vaddr;
    }
    /* =====================================================================
     * ! A FILE MAPPED WITHOUT WRITING IS THE CACHE'S PAGES (0.370,
     * debug/bug_FIREFOX001 C1). Until 0.369 the kernel said ENODEV and the
     * libc made a private copy of the whole file: Gecko maps the two omni.ja
     * (106 MB) in every process, 0.8-1.1 GB for 8-11 processes. Now each
     * whole page comes from filecache.c, one frame for the whole machine,
     * read only (an mprotect for writing makes it copy-on-write: the frame
     * has more owners, paging_proteggi); the last partial page and the
     * pages past the end are private, with zeros.
     *
     * ! AT THE FIRST TOUCH SINCE 0.371 (voce 120): the mapping is a ZONE
     * (mm/zone.c) and a page comes when the program touches it. Until 0.370
     * all the pages came here: Firefox's first process read the two omni.ja
     * whole before it could do anything.
     *
     * ! MAP_PRIVATE WRITABLE TOO SINCE 0.388 (D29: HotSpot maps its CDS
     * archive so): the same zone, its pages copy-on-write - the cache's
     * frame until the first write, then the process's own copy (the fork
     * machinery, pf_copia_su_scrittura). Until 0.387 ENODEV and the libc
     * read the whole file into a copy. MAP_SHARED writable is below.
     * ===================================================================== */
    if (!(p->flags & MAP_ANONYMOUS) && p->fd >= 0 && p->fd < FD_N(proc) &&
        FDV(proc, p->fd).type == FD_FILE &&
        (!(p->prot & PROT_WRITE) || !(p->flags & MAP_SHARED)) &&
        (p->prot & (PROT_READ | PROT_WRITE | PROT_EXEC))) {
        int h = (int)FDV(proc, p->fd).inode;

        if (da_file & (PAGE_SIZE - 1)) return ERR(EINVAL);
        if ((FDV(proc, p->fd).flags & 3u) == O_WRONLY) return ERR(EACCES);
        {
            int32_t r = zona_aggiungi(proc, vaddr, pages, h, da_file,
                                      (pg_flags & ~(uint32_t)PG_WRITABLE) |
                                      ((p->prot & PROT_WRITE) ? PG_COW : 0u));

            if (r != 0) {
                klog(LOG_WARN, "SYSCALL mmap: PID %u, file fd %d: zona di %u pagine "
                     "non data (%d)", proc->pid, p->fd, pages, r);
                return r == -EBADF ? ERR(EBADF) : ERR(ENOMEM);
            }
        }
        if (vaddr + pages * PAGE_SIZE > proc->heap_end)
            proc->heap_end = vaddr + pages * PAGE_SIZE;
        return (int32_t)vaddr;
    }
    /* =====================================================================
     * ! MAP_SHARED FOR WRITING IS THE FILE'S OWN PAGES (0.388, D20a): one
     * object per file (mm/filemap.c), the same frames in every process that
     * maps it, read() and write() through them; msync, munmap, exit and
     * sync() write them back. Until 0.387 ENODEV, and each process had the
     * libc's private copy: two programs on one SQLite WAL database did not
     * see each other. The descriptor must be open for reading and writing
     * (EACCES, as POSIX).
     * ===================================================================== */
    if (!(p->flags & MAP_ANONYMOUS) && p->fd >= 0 && p->fd < FD_N(proc) &&
        FDV(proc, p->fd).type == FD_FILE && (p->flags & MAP_SHARED) &&
        (p->prot & PROT_WRITE)) {
        int     h = (int)FDV(proc, p->fd).inode;
        int32_t r;

        if (da_file & (PAGE_SIZE - 1)) return ERR(EINVAL);
        if ((FDV(proc, p->fd).flags & 3u) != O_RDWR) return ERR(EACCES);
        r = zona_aggiungi_scrivibile(proc, vaddr, pages, h, da_file,
                                     pg_flags | PG_WRITABLE);
        if (r != 0) {
            klog(LOG_WARN, "SYSCALL mmap: PID %u, file fd %d scrivibile: zona di %u "
                 "pagine non data (%d)", proc->pid, p->fd, pages, r);
            return r == -EBADF ? ERR(EBADF) : ERR(ENOMEM);
        }
        if (vaddr + pages * PAGE_SIZE > proc->heap_end)
            proc->heap_end = vaddr + pages * PAGE_SIZE;
        return (int32_t)vaddr;
    }
    if (!(p->flags & MAP_ANONYMOUS) && p->fd >= 0) return ERR(ENODEV);

    /* ! PROT_NONE SI RISERVA SOLTANTO (0.230; anche con MAP_FIXED dal 0.234,
     * ed e' il «decommit» del JIT): lo spazio e' del processo, le pagine
     * fisiche arrivano con mprotect. Vedi PG_RISERVA in paging.h. */
    if (!(p->prot & (PROT_READ | PROT_WRITE | PROT_EXEC))) {
        for (i = 0; i < pages; i++) {
            if (paging_riserva(proc->page_directory, vaddr + i * PAGE_SIZE) != 0) {
                uint32_t j;
                for (j = 0; j < i; j++)
                    paging_unmap_page(proc->page_directory, vaddr + j * PAGE_SIZE);
                return ERR(ENOMEM);
            }
        }
        if (vaddr + pages * PAGE_SIZE > proc->heap_end)
            proc->heap_end = vaddr + pages * PAGE_SIZE;
        klog(LOG_DEBUG, "SYSCALL mmap: %u pagine RISERVATE a 0x%08x", pages, vaddr);
        return (int32_t)vaddr;
    }

    /* =====================================================================
     * ! MAP_SHARED | MAP_ANONYMOUS IS MEMORY THAT A fork KEEPS IN COMMON
     * (0.313, voce 33). Before fork there was nobody to share it with and it
     * was private memory like the rest. Now the parent and its children must
     * see each other's writes in it (the scoreboard of Apache prefork, the
     * counters of a preforked server): the pages are given NOW and marked
     * PG_CONDIVISA - a promise (PG_PIGRA) would give parent and child two
     * different zero pages at their first touch.
     * ===================================================================== */
    if (p->flags & MAP_SHARED) {
        for (i = 0; i < pages; i++) {
            uint32_t va = vaddr + i * PAGE_SIZE;
            paddr_t  f  = pmm_alloc_page_utente();

            if (f != 0) paging_azzera_fisica(f);
            if (f == 0 || paging_map_page(proc->page_directory, va, f,
                                          pg_flags | PG_CONDIVISA) != 0) {
                uint32_t j;

                if (f != 0) pmm_free_page(f);
                for (j = 0; j < i; j++) {
                    paddr_t g = paging_get_physical(proc->page_directory, vaddr + j * PAGE_SIZE);

                    paging_unmap_page(proc->page_directory, vaddr + j * PAGE_SIZE);
                    if (g) pmm_free_page(g & ~(paddr_t)(PAGE_SIZE - 1));
                }
                return ERR(ENOMEM);
            }
        }
        if (vaddr + pages * PAGE_SIZE > proc->heap_end)
            proc->heap_end = vaddr + pages * PAGE_SIZE;
        klog(LOG_DEBUG, "SYSCALL mmap: %u pagine CONDIVISE a 0x%08x", pages, vaddr);
        return (int32_t)vaddr;
    }

    /* ! LE PAGINE SI PROMETTONO, NON SI DANNO (kernel 0.236): ognuna arriva
     * azzerata al primo accesso. Vedi PG_PIGRA in paging.h per le misure che
     * l'hanno deciso. Qui si alloca solo la tabella che le descrive. */
    for (i = 0; i < pages; i++) {
        if (paging_pigra(proc->page_directory, vaddr + i * PAGE_SIZE, pg_flags) != 0) {
            uint32_t j;
            for (j = 0; j < i; j++)
                paging_unmap_page(proc->page_directory, vaddr + j * PAGE_SIZE);
            return ERR(ENOMEM);
        }
    }

    /* Aggiorna heap_end del processo */
    uint32_t mapped_end = vaddr + pages * PAGE_SIZE;
    if (mapped_end > proc->heap_end) proc->heap_end = mapped_end;

    klog(LOG_DEBUG, "SYSCALL mmap: %u pagine a 0x%08x (prot=0x%x)",
         pages, vaddr, p->prot);

    return (int32_t)vaddr;
}

/* =============================================================================
 * SYS_MPROTECT (125) -- change the access rights of pages already mapped
 *
 * ebx = addr (page aligned, as POSIX wants), ecx = length, edx = PROT_*.
 * The work and the reasons are in paging_proteggi (kernel/mm/paging.c).
 * ============================================================================= */
int32_t sys_mprotect(InterruptFrame *frame)
{
    uint32_t addr = FR_A1(frame);
    uint32_t len  = FR_A2(frame);
    uint32_t prot = FR_A3(frame);
    Process *proc = proc_get_current();
    uint32_t pages;

    if (proc == NULL) return ERR(ESRCH);
    if (addr & (PAGE_SIZE - 1)) return ERR(EINVAL);
    if (prot & ~(uint32_t)(PROT_READ | PROT_WRITE | PROT_EXEC)) return ERR(EINVAL);
    if (len == 0) return 0;
    if (addr < USER_SPACE_BASE || addr >= USER_SPACE_END) return ERR(ENOMEM);

    pages = ALIGN_UP(len, PAGE_SIZE) / PAGE_SIZE;
    if (pages > (USER_SPACE_END - addr) / PAGE_SIZE) return ERR(ENOMEM);

    {
        int32_t r = (int32_t)paging_proteggi(proc, addr, pages, prot);

        /* the pages a file zone has still to give get them too (0.388) */
        if (r == 0 && zona_permessi(proc, addr, pages, (prot & (PROT_READ | PROT_EXEC)) != 0,
                                    (prot & PROT_WRITE) != 0, (prot & PROT_EXEC) != 0) != 0)
            return ERR(ENOMEM);
        return r;
    }
}

/* =============================================================================
 * SYS_MUNMAP (91) -- Rimuove un mapping
 *
 * ebx = addr
 * ecx = length
 * ============================================================================= */
int32_t sys_munmap(InterruptFrame *frame)
{
    uint32_t  addr   = FR_A1(frame) & 0xFFFFF000;
    uint32_t  length = FR_A2(frame);
    Process  *proc   = proc_get_current();
    uint32_t  pages  = ALIGN_UP(length, PAGE_SIZE) / PAGE_SIZE;
    uint32_t  i;

    if (addr < USER_SPACE_BASE || addr >= USER_SPACE_END) return ERR(EINVAL);
    if (length == 0) return ERR(EINVAL);
    /* (0.341) ! THE END TOO, as mmap and mprotect do: munmap(0xBFFFF000,
     * 0x44001000) ran through the kernel's pages, wrapped round to its
     * identity map and freed its frames; any user brought the machine down. */
    if (pages == 0 || pages > (USER_SPACE_END - addr) / PAGE_SIZE) return ERR(EINVAL);

    /* ! ONE TLB ROUND FOR THE WHOLE RANGE, AND THE FRAMES FREED AFTER IT
     * (0.321): another thread may be running this space on another
     * processor. Unmap first, then hand the frame over (paging.h). */
    {
        int lotto = paging_lotto_apri(proc->page_directory);

        for (i = 0; i < pages; i++) {
            uint32_t va   = addr + i * PAGE_SIZE;
            paddr_t  phys = paging_get_physical(proc->page_directory, va);
            paging_unmap_page(proc->page_directory, va);
            if (phys) paging_lotto_libera(phys);
        }
        paging_lotto_chiudi(lotto);
    }
    zona_togli(proc, addr, pages);              /* (0.371) mm/zone.c */

    /* ! SE LA ZONA ERA IN CIMA, IL CONFINE TORNA GIU' (kernel 0.158).
     *
     * Prima non succedeva mai: le pagine fisiche tornavano al PMM ma
     * heap_end restava dov'era. Ogni ciclo mmap/munmap si mangiava un
     * pezzo di SPAZIO DI INDIRIZZAMENTO che non tornava piu' — e il
     * garbage collector di GCC (ggc-page.cc) fa esattamente quel ciclo,
     * migliaia di volte, su ogni file che compila.
     *
     * Non e' una perdita di memoria fisica, e infatti non si vedeva: si
     * vedrebbe solo dopo molto lavoro, come una mmap che comincia a
     * fallire con dello spazio apparentemente libero.
     *
     * Solo la CIMA si puo' recuperare, come per sbrk: un buco in mezzo
     * resta un buco, perche' heap_end e' un confine e non una mappa. */
    /* (0.395, D64 point 2) e ora anche un buco in mezzo torna buono: va
     * nella lista dello spazio (mm/zone.c), e mmap lo prende prima di far
     * salire heap_end. In cima, i buchi appena sotto scendono con lui. */
    {
        Process *c    = proc_spazio_capo(proc) ? proc_spazio_capo(proc) : proc;
        uint32_t fine = addr + pages * PAGE_SIZE;

        if (addr >= proc->heap_start && addr < proc->heap_end && fine >= proc->heap_end) {
            proc->heap_end = buchi_cima(c, addr);
            klog(LOG_DEBUG, "SYSCALL munmap: confine riportato a 0x%08x", proc->heap_end);
        } else if (addr >= proc->heap_start && fine < proc->heap_end) {
            (void)buchi_aggiungi(c, addr, fine);    /* no room: lost, as before 0.395 */
        }
    }

    klog(LOG_DEBUG, "SYSCALL munmap: %u pagine da 0x%08x", pages, addr);
    return 0;
}

/* =============================================================================
 * SYS_IOCTL (54) -- Controllo device
 *
 * ebx = fd
 * ecx = request
 * edx = arg
 * ============================================================================= */
int32_t sys_ioctl(InterruptFrame *frame)
{
    int32_t  fd      = (int32_t)FR_A1(frame);
    uint32_t  request = (uint32_t)FR_A2(frame);
    uintptr_t arg     = FR_A3(frame);
    Process *proc    = proc_get_current();
    int      is_tty;

    extern int drv_ioctl(int cmd, void *arg);

    if (fd < 0 || fd >= FD_N(proc))      return ERR(EBADF);
    if (FDV(proc, fd).type == FD_UNUSED) return ERR(EBADF);

    /* ! A PSEUDO-TERMINAL IS A TERMINAL (25 October 2026, termios): its
     * modes and its size are the pty's, from either end. Until today every
     * ioctl on it said ENOTTY, so isatty() was false in a telnet session. */
    if (FDV(proc, fd).type == FD_PTY_S || FDV(proc, fd).type == FD_PTY_M) {
        uint32_t dim = 0;
        int32_t  ses = sessione_ioctl(proc, TTY_PTY(FDV(proc, fd).inode),
                                      FDV(proc, fd).type == FD_PTY_M, request, arg);

        if (ses != 1) return ses;           /* tcsetpgrp and the like (L11) */
        switch (request) {
            case PTY_TCGETS: case PTY_TCSETS: case PTY_TCSETSW: case PTY_TCSETSF:
                dim = sizeof(PtyTermios); break;
            case PTY_TIOCGWINSZ: case PTY_TIOCSWINSZ:
                dim = 8; break;
            case PTY_TIOCGPTN: case PTY_TIOCSPTLCK:
                /* only on the master, as on Linux: the slave says ENOTTY */
                if (FDV(proc, fd).type != FD_PTY_M) return ERR(ENOTTY);
                dim = 4; break;
            case PTY_EXOS_QUALE:
                return (int32_t)((FDV(proc, fd).inode << 1) |
                                 (FDV(proc, fd).type == FD_PTY_M ? 1u : 0u));
        }
        if (dim && !(request == PTY_TCGETS || request == PTY_TIOCGWINSZ || request == PTY_TIOCGPTN
                     ? syscall_verify_scrivi((void *)arg, dim)
                     : syscall_verify_ptr((void *)arg, dim))) return ERR(EFAULT);
        return pty_ioctl((int)FDV(proc, fd).inode, request, arg);
    }

    /* FIONREAD (0.373): the bytes a read would get now. inotify (Qt asks
     * it before every read), the pipes and unix pairs (QProcess). */
    if (request == 0x541Bu &&
        (FDV(proc, fd).type == FD_INOTIFY || FDV(proc, fd).type == FD_PIPE_R ||
         FDV(proc, fd).type == FD_UNIX)) {
        uint32_t quanti = 0;

        if (!syscall_verify_scrivi((void *)arg, sizeof(int32_t))) return ERR(EFAULT);
        if (FDV(proc, fd).type == FD_INOTIFY) quanti = inotify_byte((int)FDV(proc, fd).inode);
        else {
            interrupts_disable();
            pipe_stato_locked((int)FDV(proc, fd).inode, &quanti, NULL, NULL, NULL);
            interrupts_enable();
        }
        *(int32_t *)arg = (int32_t)quanti;
        return 0;
    }

    /* I tre descrittori standard sono tutti la console: non c'è ancora
     * un concetto di terminale distinto dal TTY del kernel. */
    is_tty = (FDV(proc, fd).type == FD_STDIN  || FDV(proc, fd).type == FD_TTY ||
              FDV(proc, fd).type == FD_STDOUT ||
              FDV(proc, fd).type == FD_STDERR);

    if (!is_tty) {
        klog(LOG_DEBUG, "SYSCALL ioctl(fd=%d, req=0x%x): non e' un terminale", fd, request);
        return ERR(ENOTTY);
    }

    {
        int32_t ses = sessione_ioctl(proc, TTY_CONSOLE(proc->console), 0, request, arg);

        if (ses != 1) return ses;           /* L11 */
    }

    /* TIOCGWINSZ di Linux, tenuta perché qualcuno potrebbe già usarla.
     * La forma nativa è TTY_IOCTL_GETSIZE qui sotto. */
    /* ! THE CONSOLE'S TERMIOS (kernel 0.279): kept by the TTY, applied by
     * kbd.drv (the line discipline) and the VGA (ONLCR). See tty.c. */
    switch (request) {
        case PTY_TCGETS:
            if (!syscall_verify_scrivi((void *)arg, sizeof(PtyTermios))) return ERR(EFAULT);
            tty_termios_leggi(proc->console, (PtyTermios *)arg);
            return 0;
        case PTY_TCSETS: case PTY_TCSETSW: case PTY_TCSETSF:
            if (!syscall_verify_ptr((void *)arg, sizeof(PtyTermios))) return ERR(EFAULT);
            tty_termios_scrivi(proc->console, (const PtyTermios *)arg);
            return 0;
        case PTY_TCFLSH:
            return 0;       /* the keys wait in kbd.drv; nothing held here */
        case PTY_TIOCSWINSZ:
            return 0;       /* the console's size is the screen's */
        default:
            break;
    }

    /* =====================================================================
     * THE LINUX CONSOLE'S KD* AND VT* (0.389, voce 173: FreeBASIC's
     * MULTIKEY, and anything that drives a VT as on Linux). The numbers
     * and structures are Linux's (<linux/kd.h>, <linux/vt.h>). The
     * keyboard mode and KDGKBENT go through kbd.drv (tty.c).
     * ===================================================================== */
    switch (request) {
        case 0x4B44:                                    /* KDGKBMODE */
            if (!syscall_verify_scrivi((void *)arg, sizeof(int32_t))) return ERR(EFAULT);
            *(int32_t *)arg = (int32_t)tty_kbmodo(proc->console);
            return 0;
        case 0x4B45: {                                  /* KDSKBMODE */
            int r = tty_kbmodo_metti(proc->console, (uint32_t)arg);
            return r < 0 ? r : 0;
        }
        case 0x4B46: {                                  /* KDGKBENT */
            uint8_t *e = (uint8_t *)arg;                /* kb_table, kb_index, kb_value */
            uint32_t v, l;
            int      r;

            if (!syscall_verify_scrivi(e, 4)) return ERR(EFAULT);
            r = tty_kbd_voce(e[0], e[1], &v, &l);
            if (r < 0) return ERR(EINVAL);
            *(uint16_t *)(e + 2) = (uint16_t)v;
            return 0;
        }
        case 0x4B31:                                    /* KDGETLED */
        case 0x4B64: {                                  /* KDGKBLED: the flags follow the lights */
            uint32_t l;

            if (!syscall_verify_scrivi((void *)arg, 1)) return ERR(EFAULT);
            if (tty_kbd_voce(0, 0, NULL, &l) < 0) return ERR(EINVAL);
            *(uint8_t *)arg = (uint8_t)(request == 0x4B64 ? (l | (l << 4)) : l);
            return 0;
        }
        case 0x4B33:                                    /* KDGKBTYPE: KB_101 */
            if (!syscall_verify_scrivi((void *)arg, 1)) return ERR(EFAULT);
            *(uint8_t *)arg = 0x02;
            return 0;
        case 0x4B3A: {                                  /* KDSETMODE */
            int r = tty_kdmodo_metti(proc->console, (uint32_t)arg);
            return r < 0 ? r : 0;
        }
        case 0x4B3B:                                    /* KDGETMODE */
            if (!syscall_verify_scrivi((void *)arg, sizeof(int32_t))) return ERR(EFAULT);
            *(int32_t *)arg = (int32_t)tty_kdmodo(proc->console);
            return 0;
        case 0x5603: {                                  /* VT_GETSTATE */
            uint16_t *st = (uint16_t *)arg;             /* v_active, v_signal, v_state */
            uint32_t  i;

            if (!syscall_verify_scrivi(st, 3 * sizeof(uint16_t))) return ERR(EFAULT);
            st[0] = (uint16_t)(vga_visible_console() + 1u);
            st[1] = 0;
            st[2] = 0;
            for (i = 0; i < VGA_N_CONSOLE && i < 15u; i++) st[2] |= (uint16_t)(1u << (i + 1u));
            return 0;
        }
        case 0x5606:                                    /* VT_ACTIVATE */
            if (arg == 0 || arg > VGA_N_CONSOLE) return ERR(ENXIO);
            if (vga_switch_console((uint32_t)arg - 1u) != 0) return ERR(ENXIO);
            return 0;
        case 0x5607:                                    /* VT_WAITACTIVE */
            if (arg == 0 || arg > VGA_N_CONSOLE) return ERR(ENXIO);
            while (vga_visible_console() != (uint32_t)arg - 1u) {
                sched_sleep(10);
                if (proc_da_interrompere()) return ERR(EINTR);
            }
            return 0;
        default:
            break;
    }

    /* ! THE REAL SIZE, NOT 80x25 (25 October 2026): the fixed numbers were
     * right in text mode only, and wrong on the CQ60's 170x48 console. It
     * is the same answer as TTY_IOCTL_GETSIZE below, which asks the VGA;
     * the two structures have the same four fields in the same order. */
    if (request == 0x5413) {
        if (!syscall_verify_scrivi((void *)arg, sizeof(TtyWinSize))) return ERR(EFAULT);
        return drv_ioctl(TTY_IOCTL_GETSIZE, (void *)arg) == 0 ? 0 : ERR(EINVAL);
    }

    /* =====================================================================
     * Comandi nativi del TTY (drivers/tty/tty.h), finora irraggiungibili.
     *
     * drv_ioctl li implementava già tutti e cinque, ma questa syscall
     * rispondeva ENOSYS a chiunque: il driver aveva le funzioni e nessuna
     * porta d'ingresso. La porta serve a /bin/gfedit, che deve poter
     * spegnere lo specchio seriale prima di mettersi a ridisegnare
     * schermate intere (vedi TTY_IOCTL_SETRAW in tty.c).
     *
     * L'unico comando che riceve un PUNTATORE è GETSIZE; gli altri
     * portano un valore. Verificare l'argomento come puntatore anche per
     * quelli rifiuterebbe un legittimo SETCOLOR con un attributo che per
     * caso non è un indirizzo valido.
     * ===================================================================== */
    switch (request) {
        case TTY_IOCTL_GETSIZE:
            if (!syscall_verify_scrivi((void *)arg, sizeof(TtyWinSize)))
                return ERR(EFAULT);
            return drv_ioctl((int)request, (void *)arg) == 0 ? 0 : ERR(EINVAL);

        /* Questi due riguardano UNA console precisa — quella del
         * chiamante — e vengono risolti qui invece che in drv_ioctl:
         * quella riceve solo (comando, argomento) e non ha modo di
         * sapere per conto di chi sta lavorando. Passarle il numero
         * attraverso una variabile condivisa sarebbe una corsa, perché
         * fra l'impostarla e la chiamata il timer può dare la CPU a un
         * processo di un'altra console. */
        case TTY_IOCTL_CLEAR:
            vga_clear_su(proc->console);
            return 0;

        case TTY_IOCTL_SETCOLOR:
            vga_setcolor_su(proc->console, (uint8_t)(arg & 0xF),
                            (uint8_t)((arg >> 4) & 0xF));
            return 0;

        case TTY_IOCTL_SETRAW:
        case TTY_IOCTL_SETCOOKED:
            return drv_ioctl((int)request, (void *)arg) == 0 ? 0 : ERR(EINVAL);

        default:
            break;
    }

    klog(LOG_DEBUG, "SYSCALL ioctl(fd=%d, req=0x%x, arg=0x%x) non implementato",
         fd, request, arg);
    return ERR(ENOSYS);
}

/* =============================================================================
 * SYS_CONSOLE_SWITCH (229) -- Porta in primo piano una console
 *
 * ebx = numero della console
 *
 * Non serve nessun permesso: la commutazione è un gesto dell'UTENTE, e
 * l'unico programma che la esegue è il driver tastiera quando riconosce
 * Alt+Fn. Il processo che chiama non cambia console — cambia solo cosa
 * si vede.
 * ============================================================================= */
int32_t sys_console_switch(InterruptFrame *frame)
{
    uint32_t n = FR_A1(frame);

    if (vga_switch_console(n) != 0) return ERR(EINVAL);
    return 0;
}

/* =============================================================================
 * SYS_CONSOLE_PRONTO (170) -- kbd.drv: on console ebx a read finds ecx bytes
 *
 * ! WITHOUT IT poll() ON THE CONSOLE NEVER SAID «READY» (until 0.279): it
 * looked at the TTY's own ring, which stays empty while kbd.drv serves the
 * keyboard. Only root tells: it is the keyboard driver's word.
 * ============================================================================= */
int32_t sys_console_pronto(InterruptFrame *frame)
{
    Process *proc = proc_get_current();

    if (proc->uid != 0) return ERR(EPERM);
    tty_console_dati(FR_A1(frame), FR_A2(frame));
    return 0;
}

/* =============================================================================
 * SYS_CONSOLE_WRITE (230) -- Scrive su una console specifica
 *
 * ebx = numero della console
 * ecx = buf*
 * edx = lunghezza
 *
 * Esiste per il driver tastiera, che deve ecoare i tasti sulla console
 * di chi sta digitando — non sulla propria, che è la 0. Un normale
 * write(1, ...) non basterebbe: finisce sempre sulla console del
 * processo che scrive.
 * ============================================================================= */
int32_t sys_console_write(InterruptFrame *frame)
{
    uint32_t    n     = FR_A1(frame);
    const char *buf   = (const char *)FR_A2(frame);
    uint32_t    count = FR_A3(frame);
    uint32_t    i;

    if (n >= VGA_N_CONSOLE)                  return ERR(EINVAL);
    if (count == 0)                          return 0;
    if (!syscall_verify_ptr((void *)buf, count)) return ERR(EFAULT);

    for (i = 0; i < count; i++) vga_putchar_su(n, buf[i]);
    return (int32_t)count;
}

/* =============================================================================
 * SYS_CONSOLE_INFO (231) -- Quante console, la mia, quella visibile
 *
 * ebx = ConsoleInfo*
 * ============================================================================= */
int32_t sys_console_info(InterruptFrame *frame)
{
    ConsoleInfo *out  = (ConsoleInfo *)FR_A1(frame);
    Process     *proc = proc_get_current();

    if (!syscall_verify_scrivi(out, sizeof(ConsoleInfo))) return ERR(EFAULT);

    out->totale   = VGA_N_CONSOLE;
    out->mia      = proc->console;
    out->visibile = vga_visible_console();
    {   /* a pid as ever: a group is named by its leader's (L11) */
        int32_t fg = sched_console_fg(proc->console);

        out->fg = (uint32_t)(fg < 0 ? -fg : fg);
    }
    return 0;
}

/* =============================================================================
 * SYS_EXEC (11) -- Esegue un programma ELF
 *
 * ebx = path*  (percorso del file ELF in /bin o /dev)
 * ecx = argv** (array argomenti, NULL-terminated)
 * edx = envp** (array environment, NULL-terminated)
 *
 * Sostituisce il processo corrente con il nuovo programma.
 * (Fase 4: ELF loader -- per ora placeholder funzionale)
 * ============================================================================= */
/* The argv/envp copy and the stack frame of sys_spawn, below: SpawnBuf,
 * spawn_arena_dup, spawn_write_user and the limits are defined there. */
static int32_t exec_con_argv(const char *kpath, char **uargv, char **uenvp);

int32_t sys_exec(InterruptFrame *frame)
{
    const char  *path = (const char *)FR_A1(frame);
    char         kpath[PERCORSO_MAX];

    /* the path is the caller's and goes away with its directory: copied, and
     * made absolute (`exec prog` in /bin is /bin/prog) */
    {
        int32_t e_ = risolvi_utente(path, kpath, sizeof(kpath));

        if (e_ != 0) return e_;
    }

    return exec_con_argv(kpath, (char **)FR_A2(frame), (char **)FR_A3(frame));
}

/* =============================================================================
 * SYS_SPAWN (2) -- Crea un processo figlio autonomo che esegue un programma
 *
 * ebx = path*   (percorso ELF, stringa in user space)
 * ecx = argc    (numero argomenti, incluso argv[0])
 * edx = argv*   (char** in user space, NULL-terminato; NULL = usa solo path)
 * esi = SpawnExtra* (ambiente e redirezioni; ignorato se la magia non
 *                    combacia — vedi kernel/include/syscall.h per il perche')
 *
 * Stack utente iniziale del figlio (visto da _start in lib/start.S):
 *   [esp+0]  = 0        (fake return address -- _start non ritorna)
 *   [esp+4]  = argc
 *   [esp+8]  = argv_ptr (char** verso array subito sopra, stessa pagina stack)
 *   [argc+1 puntatori argv[], NULL-terminati]
 *   [stringhe argv null-terminated, empilate dal top dello stack verso il basso]
 *
 * Scrittura sullo stack del figlio senza switch di CR3:
 *   paging_get_physical(child->pd, virt) restituisce l'indirizzo fisico
 *   corrispondente all'indirizzo virtuale virt nella PD del figlio.
 *   Poiche' il kernel usa identity mapping (fisico == virtuale per la memoria
 *   del kernel e per i frame utente prima che vengano rimappati), possiamo
 *   scrivere a quell'indirizzo fisico direttamente, senza mai cambiare CR3.
 *   Questo e' sicuro, non richiede cli, e funziona correttamente attraverso
 *   i confini di pagina.
 *
 * Ritorna: PID del figlio (>0), errno negativo in caso di errore
 * ============================================================================= */
/* ! ERA 16, ED E' COSTATO DUE GIORNI. Il driver di GCC lancia cc1 con
 * DICIASSETTE argomenti — li si conta da `gcc -v`:
 *
 *   cc1 -quiet -v inc.c -fno-pic -fno-asynchronous-unwind-tables -quiet
 *       -dumpbase inc.c -dumpbase-ext .c -mtune=i386 -march=i486 -O2
 *       -version -o /tmp/ccXXXXXX.s
 *
 * A sedici il taglio cadeva ESATTAMENTE fra `-o` e il nome del file, e cc1
 * rispondeva «missing filename after '-o'» — un messaggio che manda a
 * cercare il difetto nella generazione dei nomi temporanei, dove non c'era.
 * Sessantaquattro tiene una riga di link di collect2, che e' la piu' lunga
 * che si veda in una compilazione, e resta lontana dai 4096 di Linux perche'
 * allora ogni argomento costava un buffer intero. (Non e' piu' vero: le
 * stringhe stanno impacchettate nell'arena, vedi SpawnBuf.)
 *
 * ! E SOPRATTUTTO: adesso il troncamento NON esiste piu'. Chi supera il
 * tetto riceve E2BIG e un klog che dice quanti ne ha passati. Un comando
 * accorciato di nascosto e' il difetto peggiore che questa syscall possa
 * produrre, perche' l'errore lo dichiara il PROGRAMMA LANCIATO, parlando
 * dei propri argomenti, e nessuno pensa piu' al kernel. */
/* ! E POI SESSANTAQUATTRO NON SONO BASTATI, per la stessa ragione di
 * prima vista da piu' lontano: il tetto era tarato sulla riga di comando
 * piu' lunga che si fosse MAI VISTA, non su quella che un costruttore puo'
 * produrre. Da quando dentro EX-OS gira `make`, la riga la scrive un
 * makefile, e quella di FreeBASIC ne produce due che passano i duecento
 * argomenti:
 *
 *     ar rcs libfb.a <~200 oggetti>          la libreria della runtime
 *     fbc -x fbc <145 oggetti>               il link del compilatore
 *
 * Cinquecentododici e' scelto per stare largo su entrambe senza che il
 * costo si senta: gli array che lo dimensionano stanno sullo heap insieme
 * all'arena (vedi SpawnBuf), quindi alzarlo costa memoria solo durante la
 * spawn, e solo quanto la riga di comando usa davvero. */
/* ! 0.347 (voce 35): NO CEILING AT ALL. MAX_SPAWN_ARGS (512), MAX_SPAWN_ENV
 * (32: the variables after the 32nd were DROPPED without a word, and a make
 * or a mach has more than that) and the 32 KB arena are gone: spawn and exec
 * first measure what the caller passes, then allocate exactly that (see
 * SpawnBuf). The ceiling is the kernel heap and the child's stack. */

/* =============================================================================
 * Quanto puo' essere lungo UN argomento.
 *
 * ! ERA PERCORSO_MAX (320), E LA MOTIVAZIONE ERA «un argomento e' quasi
 * sempre un percorso». «Quasi» era la parola sbagliata, e l'ha trovata la
 * costruzione della runtime di FreeBASIC — dopo 427 file compilati, cioe' nel
 * punto piu' tardo e piu' caro:
 *
 *     CPPAS src/rtlib/obj/exos-x86/cpudetect.o
 *     [ERROR] SYSCALL spawn('/bin/sh'): argomento 2 illeggibile o piu'
 *             lungo di 319 byte
 *     make: fork: argomento non valido
 *
 * L'argomento 2 di `/bin/sh -c <riga>` non e' un percorso: e' UNA RIGA DI
 * COMANDO INTERA, e make ne passa una ogni volta che la ricetta contiene un
 * metacarattere. Le ricette di FreeBASIC cominciano tutte con
 * `@echo "CC $@";` — c'e' un punto e virgola, quindi passano tutte dalla
 * shell — e la riga completa gira intorno ai trecento byte.
 *
 * ! E' PER QUESTO CHE 426 FILE SU 427 SONO PASSATI. Stavamo appena sotto il
 * tetto per tutta la costruzione; la riga di `cpudetect.s` ha in piu' il
 * `-x assembler-with-cpp` — ventidue caratteri — e ha traboccato. Un limite
 * che si supera in funzione della LUNGHEZZA DEL NOME di un file e' un limite
 * che si scopre a caso, mesi dopo, su un file che non c'entra niente.
 *
 * Adesso il tetto e' l'arena: un singolo argomento non puo' comunque
 * superare lo spazio che li tiene tutti, quindi legarlo a un secondo numero
 * piu' piccolo aggiungeva un modo di fallire e nessuna protezione.
 * ============================================================================= */
/* Le stringhe di argv e dell'ambiente stanno in un'ARENA sullo heap, non
 * sullo stack del kernel.
 *
 * ! E' il tetto che conta davvero, ed e' sui BYTE TOTALI, non sul numero
 * di argomenti: sessantaquattro buffer da MAX_ARG_LEN l'uno sarebbero venti
 * kilobyte di stack a ogni spawn, per una riga di comando che quasi sempre
 * ne occupa trecento. Impacchettate, quattro kilobyte tengono la riga di
 * link piu' lunga che collect2 sappia produrre.
 *
 * ! ERA META' DELLO STACK INIZIALE DEL FIGLIO, e il legame era giusto per
 * la ragione sbagliata. Queste stringhe finiscono sullo stack UTENTE del
 * figlio, di cui elf_load impegnava USER_STACK_INIT byte e basta: legare
 * l'arena a quella costante garantiva che ci stessero, al prezzo di un
 * tetto di quattro kilobyte per la riga di comando di TUTTO il sistema.
 * Adesso il verso e' invertito — e' lo stack del figlio a essere impegnato
 * quanto la riga di comando chiede, vedi elf_load_argv — quindi l'arena
 * puo' essere dimensionata su cio' che serve davvero.
 *
 * Trentadue kilobyte: la `ar rcs libfb.a <200 oggetti>` di FreeBASIC sono
 * circa dieci kilobyte di soli percorsi, e il triplo lascia margine
 * all'ambiente, che divide l'arena con argv.
 *
 * ! E NON E' PIU' `static`: l'ambiente lo era, e due processi che facevano
 * spawn insieme si sovrascrivevano le variabili a vicenda — elf_load legge
 * dal disco, quindi fra il riempimento del buffer e il suo uso il processo
 * si blocca di sicuro. Non si e' mai visto perche' finora a lanciare
 * programmi era quasi sempre la sola shell. */

/* =============================================================================
 * Tutto cio' che una spawn tiene da parte, in UNA allocazione sola.
 *
 * ! GLI ARRAY DI PUNTATORI STANNO QUI E NON SULLO STACK DEL KERNEL. A
 * sessantaquattro argomenti erano mezzo kilobyte e nessuno ci badava; a
 * cinquecentododici sono quattro kilobyte l'uno, e sys_spawn ne usa due —
 * i puntatori in kernel space e gli indirizzi utente corrispondenti. Otto
 * kilobyte di stack kernel in una funzione che poi chiama elf_load, che
 * legge dal disco, che passa dal VFS: e' il punto del sistema in cui la
 * catena di chiamate e' piu' profonda.
 *
 * ! E STANNO IN UNA STRUTTURA SOLA per non moltiplicare le uscite. Questa
 * funzione ha nove cammini d'errore, ognuno con la sua kfree: con tre
 * allocazioni separate sarebbero ventisette righe da tenere allineate, e
 * la prima che si dimentica e' una perdita di memoria che si vede solo
 * dopo qualche migliaio di comandi. Con una sola, `kfree(sb)` e' sempre
 * giusta. */
/* ! 0.347: still ONE allocation, sized on what was measured: the header,
 * then the four arrays and the arena carved from the same block. */
typedef struct {
    char     **kargv;       /* [argc + 1] */
    char     **kenvp;       /* [envc + 1] */
    uintptr_t *arg_ptrs;    /* [argc + 1], as wide as a pointer of the child */
    uintptr_t *env_ptrs;    /* [envc + 1] */
    char      *arena;
    uint32_t   arena_dim;
} SpawnBuf;

/* NULL when the heap has no room, or the sizes overflow */
static SpawnBuf *spawn_buf_nuovo(uint32_t argc, uint32_t envc, uint32_t byte)
{
    uint64_t  dim = sizeof(SpawnBuf)
                  + ((uint64_t)argc + 1 + envc + 1) * (sizeof(char *) + sizeof(uintptr_t))
                  + byte;
    uint8_t  *m;
    SpawnBuf *sb;

    if (dim > 0x40000000u) return NULL;
    m = (uint8_t *)kmalloc((size_t)dim);
    if (m == NULL) return NULL;
    sb = (SpawnBuf *)m;
    m += sizeof(SpawnBuf);
    sb->kargv     = (char **)m;      m += (argc + 1) * sizeof(char *);
    sb->kenvp     = (char **)m;      m += (envc + 1) * sizeof(char *);
    sb->arg_ptrs  = (uintptr_t *)m;  m += (argc + 1) * sizeof(uintptr_t);
    sb->env_ptrs  = (uintptr_t *)m;  m += (envc + 1) * sizeof(uintptr_t);
    sb->arena     = (char *)m;
    sb->arena_dim = byte;
    return sb;
}

/* a string's length with its NUL; 0 = the byte count would pass 1 GB */
static uint32_t spawn_lungo(const char *s, uint32_t gia)
{
    uint32_t len = 0;

    while (s[len]) len++;
    if (len + 1u > 0x3FFFFFFFu - gia) return 0;
    return len + 1u;
}

/* argv[i] or envp[i] of the program: how many bytes with its NUL in *l.
 * 1 = the NULL at the end, 0 = measured, <0 = the error. */
static int32_t spawn_misura(char **posto, uint32_t gia, uint32_t *l)
{
    const char *u;
    int         n;

    if (copia_da_utente(&u, posto, sizeof(u)) != 0) return ERR(EFAULT);
    if (u == NULL) return 1;
    n = stringa_da_utente(NULL, u, 0x3FFFFFFFu - gia);
    if (n == -ENAMETOOLONG) return ERR(E2BIG);
    if (n < 0) return ERR(EFAULT);
    *l = (uint32_t)n + 1u;
    return 0;
}

/* The copy of what spawn_misura measured. ! The pointer is read again and may
 * be another one by now: until 0.400 a thread put a kernel address there
 * after the check, and the child got the kernel's own shit as an argument.
 * Whatever it is now, it goes through the checks again. NULL = no. */
static char *spawn_arena_utente(SpawnBuf *sb, uint32_t *uso, char **posto)
{
    const char *u;
    char       *dst = sb->arena + *uso;
    int         n;

    if (copia_da_utente(&u, posto, sizeof(u)) != 0 || u == NULL) return NULL;
    n = stringa_da_utente(dst, u, sb->arena_dim - *uso);
    if (n < 0) return NULL;
    *uso += (uint32_t)n + 1u;
    return dst;
}

/* Copia `s` nell'arena e ne ritorna il puntatore, o NULL se non ci sta piu'
 * (the string grew between the measure and the copy: another thread). */
static char *spawn_arena_dup(SpawnBuf *sb, uint32_t *uso, const char *s)
{
    uint32_t len = 0, k;
    char    *dst;

    while (s[len]) len++;
    if (*uso + len + 1 > sb->arena_dim) return NULL;

    dst = sb->arena + *uso;
    for (k = 0; k <= len; k++) dst[k] = s[k];
    *uso += len + 1;
    return dst;
}

/* Scrive `len` byte da `src` all'indirizzo virtuale `user_virt` nella PD `pd`,
 * usando l'indirizzo fisico (identity-mapped) per ogni pagina — nessun switch CR3.
 * Ritorna 0 se ok, -1 se una pagina non e' mappata. */
static int spawn_write_user(PDE *pd, uint32_t user_virt,
                             const void *src, uint32_t len)
{
    const uint8_t *s = (const uint8_t *)src;
    while (len > 0) {
        paddr_t  phys = paging_get_physical(pd, user_virt);
        if (!phys) return -1;
        uint32_t off   = user_virt & 0xFFF;
        uint32_t avail = PAGE_SIZE - off;
        uint32_t chunk = (len < avail) ? len : avail;
        /* La pagina di destinazione appartiene al FIGLIO, che non e' il
         * processo in esecuzione: si raggiunge dalla finestra, non dal suo
         * indirizzo fisico. Una pagina per volta, cosi' la finestra resta
         * aperta il tempo di una copia dentro un solo confine di pagina. */
        uint8_t *dst = (uint8_t *)paging_finestra_apri(phys);
        uint32_t k;
        for (k = 0; k < chunk; k++) dst[k] = s[k];
        paging_finestra_chiudi();
        s        += chunk;
        user_virt += chunk;
        len      -= chunk;
    }
    return 0;
}

/* =============================================================================
 * exec_con_argv — SYS_EXEC with its arguments (23 October 2026)
 *
 * ! UNTIL TODAY exec IGNORED argv AND envp: the new program started with
 * argc = 0 and whatever the stack held. Nobody had noticed because nothing
 * used exec - the shell spawns. `system -unload` re-executes itself from the
 * base system (/rdboot/bin/system) to let go of the disk, and came back up
 * printing its usage: no arguments.
 *
 * Same steps as sys_spawn: copy argv and envp into kernel space BEFORE the
 * old page directory goes (they live in it), load the program asking for
 * the stack they need, then write strings, the two arrays and the C frame
 * on the new stack. envp NULL = no environment (libc's execv passes
 * `environ`).
 * ============================================================================= */
static int32_t exec_con_argv(const char *kpath, char **uargv, char **uenvp)
{
    Process      *proc = proc_get_current();
    ElfLoadResult res;
    SpawnBuf     *sb;
    uint32_t      argc = 0, envc = 0, uso = 0, i, usp, argv_u, envv_u, serve;
    uint32_t      byte = 0, l, n_env = 0;
    const char   *bn = kpath, *q;
    PDE          *new_pd, *old_pd;
    int           rc_elf;

    /* the measure (0.347): argv strict (EFAULT), the environment tolerant
     * (it ends at the first unreadable entry), as before */
    if (uargv != NULL) {
        for (;;) {
            int32_t e = spawn_misura(&uargv[argc], byte, &l);

            if (e < 0) return e;
            if (e == 1) break;
            byte += l;
            argc++;
        }
    }
    for (q = kpath; *q; q++) if (*q == '/') bn = q + 1;
    if (argc == 0) {
        if ((l = spawn_lungo(bn, byte)) == 0) return ERR(E2BIG);
        byte += l;
    }
    if (uenvp != NULL) {
        for (;;) {
            int32_t e = spawn_misura(&uenvp[n_env], byte, &l);

            if (e == ERR(E2BIG)) return e;
            if (e != 0) break;
            byte += l;
            n_env++;
        }
    }
    sb = spawn_buf_nuovo(argc ? argc : 1, n_env, byte);
    if (sb == NULL) return ERR(ENOMEM);

    for (i = 0; i < argc; i++) {
        sb->kargv[i] = spawn_arena_utente(sb, &uso, &uargv[i]);
        if (sb->kargv[i] == NULL) { kfree(sb); return ERR(E2BIG); }
    }
    if (argc == 0) {
        sb->kargv[0] = spawn_arena_dup(sb, &uso, bn);
        if (sb->kargv[0] == NULL) { kfree(sb); return ERR(E2BIG); }
        argc = 1;
    }
    sb->kargv[argc] = NULL;
    for (envc = 0; envc < n_env; envc++) {
        sb->kenvp[envc] = spawn_arena_utente(sb, &uso, &uenvp[envc]);
        if (sb->kenvp[envc] == NULL) break;
    }
    sb->kenvp[envc] = NULL;

    klog(LOG_INFO, "SYSCALL exec('%s') PID=%u, %u argomenti", kpath, proc->pid, argc);

    new_pd = paging_create_directory();
    if (new_pd && spazio_registra(new_pd) != 0) { paging_destroy_directory(new_pd); new_pd = NULL; }
    if (!new_pd) { kfree(sb); return ERR(ENOMEM); }
    old_pd = proc->page_directory;
    proc->page_directory = new_pd;
    paging_switch(new_pd);

    /* the same count as sys_spawn's stack_serve */
    serve = uso + (argc + 1) * sizeof(uintptr_t) + (envc + 1) * sizeof(uintptr_t)
          + 4 * sizeof(uintptr_t) + 32;
    rc_elf = elf_load_argv(kpath, proc, &res, serve);
    if (rc_elf != 0) {
        proc->page_directory = old_pd;
        paging_switch(old_pd);
        spazio_uccidi(new_pd);      /* nobody else ever saw it: destroyed here */
        kfree(sb);
        klog(rc_elf == ERR(ENOENT) ? LOG_INFO : LOG_ERROR,
             "SYSCALL exec: ELF load fallito per '%s' (err=%d)", kpath, rc_elf);
        if (rc_elf == ERR(ENOENT)) return ERR(ENOENT);
        if (rc_elf == ERR(ENOTDIR)) return ERR(ENOTDIR);
        if (rc_elf == ERR(EACCES)) return ERR(EACCES);
        return ERR(ENOEXEC);
    }
    /* (0.382) the new program's name, as spawn gives it: until now a fork +
     * exec kept the parent's, so ps, /proc/self/exe and the TRACCIA lines
     * of `traccia soffice.bin` all said /bin/traccia */
    {
        uint32_t k;

        for (k = 0; k + 1 < PROCESS_NAME_LEN && kpath[k]; k++) proc->name[k] = kpath[k];
        proc->name[k] = '\0';
    }
    /* ! THE OTHER THREADS OF THE PROGRAM END, AND THE OLD SPACE STAYS UNTIL
     * THEY HAVE (0.321). exec replaces the whole program: its other threads
     * go (as on Linux), but one of them may be running on another processor
     * right now, on the old tables - destroying them here would leave it
     * running on freed pages. It finishes at its next entry into the kernel
     * (da_finire), and the last one out frees the space (proc_reap_zombie,
     * proc_spazio_vivi). Up to 0.320 an exec from a thread destroyed the
     * space under its brothers even with one processor. */
    if (old_pd != paging_get_kernel_directory()) {
        if (proc_spazio_vivi(old_pd, proc) > 0) {
            klog(LOG_INFO, "SYSCALL exec: PID %u, gli altri fili del gruppo %u finiscono",
                 proc->pid, proc->tgid);
            interrupts_disable();
            proc_gruppo_termina(proc->tgid, proc->pid);
            proc_gruppo_aspetta(proc->tgid);    /* voce 6: they end by themselves */
            interrupts_enable();
        }
        {   /* zombies of the group not reaped yet forget it; one being
             * reaped now holds it and the last to let go destroys it (0.391) */
            uintptr_t fl = read_eflags();
            int       muore;

            interrupts_disable();
            muore = proc_spazio_vivi(old_pd, proc) == 0;
            if (muore) proc_spazio_scorda(old_pd);
            if (fl & (1u << 9)) interrupts_enable();
            if (muore) spazio_uccidi(old_pd);
        }
    }
    proc->fb_va = 0; proc->fb_posti = 0; proc->fb_mappato = 0;  /* a new space (0.392) */
    shm_cleanup_process(proc);
    /* ! THE HARDWARE GOES WITH THE OLD PROGRAM (30 November 2026). A driver
     * that exec'd a plain program left it its ports - ioport_in answered
     * the new program, which is no driver - and its claims, so the card was
     * held by a program that cannot drive it and a new driver got EBUSY
     * (tools/prova_hw_proprieta.sh). The new image starts with nothing, as
     * at birth: no windows, no claims, no IRQ, the I/O bitmap closed on this
     * processor now (elf_load already put io_diretto to 0). The MMIO
     * windows went with the old space above. */
    /* ! BUT ioperm's PORTS STAY (0.389): Linux keeps them across execve
     * (ioperm(2)); a root program that opened them and exec'd another lost
     * them here (tools/prova_porte.sh). A driver's ports still go. */
    if (!proc->io_ioperm) proc->io_finestre_n = 0;
    hw_risorse_rilascia(proc->tgid ? proc->tgid : proc->pid);
    irq_unbind_process(proc->pid);
    {
        uintptr_t flag = read_eflags();

        interrupts_disable();
        ioport_mappa_per(proc);
        if (flag & 0x200u) interrupts_enable();
    }
    /* ! THE DESCRIPTORS GO NOW, THE OTHER THREADS GONE (0.349): what has
     * FD_CLOEXEC closes, as on every Unix (before, fork + exec handed the
     * new program the pipe that should have closed: syscall.h). And the
     * numbers of the libc's own descriptors (FD_SERVIZIO: sockets, epoll,
     * shm) are given back: their state was in the old program's libc, and
     * the new one would find them taken, meaning nothing. */
    {
        int fd;

        for (fd = 0; fd < FD_N(proc); fd++) {
            if (FDV(proc, fd).type == FD_UNUSED) continue;
            if (FDV(proc, fd).type != FD_SERVIZIO &&
                !(FDV(proc, fd).flags & O_CLOEXEC)) continue;
            fd_lascia(proc, fd);
            FDV(proc, fd).type        = FD_UNUSED;
            FDV(proc, fd).flags       = 0;
            FDV(proc, fd).offset      = 0;
            FDV(proc, fd).inode       = 0;
            FDV(proc, fd).inode2      = 0;
            FDV(proc, fd).driver_data = NULL;
            fd_rilasciato(proc, fd);
        }
    }

    proc->ipc_filtro = 0;   /* the new program says for itself who may write (0.359) */

#define PAROLA  sizeof(uintptr_t)
    usp = res.user_stack_top;
    for (i = 0; i < envc; i++) {
        uint32_t len = 0;

        while (sb->kenvp[i][len]) len++;
        usp -= ++len;
        spawn_write_user(new_pd, usp, sb->kenvp[i], len);
        sb->env_ptrs[i] = usp;
    }
    sb->env_ptrs[envc] = 0;
    for (i = 0; i < argc; i++) {
        uint32_t len = 0;

        while (sb->kargv[i][len]) len++;
        usp -= ++len;
        spawn_write_user(new_pd, usp, sb->kargv[i], len);
        sb->arg_ptrs[i] = usp;
    }
    sb->arg_ptrs[argc] = 0;
    usp &= ~(uint32_t)(PAROLA - 1);
    usp -= (argc + 1) * PAROLA;
    argv_u = usp;
    for (i = 0; i <= argc; i++) spawn_write_user(new_pd, usp + i * PAROLA, &sb->arg_ptrs[i], PAROLA);
    usp &= ~(uint32_t)(PAROLA - 1);
    usp -= (envc + 1) * PAROLA;
    envv_u = usp;
    for (i = 0; i <= envc; i++) spawn_write_user(new_pd, usp + i * PAROLA, &sb->env_ptrs[i], PAROLA);
#if defined(__x86_64__)
    usp &= ~15u;
    usp -= 4 * PAROLA;
    { uintptr_t t[4];
      t[0] = res.aux; t[1] = argc; t[2] = argv_u; t[3] = envv_u;   /* aux: 0.350 */
      spawn_write_user(new_pd, usp, t, sizeof(t)); }
#else
    usp -= 16;
    { uint32_t z = res.aux;              /* the interpreter's auxv (0.350), or 0 */
      spawn_write_user(new_pd, usp + 0,  &z,      4);
      spawn_write_user(new_pd, usp + 4,  &argc,   4);
      spawn_write_user(new_pd, usp + 8,  &argv_u, 4);
      spawn_write_user(new_pd, usp + 12, &envv_u, 4); }
#endif
#undef PAROLA
    kfree(sb);
    /* (0.388) the old program's handlers and timers do not survive it */
    segnali_dopo_exec(proc);
    if (proc_spazio_capo(proc)) proc_spazio_capo(proc)->exec_fatta = 1;     /* L11 */
    seccomp_dopo_exec(proc);            /* D42: the filters stay, a TRAP's registers not */
    proc->suid = proc->uid;             /* POSIX exec: saved = effective (0.397) */
    proc->sgid = proc->gid;

    klog(LOG_INFO, "SYSCALL exec: salto a entry=0x%08x stack=0x%08x", res.entry_point, usp);
    /* ! THE NEW THREAD POINTER INTO THE PROCESSOR NOW (0.361). The scheduler
     * loads tls_tp at a context switch only, and this CPU still had the one
     * of the thread that called exec: in a child forked from a thread, the
     * first %fs:0 / %gs:0 of the new program read the old program's TLS,
     * gone with its address space - Firefox's file dialog died at birth. */
    interrupts_disable();
    gdt_set_tls_base(proc->tls_tp);
    sched_enter_usermode(res.entry_point, usp);
    return 0;
}

int32_t sys_spawn(InterruptFrame *frame)
{
    const char  *path   = (const char *)FR_A1(frame);
    uint32_t     argc   = FR_A2(frame);
    char       **uargv  = (char **)FR_A3(frame);
    Process     *parent = proc_get_current();
    ElfLoadResult res;
    char kpath[PERCORSO_MAX];

    /* ! 255 bytes until 0.400: a longer path was cut, and another one ran */
    {
        int32_t e_ = risolvi_utente(path, kpath, sizeof(kpath));

        if (e_ != 0) return e_;
    }

    /* --- argv: measured here, copied below with the environment ---------
     * ! 0.347: one allocation sized on both, so the environment (read from
     * the extra block, further down) must be measured first. */
    SpawnBuf *sb        = NULL;
    uint32_t  arena_uso = 0, byte = 0, l;
    char    **kargv;
    uint32_t i, real_argc = 0;
    const char *bn = kpath;

    if (uargv && argc > 0) {
        for (i = 0; i < argc; i++) {
            int32_t e;

            if (!syscall_verify_ptr(&uargv[i], sizeof(char*))) break;
            e = spawn_misura(&uargv[i], byte, &l);

            /* Un argomento illeggibile FERMA lo spawn. Prima si usciva dal
             * ciclo e il programma partiva con gli argomenti raccolti fin
             * li': `cp lungo dest` diventava `cp`, che stampa il proprio uso
             * — e l'utente conclude che il file non esiste. Un errore
             * esplicito dice cosa e' successo. */
            if (e == 1 || e == ERR(EFAULT)) {
                klog(LOG_ERROR, "SYSCALL spawn('%s'): argomento %u illeggibile",
                     kpath, i);
                return ERR(EINVAL);
            }
            if (e != 0) {
                klog(LOG_ERROR, "SYSCALL spawn('%s'): riga di comando oltre 1 GB "
                                "all'argomento %u", kpath, i);
                return ERR(E2BIG);
            }
            byte += l;
            real_argc++;
        }
    }
    for (const char *p = kpath; *p; p++) if (*p == '/') bn = p+1;
    if (real_argc == 0) {
        if ((l = spawn_lungo(bn, byte)) == 0) return ERR(E2BIG);
        byte += l;
    }

    /* --- Blocco EXTRA: ambiente e redirezioni ------------------------------
     *
     * Si legge ESI solo se e' un puntatore valido E la magia combacia. Un
     * programma compilato per la forma a tre argomenti ci lascia
     * spazzatura, e trattarla come una struttura significherebbe aprirgli
     * file a caso. Vedi il commento in syscall.h. */
    SpawnExtra *uex = (SpawnExtra *)FR_A4(frame);
    SpawnExtra  kex;
    int         ha_extra = 0;

    /* ! SI LEGGE LA MAGIA PRIMA DI SAPERE QUANTO E' GRANDE IL BLOCCO, e per
     * leggerla bastano quattro byte. Verificarne 604 per un blocco che ne ha
     * 596 vuol dire rifiutare un chiamante legittimo la cui struttura sta a
     * ridosso della fine di una pagina: un difetto che si vede una volta ogni
     * mille, sul programma sbagliato. */
    if (uex != NULL && syscall_verify_ptr(uex, sizeof(uint32_t))) {
        uint32_t magia  = 0;
        uint32_t quanti = 0;      /* byte che quella forma dichiara */
        uint32_t noti   = 0;      /* bit di `flag` che quella forma conosceva */

        if (copia_da_utente(&magia, uex, sizeof(magia)) != 0) magia = 0;

        /* ! OGNI FORMA MAI PUBBLICATA SI CONTINUA A CAPIRE. Il perche' sta in
         * lib/include/spawn_abi.h: un blocco ignorato e' un programma senza
         * redirezioni e senza ambiente, in silenzio, e i binari del CD degli
         * strumenti sono compilati contro la libc del giorno in cui sono stati
         * fatti. Il 24 agosto 2026 questo elenco aveva una riga sola, e il
         * `gcc` che gira dentro EX-OS ha smesso di redirigere l'uscita di cc1
         * su un file: la scriveva a video. */
        if (magia == SPAWN_EXTRA_MAGIA) {
            quanti = sizeof(SpawnExtra);
            noti   = SPAWN_F_CONSOLE | SPAWN_F_UTENTE | SPAWN_F_SOTTOFONDO |
                     SPAWN_F_GRUPPO | SPAWN_F_GRUPPO_STESSO;
        } else if (magia == SPAWN_EXTRA_MAGIA_V1) {
            quanti = SPAWN_EXTRA_V1_BYTE;
            noti   = SPAWN_F_V1;
        }

        if (quanti != 0 && copia_da_utente(&kex, uex, quanti) == 0) {
            uint32_t bi;
            uint8_t       *dst = (uint8_t *)&kex;

            /* Cio' che quella forma ha, e ZERO per tutto il resto: un campo
             * che non esisteva vale zero, che e' esattamente «non l'ho
             * chiesto». */
            for (bi = quanti; bi < sizeof(SpawnExtra); bi++) dst[bi] = 0;

            /* ! E I BIT CHE QUELLA FORMA NON CONOSCEVA SI SPENGONO. Un
             * programma vecchio non poteva chiedere SPAWN_F_UTENTE, e trovarlo
             * acceso significa spazzatura, non una richiesta: senza questa
             * riga farebbe nascere un figlio con l'identita' che capita. */
            kex.flag &= noti;

            if (kex.n_azioni > SPAWN_MAX_AZIONI) kex.n_azioni = SPAWN_MAX_AZIONI;
            ha_extra = 1;
        }
    }

    /* ! CHI CHIEDE UN FIGLIO DI UN ALTRO UTENTE DEV'ESSERE root, E SI CONTROLLA
     * QUI — prima che il figlio esista. La regola e' quella di setuid(), per la
     * stessa ragione: se un processo qualunque potesse scegliersi l'identita'
     * del figlio, i permessi si aggirerebbero con uno spawn, e il figlio
     * potrebbe fare cio' che il padre non puo'.
     *
     * ! E SI RIFIUTA, NON SI IGNORA. Partire lo stesso con l'identita'
     * ereditata vorrebbe dire che login, il giorno che un difetto lo lasciasse
     * girare da non-root, aprirebbe all'utente una shell CON I PRIVILEGI DI
     * QUELL'ALTRO — cioe' il guasto peggiore possibile, in silenzio. */
    if (ha_extra && (kex.flag & SPAWN_F_UTENTE) != 0 &&
        parent != NULL && parent->uid != 0) {
        klog(LOG_WARN, "SYSCALL spawn('%s'): il PID %u (uid %u) ha chiesto un "
                       "figlio uid %u: serve root", kpath, parent->pid,
             parent->uid, kex.uid);
        return ERR(EPERM);
    }

    /* Ambiente: stesse regole degli argomenti — copiato in kernel space
     * PRIMA di creare il figlio, cosi' un puntatore illeggibile ferma lo
     * spawn invece di lasciare il processo a meta'. Divide l'arena con
     * argv: e' la riga di comando INTERA a dover stare in un tetto. */
    char      **kenvp;
    uint32_t    real_envc = 0, n_env = 0;

    if (ha_extra && kex.envp != NULL) {
        for (;;) {
            int32_t e;

            if (!syscall_verify_ptr(&kex.envp[n_env], sizeof(char *))) break;
            e = spawn_misura(&kex.envp[n_env], byte, &l);
            if (e == 1) break;
            if (e == ERR(EFAULT)) {
                klog(LOG_ERROR, "SYSCALL spawn('%s'): variabile d'ambiente %u "
                                "illeggibile", kpath, n_env);
                return ERR(EINVAL);
            }
            if (e != 0) {
                klog(LOG_ERROR, "SYSCALL spawn('%s'): ambiente oltre 1 GB "
                                "alla variabile %u", kpath, n_env);
                return ERR(E2BIG);
            }
            byte += l;
            n_env++;
        }
    }

    sb = spawn_buf_nuovo(real_argc ? real_argc : 1, n_env, byte);
    if (sb == NULL) {
        klog(LOG_ERROR, "SYSCALL spawn('%s'): heap esaurito per %u argomenti, "
                        "%u variabili, %u byte", kpath, real_argc, n_env, byte);
        return ERR(ENOMEM);
    }
    kargv = sb->kargv;
    kenvp = sb->kenvp;
    for (i = 0; i < real_argc; i++) {
        kargv[i] = spawn_arena_utente(sb, &arena_uso, &uargv[i]);
        if (kargv[i] == NULL) { kfree(sb); return ERR(E2BIG); }
    }
    if (real_argc == 0) {
        kargv[0] = spawn_arena_dup(sb, &arena_uso, bn);
        if (kargv[0] == NULL) { kfree(sb); return ERR(E2BIG); }
        real_argc = 1;
    }
    kargv[real_argc] = NULL;
    for (real_envc = 0; real_envc < n_env; real_envc++) {
        kenvp[real_envc] = spawn_arena_utente(sb, &arena_uso, &kex.envp[real_envc]);
        if (kenvp[real_envc] == NULL) break;
    }
    kenvp[real_envc] = NULL;

    klog(LOG_INFO, "SYSCALL spawn('%s') argc=%u envc=%u PID_parent=%u",
         kpath, real_argc, real_envc, parent->pid);

    /* --- Crea figlio in stato BLOCKED, carica ELF -------------------------- */

/* (0.377, voce 143 D8) the child inherits the parent's priority, as POSIX's
 * nice: `nice -n 15 sh` makes a whole shell of idle programs. Not from a
 * driver: its HIGH is its class, not a choice for what it starts. */
Process *child = proc_create(kpath, 0,
                             parent->is_driver || parent->priority > PRIO_HIGH
                                 ? PRIO_NORMAL : parent->priority, 0);

if (!child) {
kfree(sb);
return ERR(ENOMEM); }
    vga_logo_programma();       /* voce 150: avvio.sh is programs, the bar moves */

    /* Il figlio nasce sulla console del padre: un programma lanciato dal
     * prompt della console 2 deve scrivere sulla 2, non su quella che si
     * sta guardando in questo istante. È ciò che gli permette di
     * continuare a lavorare — e a disegnare sul proprio schermo — mentre
     * l'utente e' passato altrove con Alt+Fn. */
    child->console = parent->console;
    sessione_eredita(child, parent);                /* L11 */
    if (ha_extra && (kex.flag & SPAWN_F_GRUPPO)) {
        Process *capo_ = proc_spazio_capo(parent) ? proc_spazio_capo(parent) : parent;

        /* one more ring of a pipeline, or a group of its own */
        if ((kex.flag & SPAWN_F_GRUPPO_STESSO) && capo_->gruppo_ultimo) child->pgid = capo_->gruppo_ultimo;
        else child->pgid = capo_->gruppo_ultimo = child->pid;
    }
    child->sottofondo = parent->sottofondo ||
                        (ha_extra && (kex.flag & SPAWN_F_SOTTOFONDO) != 0);

    /* ! L'IDENTITA' SI EREDITA, e chi vuole cambiarla dev'essere gia' root. Un
     * processo non puo' decidere di nascere con un utente diverso dal proprio:
     * se potesse, i permessi si aggirerebbero con uno spawn.
     *
     * ! DAL 24 AGOSTO 2026 root PUO' DIRLO, con SPAWN_F_UTENTE, e il permesso
     * e' gia' stato verificato la' dove si legge il blocco EXTRA. Serve a chi
     * lancia una sessione per conto di qualcun altro e deve RESTARE se stesso:
     * `login` e' un ciclo, e scendendo con setuid() non poteva piu' autenticare
     * l'accesso successivo. Vedi lib/include/spawn_abi.h. */
    child->uid = parent->uid;
    child->gid = parent->gid;
    /* a new program: the saved ids are the effective ones (POSIX exec) */
    child->ruid = parent->ruid; child->suid = parent->uid;
    child->rgid = parent->rgid; child->sgid = parent->gid;
    gruppi_eredita(child, parent);
    child->umask = umask_di(parent);                /* (0.388) */
    child->traccia = parent->traccia;               /* SYS_TRACCIA (0.382) */
    seccomp_eredita(child, parent);                 /* D42: the filters */
    ioport_eredita(child, parent);                  /* ioperm's ports (0.389) */

    if (ha_extra && (kex.flag & SPAWN_F_UTENTE) != 0) {
        child->uid = child->ruid = child->suid = kex.uid;
        child->gid = child->rgid = child->sgid = kex.gid;
        gruppi_libera(child);           /* ! root's groups stay with root */
        klog(LOG_INFO, "SYSCALL spawn: '%s' nasce come uid %u gid %u "
                       "(chiesto dal PID %u)", kpath, child->uid, child->gid,
             parent->pid);
    }

    /* =========================================================================
     * ! LE TRE STANDARD SI EREDITANO DAL PADRE, e fino al 18 agosto 2026 non
     * era cosi': proc_create() le metteva sempre alla console, e un figlio
     * lanciato da una shell che aveva stdout altrove scriveva comunque sullo
     * schermo. Con le pipe non si vedeva — la shell le passa esplicitamente in
     * SpawnRedir, un caso per volta — ma un terminale dentro una finestra ha
     * reso il difetto lampante: `id` battuto li' dentro stampava sulla console
     * di testo, e nella finestra tornava soltanto il prompt.
     *
     * ! ED E' ANCHE CIO' CHE RENDE UTILE UN PTY. Senza questa eredita', dentro
     * uno pseudo-terminale ci parlerebbe solo la shell: ogni programma che
     * lancia scriverebbe da un'altra parte. Un terminale in cui l'output dei
     * comandi non si vede non e' un terminale.
     *
     * Le redirezioni esplicite vengono DOPO e vincono: sono una richiesta, e
     * questa e' solo l'eredita' di chi non ne ha chieste.
     * ========================================================================= */
    {
        int sfd;

        child->fdt->fsize     = parent->fdt->fsize;     /* ulimit -f (0.409) */
        child->fdt->fsize_max = parent->fdt->fsize_max;
        for (sfd = 0; sfd < 3; sfd++) {
            int alla_console = 0;

            FDV(child, sfd) = FDV(parent, sfd);

            /* Un capo condiviso in piu' va contato, o il primo dei due che
             * chiude convincerebbe l'altro che non c'e' piu' nessuno. */
            switch (FDV(parent, sfd).type) {
            case FD_PIPE_R: pipe_apri_lettore((int)FDV(parent, sfd).inode);   break;
            case FD_PIPE_W: pipe_apri_scrittore((int)FDV(parent, sfd).inode); break;
            case FD_UNIX:   unix_conta(&FDV(parent, sfd));                    break;
            case FD_SHM:    shmfd_apri((int)FDV(parent, sfd).inode);          break;
            case FD_INOTIFY: inotify_apri((int)FDV(parent, sfd).inode);       break;
            case FD_EVENTFD: eventfd_apri((int)FDV(parent, sfd).inode);       break;
            case FD_UNIX_PRESA: unixn_apri((int)FDV(parent, sfd).inode);      break;
            case FD_PTY_M:  pty_apri_riferimento((int)FDV(parent, sfd).inode, 1); break;
            case FD_PTY_S:  pty_apri_riferimento((int)FDV(parent, sfd).inode, 0); break;

            /* ! ANCHE UN FILE SI EREDITA, dal 5 settembre 2026, e fino a
             * quel giorno no: qui si tornava alla console, e la ragione
             * scritta era «il figlio si ritroverebbe la posizione del padre
             * e un secondo riferimento nella VFS da chiudere».
             *
             * Il secondo riferimento e' esattamente quel che fa vfs_dup, ed
             * e' gia' quel che si fa poco piu' sotto per una redirezione
             * esplicita (SPAWN_AZ_FD): non era un ostacolo, era il lavoro
             * da fare. E la posizione ereditata NON e' un difetto — e' cio'
             * che fa un fork su qualunque Unix.
             *
             * ! QUEL CHE COSTAVA E' CHE UNA REDIREZIONE NON PASSAVA AL NIPOTE.
             *   `sh compila.sh > log 2>&1` metteva la shell sul file, ma il
             *   compilatore che la shell lanciava tornava alla CONSOLE: nel
             *   registro finiva la riga di comando (l'ha scritta la shell) e
             *   NON l'errore di gcc (l'ha scritto lui). Chi guardava leggeva
             *   «il compilatore si e' fermato, guarda qui sotto» e sotto non
             *   c'era niente — l'unica cosa che serviva era finita su una
             *   console che nessuno stava guardando. Visto dentro exide, ma
             *   e' di tutti: vale per `make > log`, per una pipe di script,
             *   per qualunque comando che ne lanci un altro.
             *
             * ! UN DRIVER INVECE NO, e resta com'era: `driver_data` e' stato
             * privato di chi ha aperto il device, e due processi sopra lo
             * stesso stato sono un guasto. Stessa regola di SPAWN_AZ_FD, che
             * si rifiuta di ereditare un FD_DRIVER.
             *
             * ! LA POSIZIONE E' CONDIVISA dalla 0.326 (VfsPosizione in vfs.c):
             * prima padre e figlio scrivevano ognuno dalla propria, e
             * `sh x.sh > log &` perdeva le righe (voce 94). Per un registro che il
             * padre riempie mentre il figlio scrive, la forma giusta e'
             * O_APPEND — il kernel rilegge la fine a ogni write, e allora le
             * due scritture non si sovrappongono mai. */
            case FD_FILE:
                if (vfs_dup((int)FDV(parent, sfd).inode) >= 0) break;

                /* Non si e' potuto prendere il riferimento in piu': meglio la
                 * console che un descrittore che il figlio crede suo e non
                 * lo e'. */
                klog(LOG_ERROR, "SYSCALL spawn: vfs_dup dello std %d fallita: "
                     "il figlio va alla console", sfd);
                alla_console = 1;
                break;

            case FD_DRIVER:
                alla_console = 1;
                break;

            default:
                break;
            }

            if (alla_console) {
                FDV(child, sfd).type        = (sfd == 0) ? FD_STDIN :
                                              (sfd == 1) ? FD_STDOUT : FD_STDERR;
                FDV(child, sfd).inode       = 0;
                FDV(child, sfd).offset      = 0;
                FDV(child, sfd).driver_data = NULL;
            }
        }
    }

    /* ! MA SE IL CHIAMANTE NE HA CHIESTA UNA, VINCE QUELLA. Serve al server
     * grafico, che deve stare su una console sua mentre su un'altra gira una
     * shell. Il flag e' obbligatorio: senza, una struttura azzerata con
     * memset chiederebbe la console 0 invece di dire «eredita». */
    /* ! `kex` VALE QUALCOSA SOLO SE ha_extra, e senza questa condizione si
     * leggeva spazzatura dello stack. Il sintomo era un avviso assurdo —
     * «console 2723776 non esiste» — a ogni comando battuto nella shell, e
     * quell'avviso e' stato la cosa che ha fatto scoprire il difetto grosso:
     * il blocco della shell veniva RIFIUTATO per via della magia vecchia.
     * Il danno diretto era nullo (il valore non passa il controllo di
     * intervallo), ma un campo non inizializzato che ogni tanto ha il bit
     * giusto acceso e' una console scelta a caso. */
    if (ha_extra && (kex.flag & SPAWN_F_CONSOLE) != 0) {
        if (kex.console < VGA_N_CONSOLE) child->console = kex.console;
        else klog(LOG_WARN, "SYSCALL spawn: console %u non esiste, eredito la %u",
                  kex.console, parent->console);
    }

    /* ! E LA DIRECTORY CORRENTE, per la stessa ragione della console: un
     * programma lanciato dalla shell deve partire da dove si trovava chi
     * l'ha lanciato. Senza, `gcc prova.c` dopo un `cd /lavoro` cercherebbe
     * /prova.c — e la shell offre `cd`, quindi e' lecito aspettarselo.
     *
     * Finche' la directory era una sola per il sistema questa riga non
     * serviva: il figlio la trovava gia' buona perche' era di tutti. E'
     * l'altra faccia di quel difetto — vedi Process.cwd in sched.h. */
    kstrcpy(child->cwd, (parent->cwdt && parent->cwdt[0]) ? parent->cwdt : "/",
            sizeof(child->cwd));
    kstrcpy(child->radice, parent->radicet ? parent->radicet : "", sizeof(child->radice));

/* ! SI DICE A elf_load QUANTO STACK SERVE, e si dice PRIMA di caricare.
 * Qui sotto le stringhe di argv e i due array di puntatori vengono scritti
 * sullo stack del figlio con spawn_write_user, che legge la tabella delle
 * pagine dall'esterno: una pagina non mappata non genera nessun fault che
 * possa mapparla, perche' non c'e' nessun processo in esecuzione a cui il
 * fault possa capitare. Chiedere lo spazio dopo non e' possibile.
 *
 * Il conto e' esattamente cio' che il blocco «Costruisci argc/argv» qui
 * sotto consuma — stringhe, i due vettori di puntatori, il frame C da 16
 * byte — piu' un margine per i due allineamenti a quattro. Tenerlo
 * allineato a quel blocco e' l'unica cosa che conta: se un giorno gli si
 * aggiunge qualcosa (un auxv, per dire) e questo conto resta indietro, il
 * sintomo e' «stack non mappato per argv[n]» su una riga di comando lunga
 * — cioe' intermittente, e che accusa la paginazione. */
uint32_t stack_serve = arena_uso
                     + (real_argc + 1) * sizeof(uintptr_t)
                     + (real_envc + 1) * sizeof(uintptr_t)
                     + 4 * sizeof(uintptr_t) /* frame C: ret fittizio, argc, argv, envp */
                     + 32;   /* margine per i due allineamenti a 4 */

int rc_elf = elf_load_argv(kpath, child, &res, stack_serve);
if (rc_elf != 0) {

/* FIX BUG #5 (path ELF fail): proc_kill sposta in ZOMBIE e rimuove
         * dalla runq; proc_reap_zombie libera immediatamente le risorse.
         * Chiamarli in sequenza senza cedere la CPU è sicuro: il reaper di
         * init non ha modo di intervenire tra i due perché non c'è switch di
         * contesto (siamo in syscall con interrupt abilitati ma senza yield). */
        proc_kill(child->pid);
        proc_reap_zombie(child);
        /* «Non c'e'» e' la risposta normale a chi cerca nel PATH, non un
         * guasto: vedi il commento esteso su vfs_open in elf_carica. Un
         * file che c'e' e non si carica resta invece un errore. */
        klog(rc_elf == ERR(ENOENT) ? LOG_INFO : LOG_ERROR,
             "SYSCALL spawn: ELF load fallito per '%s' (err=%d)", kpath, rc_elf);
        kfree(sb);
        /* ! SI RENDE IL MOTIVO VERO, non ENOENT per tutto. Rispondere
         * «non esiste» a proposito di un binario corrotto manda la shell
         * a cercarlo nella voce successiva del PATH, e il suo verdetto
         * finale — «comando non trovato» — indica il posto sbagliato a
         * chi deve capire cos'e' andato storto.
         *
         * ! E DAL 17 AGOSTO 2026 I MOTIVI VERI SONO TRE, non due. Con i
         * permessi esiste anche EACCES, e schiacciarlo in ENOEXEC faceva
         * dire alla shell «non e' un programma eseguibile» di un binario
         * che lo E' — mandando a cercare il difetto nel file invece che
         * nei permessi. E' lo stesso errore che questo commento
         * denunciava, un caso piu' in la'. */
        if (rc_elf == ERR(ENOENT)) return ERR(ENOENT);
        if (rc_elf == ERR(ENOTDIR)) return ERR(ENOTDIR);
        if (rc_elf == ERR(EACCES)) return ERR(EACCES);
        return ERR(ENOEXEC);
    }

    /* --- Costruisci argc/argv sullo stack del figlio ----------------------- */
    /* Scriviamo sullo stack del figlio tramite paging_get_physical: otteniamo
     * l'indirizzo fisico di ogni pagina dello stack (gia' allocata e mappata
     * da elf_load) e ci scriviamo direttamente. Il kernel usa identity mapping
     * per la memoria fisica: indirizzo fisico == indirizzo virtuale in kernel
     * space, quindi il puntatore fisico e' accessibile da qui senza cambiare
     * CR3. Nessun rischio di interrupt nel mezzo di un cambio di PD. */

uint32_t usp       = res.user_stack_top;
    uintptr_t *arg_ptrs = sb->arg_ptrs;
    uintptr_t *env_ptrs = sb->env_ptrs;
    uint32_t envv_uptr;
    PDE     *cpd       = child->page_directory;

    /* 0. Stringhe dell'ambiente, sopra quelle di argv: l'ordine fra i due
     *    gruppi non conta, contano i puntatori. */
    for (i = 0; i < real_envc; i++) {
        uint32_t len = 0;
        while (kenvp[i][len]) len++;
        len++;
        usp -= len;
        if (spawn_write_user(cpd, usp, kenvp[i], len) != 0) {
            klog(LOG_ERROR, "SYSCALL spawn: stack non mappato per envp[%u]", i);
            goto spawn_fail;
        }
        env_ptrs[i] = usp;
    }
    env_ptrs[real_envc] = 0;

    /* 1. Stringhe argv (partendo dal top e scendendo) */
    for (i = 0; i < real_argc; i++) {
        uint32_t len = 0;
        while (kargv[i][len]) len++;
        len++;          /* include il NUL */
        usp -= len;
        if (spawn_write_user(cpd, usp, kargv[i], len) != 0) {
            klog(LOG_ERROR, "SYSCALL spawn: stack non mappato per argv[%u]", i);
            goto spawn_fail;
        }
        arg_ptrs[i] = usp;
    }
    arg_ptrs[real_argc] = 0;

    /* ! @EXOS-64: DA QUI LE MISURE SONO «UNA PAROLA», cioe' un puntatore del
     * programma: 4 byte a 32 bit, 8 a 64. argv ed envp sono array di
     * puntatori, e il telaio che _start legge e' fatto di quattro parole. A
     * 32 bit i numeri sono quelli di sempre (4, 4, 16). */
#define PAROLA  sizeof(uintptr_t)

    /* 2. Allineamento a una parola */
    usp &= ~(uint32_t)(PAROLA - 1);

    /* 3. Array di puntatori argv[] (NULL-terminato) */
    usp -= (real_argc + 1) * PAROLA;
    uint32_t argv_uptr = usp;
    for (i = 0; i <= real_argc; i++) {
        if (spawn_write_user(cpd, usp + i*PAROLA, &arg_ptrs[i], PAROLA) != 0)
            goto spawn_fail;
    }

    /* 3b. Array di puntatori envp[] (NULL-terminato) */
    usp &= ~(uint32_t)(PAROLA - 1);
    usp -= (real_envc + 1) * PAROLA;
    envv_uptr = usp;
    for (i = 0; i <= real_envc; i++) {
        if (spawn_write_user(cpd, usp + i*PAROLA, &env_ptrs[i], PAROLA) != 0)
            goto spawn_fail;
    }

    /* 4. Frame C: [fake_ret=0, argc, argv_ptr, envp_ptr]
     *
     * Il terzo argomento e' nuovo (0.150) e non rompe niente: un _start
     * che ne legge due lo ignora. */
#if defined(__x86_64__)
    /* quattro parole di otto byte, e la pila allineata a 16 come l'ABI
     * di x86-64 vuole all'ingresso (lo rifa' anche _start) */
    usp &= ~15u;
    usp -= 4 * PAROLA;
    { uintptr_t t[4];
      t[0] = res.aux; t[1] = real_argc; t[2] = argv_uptr; t[3] = envv_uptr;
      spawn_write_user(cpd, usp, t, sizeof(t)); }
#else
    usp -= 16;
    { uint32_t z = res.aux;              /* the interpreter's auxv (0.350), or 0 */
      spawn_write_user(cpd, usp+0,  &z,          4);
      spawn_write_user(cpd, usp+4,  &real_argc,  4);
      spawn_write_user(cpd, usp+8,  &argv_uptr,  4);
      spawn_write_user(cpd, usp+12, &envv_uptr,  4); }
#endif
#undef PAROLA

    /* --- Redirezioni: il figlio apre i propri file -------------------------
     *
     * Si fa QUI, dopo che l'ELF e' stato caricato e prima di rendere il
     * figlio schedulabile: un processo non deve mai partire con una
     * redirezione applicata a meta'. */
    if (ha_extra) {
        uint32_t k;

        for (k = 0; k < kex.n_azioni; k++) {
            SpawnAzione *az = &kex.azioni[k];
            char         abs[PERCORSO_MAX];
            int          h;

            if (fd_assicura(child, (int)az->fd) < 0) {
                klog(LOG_ERROR, "SYSCALL spawn: redirezione su fd %u fuori range",
                     az->fd);
                goto spawn_fail;
            }

            /* =========================================================
             * EREDITA' DI UN DESCRITTORE — e' cio' che rende usabili le
             * pipe fra due processi.
             *
             * ! SI COPIA IL DESCRITTORE E SI PRENDE UN RIFERIMENTO IN
             * PIU'. Copiarlo e basta darebbe due processi che credono di
             * possedere lo stesso oggetto: il primo che chiude lo
             * chiuderebbe anche all'altro. Per i file e' il conteggio del
             * VFS, per le pipe quello delle estremita'.
             *
             * ! NON si eredita FD_DRIVER: `driver_data` e' un puntatore
             * a stato che appartiene al processo che ha aperto il device,
             * e passarlo a un altro vorrebbe dire due processi sullo
             * stesso stato privato. Si rifiuta invece di provarci.
             * ========================================================= */
            if (az->tipo == SPAWN_AZ_FD) {
                int pf = (int)az->fd_padre;

                if (pf < 0 || pf >= FD_N(parent) ||
                    FDV(parent, pf).type == FD_UNUSED) {
                    klog(LOG_ERROR, "SYSCALL spawn: fd %d del padre non valido",
                         pf);
                    goto spawn_fail;
                }
                /* nor a socket/epoll/shm number (0.281): its state is in
                 * the libc of the parent, the child's knows nothing */
                if (FDV(parent, pf).type == FD_SERVIZIO) {
                    klog(LOG_ERROR, "SYSCALL spawn: un socket non si eredita "
                         "(fd %d)", pf);
                    goto spawn_fail;
                }
                if (FDV(parent, pf).type == FD_DRIVER) {
                    klog(LOG_ERROR, "SYSCALL spawn: un fd di driver non si "
                         "eredita (fd %d)", pf);
                    goto spawn_fail;
                }

                if (FDV(parent, pf).type == FD_FILE) {
                    int r = vfs_dup((int)FDV(parent, pf).inode);
                    if (r < 0) {
                        klog(LOG_ERROR, "SYSCALL spawn: vfs_dup del fd %d "
                             "fallita (%d)", pf, r);
                        goto spawn_fail;
                    }
                } else if (FDV(parent, pf).type == FD_PIPE_R) {
                    pipe_apri_lettore((int)FDV(parent, pf).inode);
                } else if (FDV(parent, pf).type == FD_PIPE_W) {
                    pipe_apri_scrittore((int)FDV(parent, pf).inode);
                } else if (FDV(parent, pf).type == FD_UNIX) {
                    unix_conta(&FDV(parent, pf));
                } else if (FDV(parent, pf).type == FD_SHM) {
                    shmfd_apri((int)FDV(parent, pf).inode);
                } else if (FDV(parent, pf).type == FD_INOTIFY) {
                    inotify_apri((int)FDV(parent, pf).inode);
                } else if (FDV(parent, pf).type == FD_EVENTFD) {
                    eventfd_apri((int)FDV(parent, pf).inode);
                } else if (FDV(parent, pf).type == FD_UNIX_PRESA) {
                    unixn_apri((int)FDV(parent, pf).inode);
                } else if (FDV(parent, pf).type == FD_PTY_M) {
                    pty_apri_riferimento((int)FDV(parent, pf).inode, 1);
                } else if (FDV(parent, pf).type == FD_PTY_S) {
                    /* ! IL CONTEGGIO SALE ANCHE QUI, e dimenticarlo sarebbe il
                     * difetto piu' difficile da vedere di tutto il pty: il
                     * figlio userebbe lo slave, il padre chiuderebbe il suo, il
                     * conteggio andrebbe a zero e il master leggerebbe «fine
                     * dei dati» mentre dall'altra parte una shell viva sta
                     * ancora scrivendo. */
                    pty_apri_riferimento((int)FDV(parent, pf).inode, 0);
                }

                fd_lascia(child, (int)az->fd);      /* what it inherited */
                FDV(child, az->fd) = FDV(parent, pf);

                klog(LOG_INFO, "SYSCALL spawn: fd %u del figlio = fd %d del "
                     "padre (tipo %d)", az->fd, pf, (int)FDV(parent, pf).type);
                continue;
            }

            /* Il percorso e' gia' in kernel space, ma nessuno garantisce
             * che sia terminato. */
            az->percorso[SPAWN_RED_PATH_MAX - 1] = '\0';

            if (resolve_path(az->percorso, abs, sizeof(abs)) != 0) {
                klog(LOG_ERROR, "SYSCALL spawn: percorso di redirezione non "
                     "valido: '%s'", az->percorso);
                goto spawn_fail;
            }

            if (dev_speciale(abs) >= 0) {   /* `cmd > /dev/null`, `< /dev/zero` */
                fd_lascia(child, (int)az->fd);
                FDV(child, az->fd).type        = FD_NULL;
                FDV(child, az->fd).flags       = az->flags;
                FDV(child, az->fd).offset      = 0;
                FDV(child, az->fd).inode       = (uint32_t)dev_speciale(abs);
                FDV(child, az->fd).driver_data = NULL;
                continue;
            }
            h = vfs_open(abs, az->flags);
            if (h < 0) {
                klog(LOG_ERROR, "SYSCALL spawn: redirezione di fd %u su '%s' "
                     "fallita (%d)", az->fd, abs, h);
                goto spawn_fail;
            }

            fd_lascia(child, (int)az->fd);
            FDV(child, az->fd).type        = FD_FILE;
            FDV(child, az->fd).flags       = az->flags;
            FDV(child, az->fd).offset      = 0;
            FDV(child, az->fd).inode       = (uint32_t)h;
            FDV(child, az->fd).driver_data = NULL;

            klog(LOG_INFO, "SYSCALL spawn: fd %u del figlio -> '%s'",
                 az->fd, abs);
        }
    }

    /* ! BORN ON THE SLAVE OF A PAIR NOBODY OWNS, IT LEADS A SESSION THERE
     * (L11): what telnetd, sshd and the terminal's window do with spawn,
     * where Unix has fork, setsid and open. */
    if (FD_N(child) > 0 && FDV(child, 0).type == FD_PTY_S) {
        TtySessione *t = pty_sessione((int)FDV(child, 0).inode);

        if (t != NULL && t->sessione == 0) sessione_nuova(child, TTY_PTY(FDV(child, 0).inode));
    }

    /* (@EXTASKBAR) A NEW SESSION IS NOT A BACKGROUND JOB, even when the
     * one who opens it is: telnetd runs with '&', and the shell it starts on
     * a pseudo-terminal must print to that terminal, not to extaskbar. So the
     * inherited mark is dropped when the child gets a terminal its parent
     * does not have - another pty, or another console - unless '&' asked for
     * it explicitly. */
    if (child->sottofondo && !(ha_extra && (kex.flag & SPAWN_F_SOTTOFONDO))) {
        int nuovo = 0;

        if (ha_extra && (kex.flag & SPAWN_F_CONSOLE)) nuovo = 1;
        if (FDV(child, 1).type == FD_PTY_S &&
            !(FDV(parent, 1).type == FD_PTY_S && FDV(parent, 1).inode == FDV(child, 1).inode))
            nuovo = 1;
        if (nuovo) child->sottofondo = 0;
    }

proc_set_entry(child, res.entry_point, usp);

proc_set_ready(child);

klog(LOG_INFO, "SYSCALL spawn: PID %u (entry=0x%08x usp=0x%08x) parent=%u",
         child->pid, res.entry_point, usp, parent->pid);
    kfree(sb);
    return (int32_t)child->pid;

spawn_fail:
    kfree(sb);
    /* FIX BUG #5: rendiamo il cleanup atomico disabilitando gli interrupt
     * per tutta la durata. proc_kill → ZOMBIE, proc_reap_zombie → UNUSED.
     * Nessun IRQ0 può far scansionare il reaper di init tra i due passi,
     * eliminando la race condition di doppia free sulla page directory. */
    interrupts_disable();
    proc_kill(child->pid);
    proc_reap_zombie(child);
    interrupts_enable();
    return ERR(ENOMEM);
}

/* =============================================================================
 * SYS_SCHED_YIELD (158) -- Cede volontariamente la CPU
 * ============================================================================= */
int32_t sys_sched_yield(InterruptFrame *frame)
{
    (void)frame;
    sched_yield();
    return 0;
}

/* =============================================================================
 * SYS_SLEEP (162) -- Dorme per N millisecondi
 *
 * ebx = millisecondi
 * ============================================================================= */
int32_t sys_sleep(InterruptFrame *frame)
{
    /* PROC_BLOCKED and not PROC_SLEEPING (tempo_dormi, 0.409): a kill wakes
     * it at once, with no slices of 100 ms to look around in. */
    return tempo_dormi(tempo_fra((uint64_t)FR_A1(frame) * 1000u)) ? ERR(EINTR) : 0;
}

/* SYS_DORMI (342, 0.409): nanosleep, and clock_nanosleep on an instant of
 * CLOCK_MONOTONIC. See syscall.h. */
int32_t sys_dormi(InterruptFrame *frame)
{
    const uint32_t *u    = (const uint32_t *)FR_A1(frame);
    uint32_t       *dopo = (uint32_t *)FR_A2(frame);
    uint32_t        k[4], ns;
    uint64_t        s, fino, ora;

    if (!syscall_verify_ptr(u, sizeof(k))) return ERR(EFAULT);
    if (dopo != NULL && !syscall_verify_scrivi(dopo, 3 * sizeof(uint32_t))) return ERR(EFAULT);
    k[0] = u[0]; k[1] = u[1]; k[2] = u[2]; k[3] = u[3];
    if (k[2] >= 1000000000u || (k[1] >> 31) || (k[3] & ~1u)) return ERR(EINVAL);
    s = ((uint64_t)k[1] << 32) | k[0];
    if (s > 0xFFFFFFFFFFull) s = 0xFFFFFFFFFFull;       /* 34 thousand years */
    fino = s * 1000000u + (k[2] + 999u) / 1000u;
    if (!(k[3] & 1u)) fino = tempo_fra(fino);
    if (!tempo_dormi(fino)) return 0;
    if (dopo != NULL && !(k[3] & 1u)) {
        ora = tempo_us();
        s   = tempo_dividi(fino > ora ? fino - ora : 0, 1000000u, &ns);
        dopo[0] = (uint32_t)s;
        dopo[1] = (uint32_t)(s >> 32);
        dopo[2] = ns * 1000u;
    }
    return ERR(EINTR);
}

/* =============================================================================
 * SYS_SBRK (45) -- Espande/riduce lo heap del processo
 *
 * ebx = increment (signed, può essere negativo)
 *
 * Ritorna: indirizzo vecchio heap_end, o errore
 * ============================================================================= */
int32_t sys_sbrk(InterruptFrame *frame)
{
    int32_t   incr = (int32_t)FR_A1(frame);
    Process  *proc = proc_get_current();
    uint32_t  old_end;
    uint32_t  pages, i, pg_flags;

    /* ! NIENTE RIPIEGO SU USER_SPACE_BASE (kernel 0.156).
     *
     * Qui c'era: se heap_start e' 0, si parte da USER_SPACE_BASE. Era una
     * risposta plausibile e sbagliata. USER_SPACE_BASE vale 0x04000000,
     * cioe' SOTTO l'indirizzo a cui vengono caricati i programmi
     * (0x08000000): uno heap che fosse partito di li' avrebbe raggiunto il
     * TESTO DEL PROCESSO STESSO dopo 64 MB, e paging_map_page() lo avrebbe
     * rimappato in silenzio. Il processo sarebbe poi saltato dentro
     * memoria azzerata.
     *
     * Oggi non ci arriva nessuno — elf_load imposta sempre heap_start — ma
     * un ripiego che indovina un indirizzo e' una trappola che aspetta il
     * primo processo costruito in un altro modo. Chi non ha uno spazio di
     * indirizzamento preparato non ha uno heap, e lo dice. */
    if (proc->heap_start == 0 || proc->heap_max == 0) {
        klog(LOG_ERROR, "SYSCALL sbrk: PID %u non ha uno heap "
             "(spazio di indirizzamento non preparato da elf_load)", proc->pid);
        return ERR(ENOMEM);
    }

    old_end = proc->heap_end;

    if (incr == 0) return (int32_t)old_end;

    if (incr > 0) {
        /* FIX BUG #4: non riusare il frame (corromperebbe EBX/ECX del
         * processo utente al ritorno via popad in syscall_stub).
         * Espandiamo l'heap allocando e mappando le pagine direttamente,
         * senza passare per sys_mmap che richiederebbe un frame valido. */
        pages    = ALIGN_UP((uint32_t)incr, PAGE_SIZE) / PAGE_SIZE;
        pg_flags = PG_PRESENT | PG_WRITABLE | PG_USER | PG_NOEXEC;

        /* IL TETTO. Si controlla PRIMA di allocare, non a meta' del ciclo:
         * fermarsi dopo aver mappato mezza richiesta lascerebbe heap_end
         * avanzato di un valore che il chiamante non ha mai visto.
         *
         * ! Il confronto e' scritto per NON traboccare: `pages` arriva da
         * un int32_t positivo, quindi al piu' 2^19 pagine, ma heap_end e'
         * gia' vicino a 3 GB e la somma su 32 bit puo' girare. Con la
         * sottrazione a sinistra non gira, perche' heap_max >= heap_end
         * per costruzione. */
        if (proc->heap_end > proc->heap_max ||
            pages > (proc->heap_max - proc->heap_end) / PAGE_SIZE) {
            klog(LOG_WARN, "SYSCALL sbrk: PID %u chiede %d byte a 0x%08x, "
                 "il tetto e' 0x%08x", proc->pid, incr,
                 proc->heap_end, proc->heap_max);
            return ERR(ENOMEM);
        }

        /* Promesse, come in mmap: vedi PG_PIGRA in paging.h (0.236). */
        for (i = 0; i < pages; i++) {
            uint32_t vaddr = proc->heap_end + i * PAGE_SIZE;

            if (paging_pigra(proc->page_directory, vaddr, pg_flags) != 0) {
                uint32_t j;
                for (j = 0; j < i; j++)
                    paging_unmap_page(proc->page_directory, proc->heap_end + j * PAGE_SIZE);
                return ERR(ENOMEM);
            }
        }
        proc->heap_end += pages * PAGE_SIZE;

    } else {
        /* Riduzione: libera pagine direttamente (stessa ragione: no frame mutation) */
        uint32_t shrink = (uint32_t)(-incr);
        uint32_t new_end;

        /* ! SI ARROTONDA PER DIFETTO A PAGINE INTERE (kernel 0.157), e
         * non e' pignoleria: prima si faceva ALIGN_UP e si liberava a
         * partire da new_end, cioe' si buttava via LA PAGINA CHE CONTIENE
         * new_end — quella dove i byte sotto il nuovo confine sono ancora
         * vivi.
         *
         *      heap_end = 0x9000, sbrk(-0x800)  ->  new_end = 0x8800
         *      pages = ALIGN_UP(0x800)/0x1000 = 1
         *      libera la pagina di 0x8800, cioe' 0x8000-0x8FFF
         *      ma 0x8000-0x87FF sono ancora del chiamante
         *
         * Non dava nessun errore: dava byte che sparivano dallo heap di un
         * processo che li stava usando. Non si notava perche' nessuno
         * chiamava sbrk con un incremento negativo — ora la free() della
         * libc lo fa (vedi heap_restituisci in lib/libc.c).
         *
         * Arrotondare per DIFETTO e non per eccesso e' la scelta
         * conservativa: si restituisce meno di quanto chiesto, mai una
         * pagina che serve ancora. heap_end resta multiplo di pagina, come
         * lo e' sempre stato crescendo. */
        shrink &= ~(PAGE_SIZE - 1u);
        if (shrink == 0) return (int32_t)old_end;   /* niente da restituire */

        /* ! Scritto per non traboccare: `shrink > heap_end - heap_start`
         * invece di `heap_end - shrink < heap_start`, che gira quando la
         * richiesta e' piu' grande dello heap intero. */
        if (shrink > proc->heap_end - proc->heap_start) return ERR(EINVAL);
        new_end = proc->heap_end - shrink;

        pages = shrink / PAGE_SIZE;
        {
            /* one TLB round, frames after it: see sys_munmap (0.321) */
            int lotto = paging_lotto_apri(proc->page_directory);

            for (i = 0; i < pages; i++) {
                uint32_t va   = new_end + i * PAGE_SIZE;
                paddr_t  phys = paging_get_physical(proc->page_directory, va);
                paging_unmap_page(proc->page_directory, va);
                if (phys) paging_lotto_libera(phys);
            }
            paging_lotto_chiudi(lotto);
        }
        proc->heap_end = new_end;

        /* ! LO HEAP CHE SI RESTRINGE SI DICE, e a LOG_INFO, non a DEBUG.
         * E' un evento raro — solo heap_restituisci() della libc lo
         * provoca — e smappa pagine sotto i piedi di un processo vivo: se
         * qualcosa la' dentro era ancora in uso, il fault arriva dopo, in
         * un punto che con sbrk non sembra avere niente a che fare. Averlo
         * nel registro subito sopra il fault e' la differenza fra vedere
         * il nesso e cercarlo. */
        klog(LOG_INFO, "SYSCALL sbrk: PID %u RESTITUISCE %u KB, "
             "heap 0x%08x -> 0x%08x", proc->pid, shrink / 1024u,
             old_end, new_end);
    }

    klog(LOG_DEBUG, "SYSCALL sbrk(%d): heap 0x%08x -> 0x%08x",
         incr, old_end, proc->heap_end);

    return (int32_t)old_end;
}

/* =============================================================================
 * SYS_GETCWD (183) -- Ritorna la directory di lavoro corrente
 *
 * ebx = buf*   (buffer utente)
 * ecx = size   (dimensione buffer)
 * ============================================================================= */
int32_t sys_getcwd(InterruptFrame *frame)
{
    char    *buf  = (char *)FR_A1(frame);
    uint32_t size = FR_A2(frame);
    uint32_t len;

    if (!syscall_verify_scrivi(buf, size)) return ERR(EFAULT);
    if (size == 0)                       return ERR(EINVAL);

    {
        const char *cwd = visto_da_dentro(cwd_corrente(), radice_corrente());

        /* outside the chroot (chroot without chdir): Linux says
         * "(unreachable)", glibc ENOENT */
        if (cwd == NULL) return ERR(ENOENT);
        len = kstrlen(cwd);
        /* ERANGE: "a bigger one" (0.409). With EINVAL whoever grows its
         * buffer until it fits gave up at the first try */
        if (len + 1 > size) return ERR(ERANGE);

        kstrcpy(buf, cwd, size);
    }
    return (int32_t)len;
}

/* =============================================================================
 * SYS_CHDIR (12) -- Cambia directory di lavoro
 *
 * ebx = path*
 * ============================================================================= */
int32_t sys_chdir(InterruptFrame *frame)
{
    const char *path = (const char *)FR_A1(frame);

    {
        char     abs[PERCORSO_MAX];
        VfsStat  st;
        int32_t  e = risolvi_utente(path, abs, sizeof(abs));

        if (e != 0) return e;

        /* VERIFICA AGGIUNTA (luglio 2026): prima chdir() accettava
         * qualunque stringa senza controllare nulla — `cd /inesistente`
         * "riusciva" e da quel momento ogni percorso relativo puntava
         * in un posto che non c'è. Ora si conferma che la destinazione
         * esista e sia davvero una directory.
         *
         * Il caso speciale della root non serve piu': vfs_stat() sa che
         * la radice di OGNI montaggio (sia "/" sia "/disk") esiste e non
         * ha una voce di directory da interrogare. Quel controllo, che
         * qui riguardava solo "/", avrebbe dovuto essere esteso a ogni
         * punto di montaggio — e dimenticarlo avrebbe reso `cd /disk`
         * un "non trovato". */
        {
            int r = vfs_stat_utente(abs, &st);
            if (r == ERR(EACCES) || r == ERR(ENOTDIR) || r == ERR(ELOOP)) return r;
            if (r != 0) {
                klog(LOG_DEBUG, "SYSCALL chdir('%s'): non trovato", abs);
                return ERR(ENOENT);
            }
        }
        if (!st.is_dir) {
            klog(LOG_DEBUG, "SYSCALL chdir('%s'): non e' una directory", abs);
            return ERR(ENOTDIR);
        }
        /* ! cd WANTS x ON THE FOLDER ITSELF (voce 111): until 0.354 any user
         * went into /root/privata 0700 */
        if (vfs_puo(abs, 1u) != 0) return ERR(EACCES);

        /* ! SI CAMBIA LA DIRECTORY DI QUESTO PROCESSO, non quella del
         * sistema. Prima era una variabile sola e `cd` dentro un processo
         * spostava tutti gli altri — vedi il commento su Process.cwd in
         * kernel/include/sched.h.
         *
         * Fuori da un contesto di processo non c'e' niente da cambiare:
         * ci si arriva solo prima che lo scheduler parta, dove nessuno
         * chiama chdir. */
        {
            Process *p = proc_get_current();

            if (p == NULL || p->cwdt == NULL) return ERR(ESRCH);
            /* ! SI SCRIVE DOVE PUNTA `cwdt`, che per un filo e' la directory
             * del gruppo: un `cd` dentro un filo lo vedono tutti, ed e' il
             * comportamento giusto perche' sono un programma solo. */
            kstrcpy(p->cwdt, abs, VFS_PATH_MAX);
        }
    }

    klog(LOG_DEBUG, "SYSCALL chdir('%s')", cwd_corrente());
    return 0;
}

/* =============================================================================
 * SYS_CHROOT (319, kernel 0.397) - see syscall.h
 *
 * vsftpd shuts each user in his folder (chroot_local_user) and its pre-login
 * process in an empty one, and said "500 OOPS: chroot" to every client: the
 * libc answered ENOSYS. Root only (CAP_SYS_CHROOT is root's here), on a
 * directory the caller may enter; the directory does not change, as on
 * Linux, so vsftpd's chdir(dir) + chroot(".") is what makes it a jail.
 * ============================================================================= */
int32_t sys_chroot(InterruptFrame *frame)
{
    const char *path = (const char *)FR_A1(frame);
    Process    *p = proc_get_current();
    char        abs[PERCORSO_MAX];
    VfsStat     st;
    int         r;
    char        primo;

    if (copia_da_utente(&primo, path, 1) != 0)   return ERR(EFAULT);
    if (p == NULL || p->radicet == NULL)         return ERR(ESRCH);
    if (p->uid != 0)                             return ERR(EPERM);
    if (primo == '\0')                           return ERR(ENOENT);
    if ((r = risolvi_utente(path, abs, sizeof(abs))) != 0) return r;
    r = vfs_stat_utente(abs, &st);
    if (r == ERR(EACCES)) return r;
    if (r != 0)           return ERR(ENOENT);
    if (!st.is_dir)       return ERR(ENOTDIR);
    if (vfs_puo(abs, 1u) != 0) return ERR(EACCES);
    /* "/" is kept as "": the real root, no prefix anywhere */
    kstrcpy(p->radicet, (abs[0] == '/' && abs[1] == '\0') ? "" : abs, VFS_PATH_MAX);
    klog(LOG_DEBUG, "SYSCALL chroot('%s') PID=%u", abs, p->pid);
    return 0;
}

/* =============================================================================
 * SYS_ACCESS (320, kernel 0.397) - see syscall.h and vfs_accesso
 * ============================================================================= */
/* access() of the devices open() knows by name and no disk has: 1 = not one
 * of them. ! 0.397 went straight to the VFS, and /dev/urandom "did not
 * exist" while open() was reading it. */
static int32_t accesso_dispositivo(const char *abs, uint32_t modo)
{
    Process *p = proc_get_current();
    int32_t  n = dev_pty_nome(abs);
    uint32_t u = 0, g = 0, m = 0666u, bit;

    if (n >= 0) {
        if (pty_stato((uint32_t)n, &u, &g, &m) != 0) return ERR(ENOENT);
    } else if (n != -1 && dev_speciale(abs) < 0 && !nome_e(abs, "/dev/tty")) return 1;

    if (p == NULL || p->uid == 0) bit = 6u;          /* root: no x to be had */
    else if (p->uid == u)         bit = (m >> 6) & 7u;
    else if (gruppi_dentro(p, g)) bit = (m >> 3) & 7u;
    else                          bit = m & 7u;
    return (bit & modo) == modo ? 0 : ERR(EACCES);
}

int32_t sys_access(InterruptFrame *frame)
{
    const char *path = (const char *)FR_A1(frame);
    uint32_t    modo = (uint32_t)FR_A2(frame);
    char        abs[PERCORSO_MAX], primo;
    int32_t     r;

    if (copia_da_utente(&primo, path, 1) != 0)   return ERR(EFAULT);
    if (modo & ~7u)                              return ERR(EINVAL);
    if (primo == '\0')                           return ERR(ENOENT);
    if ((r = risolvi_utente(path, abs, sizeof(abs))) != 0) return r;
    {
        r = accesso_dispositivo(abs, modo);

        if (r != 1) return r;
    }
    return vfs_accesso(abs, modo);
}

static void stat_da_vfs(const VfsStat *vs, Stat *st);

/* (0.318) A character device in Stat: attribute 0x40 (FAT's "device" bit,
 * never set on a disk), the identity in st_ident: 0 /dev/null, 1 /dev/ptmx,
 * 0x100 + (N << 1) the slave of pair N, 0x101 + (N << 1) its master. The
 * libc makes it S_IFCHR, with st_rdev = st_ino = that identity. */
#define STAT_ATTR_DISPOSITIVO  0x40
#define STAT_S_IFCHR  0020000u
#define STAT_S_IFDIR  0040000u
#define STAT_S_IFIFO  0010000u
#define STAT_S_IFSOCK 0140000u
#define STAT_S_IFREG  0100000u
#define STAT_S_IFMT   0170000u

static void stat_dispositivo(Stat *st, uint32_t ident)
{
    uint8_t *p = (uint8_t *)st;
    uint32_t i;

    for (i = 0; i < sizeof(Stat); i++) p[i] = 0;
    st->st_ident = 0xFFF00000u | ident;
    st->st_attr  = STAT_ATTR_DISPOSITIVO;
    st->st_mode  = STAT_S_IFCHR | 0620u;
    st->st_nlink = 1;
}

/* A pipe or a socket: no disk under it, one link, owned by who asks */
static void stat_flusso(Stat *st, uint32_t ident, uint32_t modo)
{
    uint8_t *p = (uint8_t *)st;
    uint32_t i;
    Process *proc = proc_get_current();

    for (i = 0; i < sizeof(Stat); i++) p[i] = 0;
    st->st_ident = 0xFF000000u | ident;
    st->st_mode  = modo;
    st->st_nlink = 1;
    if (proc) { st->st_uid = proc->uid; st->st_gid = proc->gid; }
}

/* SYS_STAT_VECCHIA, SYS_FSTAT_VECCHIA (106, 108): the 14-byte Stat of
 * 0.338 and before. A program that still calls them was linked to the old
 * libc: it gets ENOSYS and the log says who, once per program. */
int32_t sys_stat_vecchia(InterruptFrame *frame)
{
    static uint32_t ultimo_pid;
    Process        *p = proc_get_current();

    (void)frame;
    if (p != NULL && p->tgid != ultimo_pid) {
        ultimo_pid = p->tgid;
        klog(LOG_WARN, "SYSCALL: '%s' (PID %u) usa lo stat di prima della 0.339: va ricollegato alla libc nuova",
             p->name, p->tgid);
    }
    return ERR(ENOSYS);
}

/* =============================================================================
 * SYS_STAT (106) -- Informazioni su un file
 *
 * ebx = path*
 * ecx = stat*  (buffer Stat utente)
 * ============================================================================= */
static int32_t stat_assoluto(const char *abs, Stat *st);

int32_t sys_stat(InterruptFrame *frame)
{
    const char *path = (const char *)FR_A1(frame);
    Stat       *st   = (Stat *)FR_A2(frame);
    char        abs[PERCORSO_MAX];
    int32_t     r;

    if (!syscall_verify_scrivi(st, sizeof(Stat)))   return ERR(EFAULT);

    if ((r = risolvi_utente(path, abs, sizeof(abs))) != 0) return r;
    return stat_assoluto(abs, st);
}

/* stat of an absolute path into st, a kernel buffer or a checked one of
 * the user: sys_stat, sys_statat (0.395) */
static int32_t stat_assoluto(const char *abs, Stat *st)
{
    VfsStat vs;
    int32_t r;

    /* (0.318) the devices with a name: /dev/null, /dev/ptmx, /dev/pts/N
     * exist for stat too, as character devices (stat_dispositivo) - glibc's
     * ptsname and many terminals check the name before opening it */
    {
        int32_t n = dev_pty_nome(abs);

        if (dev_speciale(abs) >= 0) {
            stat_dispositivo(st, dev_speciale(abs) ? 0x10u + (uint32_t)dev_speciale(abs) : 0u);
            st->st_mode = STAT_S_IFCHR | 0666u;
            return 0;
        }
        if (nome_e(abs, "/dev/tty")) {      /* 0.389: Linux's 5,0 */
            stat_dispositivo(st, 0x20u);
            st->st_mode = STAT_S_IFCHR | 0666u;
            return 0;
        }
        if (n == -1) { stat_dispositivo(st, 1); return 0; }
        if (n >= 0) {
            uint32_t u, g, m;

            if (pty_stato((uint32_t)n, &u, &g, &m) != 0) return ERR(ENOENT);
            stat_dispositivo(st, 0x100u + ((uint32_t)n << 1));
            st->st_uid  = u;               /* (0.367) the truth, not 0:0 */
            st->st_gid  = g;
            st->st_mode = STAT_S_IFCHR | m;
            return 0;
        }
    }

    r = vfs_stat_utente(abs, &vs);
    if (r != 0) return r;

    stat_da_vfs(&vs, st);
    klog(LOG_DEBUG, "SYSCALL stat('%s') -> %u byte%s", abs, (uint32_t)vs.dimensione,
         vs.is_dir ? " (directory)" : "");
    return 0;
}

/* Riempie la Stat dell'utente da quello che dice il VFS. La usano stat e
 * fstat: i due devono dare gli STESSI campi per lo stesso file, o chi li
 * confronta vede due file (vedi sys_fstat). */
static void stat_da_vfs(const VfsStat *vs, Stat *st)
{
    /* I campi di Stat hanno i nomi di FAT12 perche' li' e' nata, ma il
     * dato arriva dal VFS e vale su qualunque filesystem montato.
     *
     * ! QUI st_first_clus RESTAVA 0 «per non inventare un numero», e la
     * motivazione si e' rivelata sbagliata al primo programma che quel
     * numero l'ha letto davvero: il ragionamento per esteso, e cosa e'
     * costato, stanno sopra stat_interno() in kernel/fs/vfs.c. Adesso e'
     * st_ident e il VFS lo compone per tutti i filesystem.
     *
     * Gli attributi usano le convenzioni FAT (0x10 directory, 0x01 sola
     * lettura) perche' sono quelle che i programmi gia' interpretano. */
    uint8_t *p = (uint8_t *)st;
    uint32_t i, tipo;

    for (i = 0; i < sizeof(Stat); i++) p[i] = 0;
    st->st_size       = vs->dimensione;
    st->st_ident      = vs->ident;
    st->st_attr       = (uint16_t)((vs->is_dir       ? 0x10 : 0x00) |
                                   (vs->sola_lettura ? 0x01 : 0x00));
    /* Zero still means «this volume does not keep it». */
    st->st_mtime      = vs->mtime;
    st->st_atime      = vs->atime;
    st->st_ctime      = vs->ctime;
    st->st_nlink      = vs->nlink ? vs->nlink : 1u;
    st->st_uid        = vs->uid;
    st->st_gid        = vs->gid;

    /* (0.339) The mode the volume keeps (ext2 i_mode with its type, procfs
     * without), else the one EX-OS has always shown for volumes without
     * owners (FAT, ISO 9660, roots): 0755 a directory, 0555 read-only,
     * 0644 the rest - the libc built it from the attributes until 0.338. */
    tipo = vs->is_dir ? STAT_S_IFDIR : STAT_S_IFREG;
    if (vs->modo & STAT_S_IFMT) st->st_mode = vs->modo;
    else if (vs->modo != 0)     st->st_mode = tipo | (vs->modo & 07777u);
    else if (vs->is_dir)        st->st_mode = tipo | 0755u;
    else if (vs->sola_lettura)  st->st_mode = tipo | 0555u;
    else                        st->st_mode = tipo | 0644u;
}

/* =============================================================================
 * SYS_FSTAT (108) -- Informazioni su un file APERTO
 *
 * ebx = fd
 * ecx = stat*  (buffer Stat utente, lo stesso di SYS_STAT)
 *
 * Solo per i file (FD_FILE); per il resto (console, pipe) risponde ENOSYS
 * e la libc fa da se', come faceva prima che questa syscall ci fosse.
 *
 * ! C'E' PERCHE' fstat() DAVA st_ino = 0 e stat() l'identita' vera. SQLite
 * (e con lui il database delle chiavi di NSS) apre un file, ne prende
 * l'identita' con fstat, e prima di ogni scrittura controlla con stat sul
 * percorso che sia ancora lo stesso file: con 0 contro un numero vero
 * concludeva che il file era stato spostato e rifiutava di scriverci
 * («attempt to write a readonly database», SQLITE_READONLY_DBMOVED). E con
 * tutti i file aperti a identita' 0, i suoi lock li credeva di un file solo.
 * ============================================================================= */
static int32_t stat_fd(Process *proc, int32_t fd, Stat *st);

int32_t sys_fstat(InterruptFrame *frame)
{
    Stat *st = (Stat *)FR_A2(frame);

    if (!syscall_verify_scrivi(st, sizeof(Stat)))  return ERR(EFAULT);
    return stat_fd(proc_get_current(), (int32_t)FR_A1(frame), st);
}

/* fstat into st: sys_fstat, sys_statat with AT_EMPTY_PATH (0.395) */
static int32_t stat_fd(Process *proc, int32_t fd, Stat *st)
{
    VfsStat  vs;
    int32_t  r;

    if (fd < 0 || fd >= FD_N(proc))             return ERR(EBADF);
    if (FDV(proc, fd).type == FD_UNUSED)        return ERR(EBADF);
    /* (0.318) a pty and /dev/null are character devices, as for stat */
    if (FDV(proc, fd).type == FD_PTY_S || FDV(proc, fd).type == FD_PTY_M) {
        uint32_t u, g, m;

        stat_dispositivo(st, 0x100u + (FDV(proc, fd).inode << 1) +
                             (FDV(proc, fd).type == FD_PTY_M ? 1u : 0u));
        if (FDV(proc, fd).type == FD_PTY_S &&
            pty_stato(FDV(proc, fd).inode, &u, &g, &m) == 0) {
            st->st_uid  = u;
            st->st_gid  = g;
            st->st_mode = STAT_S_IFCHR | m;
        }
        return 0;
    }
    /* (0.389, voce 173) a console is a character device, as on Linux (it
     * said ENOSYS); /dev/tty opened on one is /dev/tty */
    if (FDV(proc, fd).type == FD_STDIN || FDV(proc, fd).type == FD_STDOUT ||
        FDV(proc, fd).type == FD_STDERR || FDV(proc, fd).type == FD_TTY) {
        stat_dispositivo(st, FDV(proc, fd).type == FD_TTY ? 0x20u : 0x40u + proc->console);
        return 0;
    }
    if (FDV(proc, fd).type == FD_NULL) {
        stat_dispositivo(st, FDV(proc, fd).inode ? 0x10u + FDV(proc, fd).inode : 0u);
        st->st_mode = STAT_S_IFCHR | 0666u;
        return 0;
    }
    /* (0.358) a pipe is S_IFIFO, an end of a unix pair S_IFSOCK: until 0.357
     * ENOSYS, and a program that checks what it was handed (Gecko's IPC
     * does, for its channel) took it for broken */
    /* (0.388) a FIFO opened read-write is an FD_UNIX end with one pipe both ways */
    if (FDV(proc, fd).type == FD_PIPE_R || FDV(proc, fd).type == FD_PIPE_W ||
        (FDV(proc, fd).type == FD_UNIX && FDV(proc, fd).inode == FDV(proc, fd).inode2)) {
        stat_flusso(st, 0x200000u + FDV(proc, fd).inode, STAT_S_IFIFO | 0600u);
        return 0;
    }
    if (FDV(proc, fd).type == FD_UNIX) {
        stat_flusso(st, 0x400000u + FDV(proc, fd).inode, STAT_S_IFSOCK | 0777u);
        return 0;
    }
    if (FDV(proc, fd).type == FD_UNIX_PRESA) {          /* 0.382 */
        stat_flusso(st, 0x500000u + FDV(proc, fd).inode, STAT_S_IFSOCK | 0777u);
        return 0;
    }
    if (FDV(proc, fd).type == FD_EVENTFD) {    /* 0.386: Linux's anon inode, mode 0600 */
        stat_flusso(st, 0x700000u + FDV(proc, fd).inode, 0600u);
        return 0;
    }
    if (FDV(proc, fd).type == FD_SHM) {         /* a regular file of memory */
        stat_flusso(st, 0x600000u + FDV(proc, fd).inode, 0100000u | 0600u);
        st->st_size = shmfd_byte((int)FDV(proc, fd).inode);
        st->st_attr = STAT_ATTR_SHM;
        return 0;
    }
    if (FDV(proc, fd).type != FD_FILE)          return ERR(ENOSYS);

    r = vfs_fstat((int)FDV(proc, fd).inode, &vs);
    if (r != 0) return r;

    stat_da_vfs(&vs, st);
    return 0;
}

/* =============================================================================
 * SYS_STATAT (317, kernel 0.395, D57) -- stat into the libc's own struct stat
 *
 * ebx = dirfd, ecx = path, edx = struct stat*, esi = flags, edi = the size
 * of the struct, which says its layout (see SYS_STATAT in syscall.h).
 *
 * ! WHY THE KERNEL WRITES THE LIBC'S STRUCT: until 0.394 the libc asked for
 * the 56-byte Stat and moved the fields itself. A seccomp broker (Firefox's
 * sandbox, D42 step 4) answers a trapped stat on its own and writes a
 * struct stat into the buffer of the call - which was the libc's private
 * Stat: every field in the wrong place, a size where the mode should be.
 * Now the buffer of the call is the caller's struct stat, as on Linux.
 * ============================================================================= */
#define STATAT_NOFOLLOW  0x100u
#define STATAT_NOAUTO    0x800u
#define STATAT_VUOTO     0x1000u

static void metti_le(uint8_t *b, uint32_t o, uint64_t v, uint32_t n)
{
    uint32_t i;

    for (i = 0; i < n; i++) b[o + i] = (uint8_t)(v >> (8u * i));
}

/* Stat -> struct stat of exos_stat.h. Per layout: the offsets of st_size,
 * st_blksize, st_blocks, st_atime, st_mtime, st_ctime, st_rdev, st_atim,
 * st_mtim, st_ctim (st_dev..st_gid are 0..20 in all three). Measured with
 * offsetof on the libc's headers, 21/12/2026. */
static int32_t stat_in_libc(const Stat *g, void *utente, uint32_t dim)
{
    static const uint8_t pos[3][10] = {
        { 24, 28, 32, 36, 44, 52, 60, 64, 76,  88 },    /* 100: stat, 32 bit */
        { 24, 32, 36, 40, 48, 56, 64, 68, 80,  92 },    /* 104: stat64, 32 bit */
        { 24, 32, 36, 40, 48, 56, 64, 72, 88, 104 },    /* 120: stat, 64 bit */
    };
    uint8_t        b[120];
    const uint8_t *o;
    uint32_t       k, i;
    int64_t        t[3];

    if (dim == 100) k = 0; else if (dim == 104) k = 1; else if (dim == 120) k = 2;
    else return ERR(EINVAL);
    /* (0.408) a 32-bit off_t past 4 GB: POSIX's answer, not the low half */
    if (k == 0 && g->st_size > 0xFFFFFFFFull) return ERR(EOVERFLOW);
    o = pos[k];
    for (i = 0; i < sizeof(b); i++) b[i] = 0;
    /* st_dev 0: the volume is already inside st_ident (stat_interno) */
    metti_le(b, 4,  g->st_ident, 4);
    metti_le(b, 8,  g->st_mode, 4);
    metti_le(b, 12, g->st_nlink ? g->st_nlink : 1u, 4);
    metti_le(b, 16, g->st_uid, 4);
    metti_le(b, 20, g->st_gid, 4);
    metti_le(b, o[0], g->st_size, k ? 8u : 4u);
    metti_le(b, o[1], 512u, 4);                        /* the sector, as the libc did */
    metti_le(b, o[2], (g->st_size + 511u) >> 9, 4);
    t[0] = g->st_atime; t[1] = g->st_mtime; t[2] = g->st_ctime;
    for (i = 0; i < 3; i++) {
        metti_le(b, o[3 + i], (uint64_t)t[i], 8);
        metti_le(b, o[7 + i], (uint64_t)t[i], 8);     /* tv_sec; tv_nsec stays 0 */
    }
    metti_le(b, o[6], (g->st_attr & STAT_ATTR_DISPOSITIVO) ? g->st_ident : 0u, 4);
    for (i = 0; i < dim; i++) ((uint8_t *)utente)[i] = b[i];
    return 0;
}

/* lstat of an absolute path: the link itself; devices have none */
static int32_t lstat_assoluto(const char *abs, Stat *st)
{
    VfsStat vs;
    int32_t r;

    if (dev_speciale(abs) >= 0 || dev_pty_nome(abs) != -2 || nome_e(abs, "/dev/tty"))
        return stat_assoluto(abs, st);
    r = vfs_lstat_utente(abs, &vs);
    if (r != 0) return r;
    stat_da_vfs(&vs, st);
    return 0;
}

/* (dirfd, path) -> the absolute path openat would open. The directory's
 * path is the kernel's (vfs_percorso_h): until 0.394 only the libc of the
 * ported programs remembered it, at open (dirfd_dopo_open). */
static int32_t percorso_at(int32_t dirfd, const char *path, char *abs, uint32_t max)
{
    Process *proc = proc_get_current();
    VfsStat  vs;
    char    *base, primo;
    uint32_t lb;
    int32_t  r;

    /* `path` is the program's (risolvi_utente says why it is read once) */
    if (copia_da_utente(&primo, path, 1) != 0) return ERR(EFAULT);
    if (primo == '/' || dirfd == -100) return risolvi_utente(path, abs, max);
    if (dirfd < 0 || dirfd >= FD_N(proc) || FDV(proc, dirfd).type == FD_UNUSED) return ERR(EBADF);
    if (FDV(proc, dirfd).type != FD_FILE) return ERR(ENOTDIR);
    r = vfs_fstat((int)FDV(proc, dirfd).inode, &vs);
    if (r != 0) return r;
    if (!vs.is_dir) return ERR(ENOTDIR);
    if ((base = vfs_percorso_h((int)FDV(proc, dirfd).inode)) == NULL) return ERR(ENOENT);
    lb = kstrlen(base);
    if (lb + 2u > max) { kfree(base); return ERR(ENAMETOOLONG); }
    /* ! a REAL path already (vfs_percorso_h): resolve_path would put the
     * chroot's root in front of it a second time (0.397) */
    kstrcpy(abs, base, max);
    kfree(base);
    if (lb == 0 || abs[lb - 1] != '/') abs[lb++] = '/';
    r = stringa_da_utente(abs + lb, path, max - lb);
    if (r < 0) return r;
    {
        uint32_t coda;

        if ((r = percorso_coda(abs + lb, &coda)) != 0) return r;
        path_normalizza_in(abs, radice_corrente());
        return percorso_cartella(abs, coda);
    }
}

int32_t sys_statat(InterruptFrame *frame)
{
    int32_t     dirfd = (int32_t)FR_A1(frame);
    const char *path  = (const char *)FR_A2(frame);
    void       *ust   = (void *)FR_A3(frame);
    uint32_t    fl    = (uint32_t)FR_A4(frame);
    uint32_t    dim   = (uint32_t)FR_A5(frame);
    char        abs[PERCORSO_MAX], primo;
    Stat        g;
    int32_t     r;

    if (dim != 100 && dim != 104 && dim != 120)                  return ERR(EINVAL);
    if (fl & ~(STATAT_NOFOLLOW | STATAT_NOAUTO | STATAT_VUOTO)) return ERR(EINVAL);
    if (!syscall_verify_scrivi(ust, dim))                           return ERR(EFAULT);
    if (copia_da_utente(&primo, path, 1) != 0)                   return ERR(EFAULT);

    if (primo == '\0') {
        if (!(fl & STATAT_VUOTO)) return ERR(ENOENT);
        if (dirfd == -100) {
            if (resolve_path(".", abs, sizeof(abs)) != 0) return ERR(ENAMETOOLONG);
            r = stat_assoluto(abs, &g);
        } else {
            r = stat_fd(proc_get_current(), dirfd, &g);
        }
    } else {
        r = percorso_at(dirfd, path, abs, sizeof(abs));
        if (r == 0) r = (fl & STATAT_NOFOLLOW) ? lstat_assoluto(abs, &g) : stat_assoluto(abs, &g);
    }
    if (r != 0) return r;
    return stat_in_libc(&g, ust, dim);
}

/* =============================================================================
 * SYS_GETDENTS64 (318, kernel 0.395, D57) -- the entries of an open directory
 *
 * ebx = fd, ecx = buffer, edx = its bytes -> bytes written, 0 at the end.
 * Linux's struct linux_dirent64 { u64 d_ino; s64 d_off; u16 d_reclen;
 * u8 d_type; char d_name[]; }, each record 8-aligned. The position is the
 * index of the next entry, in the open description (VfsFile.posiz): dup
 * and fork share it, lseek(fd, 0, SEEK_SET) rewinds. readdir of the libc
 * reads here; a seccomp broker sees Linux's own call.
 * ============================================================================= */
#define GETDENTS_LOTTO 16     /* entries per vfs_readdir, as sys_readdir */

int32_t sys_getdents64(InterruptFrame *frame)
{
    int32_t       fd   = (int32_t)FR_A1(frame);
    uint8_t      *buf  = (uint8_t *)FR_A2(frame);
    uint32_t      n    = (uint32_t)FR_A3(frame);
    Process      *proc = proc_get_current();
    VfsDirEntry  *v;
    VfsPosizione *pz;
    VfsStat       vs;
    char         *abs;
    uint32_t      fatto = 0, pos, cnt, i;
    int32_t       r;
    int           h, mio, fine = 0, stretto = 0;

    if (fd < 0 || fd >= FD_N(proc) || FDV(proc, fd).type == FD_UNUSED) return ERR(EBADF);
    if (FDV(proc, fd).type != FD_FILE) return ERR(ENOTDIR);
    if (!syscall_verify_scrivi(buf, n))   return ERR(EFAULT);
    h = (int)FDV(proc, fd).inode;
    if ((r = vfs_fstat(h, &vs)) != 0)  return r;
    if (!vs.is_dir)                    return ERR(ENOTDIR);
    if ((abs = vfs_percorso_h(h)) == NULL) return 0;     /* removed while open: empty, as Linux */
    v = (VfsDirEntry *)kmalloc(sizeof(VfsDirEntry) * GETDENTS_LOTTO);
    if (v == NULL) { kfree(abs); return ERR(ENOMEM); }

    pz  = vfs_posizione(h);
    mio = fd_posizione_prendi(&FDV(proc, fd));
    pos = pz ? pz->pos : 0;
    r   = 0;
    while (!fine) {
        r = vfs_readdir(abs, v, GETDENTS_LOTTO, &cnt, pos);
        if (r != 0) break;
        for (i = 0; i < cnt; i++) {
            uint32_t l   = kstrlen(v[i].nome);
            uint32_t rec = (19u + l + 1u + 7u) & ~7u, k;
            uint8_t *d   = buf + fatto;

            if (fatto + rec > n) { fine = 1; stretto = (fatto == 0); break; }
            metti_le(d, 0, v[i].ident, 8);
            metti_le(d, 8, pos + 1u, 8);
            metti_le(d, 16, rec, 2);
            d[18] = v[i].collegamento ? 10u : v[i].is_dir ? 4u : 8u;   /* DT_LNK, DT_DIR, DT_REG */
            for (k = 0; k < l; k++) d[19 + k] = (uint8_t)v[i].nome[k];
            for (k = 19 + l; k < rec; k++) d[k] = 0;
            fatto += rec;
            pos++;
        }
        if (cnt < GETDENTS_LOTTO) fine = 1;
    }
    if (pz) pz->pos = pos;
    fd_posizione_lascia(&FDV(proc, fd), mio);
    kfree(v);
    kfree(abs);
    if (fatto > 0) return (int32_t)fatto;
    if (stretto)   return ERR(EINVAL);
    if (r == ERR(EACCES)) return r;
    return r != 0 ? ERR(ENOENT) : 0;
}

/* =============================================================================
 * SYS_LSEEK (19) -- Sposta la posizione in un file
 *
 * ebx = fd
 * ecx = offset
 * edx = whence (0=SEEK_SET, 1=SEEK_CUR, 2=SEEK_END)
 * ============================================================================= */
/* SYS_FTRUNCATE (109, kernel 0.233): ebx = fd, ecx = la misura nuova.
 * SQLite tronca i suoi file (giornale, WAL) per descrittore, e Firefox ne
 * apre una dozzina. */
static int32_t tronca_fd(int32_t fd, uint64_t dim)
{
    Process *proc = proc_get_current();

    if (fd < 0 || fd >= FD_N(proc))             return ERR(EBADF);
    if (FDV(proc, fd).type == FD_UNUSED)        return ERR(EBADF);
    if ((int64_t)dim < 0)                       return ERR(EINVAL);
    if (FDV(proc, fd).type == FD_SHM) {         /* memory: its size (0.358) */
        if ((FDV(proc, fd).flags & 3u) == O_RDONLY) return ERR(EINVAL);
        if (dim > 0xFFFFFFFFull) return ERR(EFBIG);
        return shmfd_misura((int)FDV(proc, fd).inode, (uint32_t)dim);
    }
    if (FDV(proc, fd).type != FD_FILE)          return ERR(EINVAL);
    if ((FDV(proc, fd).flags & 3u) == O_RDONLY) return ERR(EINVAL);   /* POSIX: EINVAL or EBADF */
    if (dim > proc->fdt->fsize) {               /* growing past it; cutting is always allowed */
        VfsStat vs;

        if (vfs_fstat((int)FDV(proc, fd).inode, &vs) == 0 && dim > vs.dimensione) return limite_supera(proc);
    }
    return (int32_t)vfs_ftruncate((int)FDV(proc, fd).inode, dim);
}

int32_t sys_ftruncate(InterruptFrame *frame)
{ return tronca_fd((int32_t)FR_A1(frame), (uint32_t)FR_A2(frame)); }

/* The new position in *esito, 64 bits (0.408). `tetto`: the highest the
 * caller can hear of, EOVERFLOW above it and the file does not move. */
static int32_t lseek_dentro(Process *proc, int32_t fd, int64_t offset, uint32_t whence,
                            int64_t tetto, int64_t *esito)
{
    int64_t base, nuova;

    if (fd < 0 || fd >= FD_N(proc))      return ERR(EBADF);
    if (FDV(proc, fd).type == FD_UNUSED) return ERR(EBADF);
    if (FDV(proc, fd).type != FD_FILE && FDV(proc, fd).type != FD_SHM) return ERR(ESPIPE);

    switch (whence) {
        case 0: /* SEEK_SET */
            base = 0;
            break;
        case 1: /* SEEK_CUR */
            base = (int64_t)*fd_pos(&FDV(proc, fd));
            break;
        case 2: {
            /* SEEK_END: the VFS knows the size, on every volume. It is how
             * every program measures a file before reading it. */
            VfsStat vs;
            int32_t r = 0;

            if (FDV(proc, fd).type == FD_SHM) vs.dimensione = shmfd_byte((int)FDV(proc, fd).inode);
            else r = vfs_fstat((int)FDV(proc, fd).inode, &vs);
            if (r != 0) return r;
            base = (int64_t)vs.dimensione;
            break;
        }
        case 3:         /* SEEK_DATA */
        case 4: {       /* SEEK_HOLE (0.409, listabug K11) */
            uint64_t dove = 0;
            int32_t  r;

            if (offset < 0) return ERR(ENXIO);
            if (FDV(proc, fd).type == FD_SHM) {
                dove = shmfd_byte((int)FDV(proc, fd).inode);
                if ((uint64_t)offset >= dove) return ERR(ENXIO);
                if (whence == 3) dove = (uint64_t)offset;
            } else if ((r = vfs_cerca_buco((int)FDV(proc, fd).inode, (uint64_t)offset,
                                           whence == 4, &dove)) != 0) return r;
            base = (int64_t)dove;
            offset = 0;
            break;
        }
        default:
            return ERR(EINVAL);
    }

    /* base is never negative: only the sum can pass the top */
    if (offset > 0 && base > 0x7FFFFFFFFFFFFFFFll - offset) return ERR(EOVERFLOW);
    nuova = base + offset;
    if (nuova < 0)     return ERR(EINVAL);
    if (nuova > tetto) return ERR(EOVERFLOW);
    *fd_pos(&FDV(proc, fd)) = (uint64_t)nuova;
    *esito = nuova;
    return 0;
}

/* SEEK_CUR and SEEK_END read the position and write it back: under the
 * position lock, like read and write (see fd_posizione_prendi). */
static int32_t lseek_chiuso(int32_t fd, int64_t offset, uint32_t whence, int64_t tetto, int64_t *esito)
{
    Process *proc = proc_get_current();
    int32_t  r;
    int      mio;

    if (fd < 0 || fd >= FD_N(proc) || FDV(proc, fd).type != FD_FILE)
        return lseek_dentro(proc, fd, offset, whence, tetto, esito);
    mio = fd_posizione_prendi(&FDV(proc, fd));
    r = lseek_dentro(proc, fd, offset, whence, tetto, esito);
    fd_posizione_lascia(&FDV(proc, fd), mio);
    return r;
}

int32_t sys_lseek(InterruptFrame *frame)
{
    int64_t dove = 0;
    int32_t r = lseek_chiuso((int32_t)FR_A1(frame), (int32_t)FR_A2(frame), FR_A3(frame),
                             0x7FFFFFFFll, &dove);

    return r != 0 ? r : (int32_t)dove;
}

/* A 64-bit value in two registers at 32 bit, in one at 64 (syscall.h) */
#if defined(__x86_64__)
#define COPPIA(bassa, alta) ((uint64_t)(bassa))
#else
#define COPPIA(bassa, alta) (((uint64_t)(uint32_t)(alta) << 32) | (uint32_t)(bassa))
#endif

int32_t sys_llseek(InterruptFrame *frame)
{
#if defined(__x86_64__)
    int64_t  offset = (int64_t)FR_A2(frame);
    uint32_t whence = (uint32_t)FR_A3(frame);
#else
    int64_t  offset = (int64_t)COPPIA(FR_A3(frame), FR_A2(frame));
    uint32_t whence = (uint32_t)FR_A5(frame);
#endif
    int64_t *a = (int64_t *)FR_A4(frame), dove = 0;
    int32_t  r;

    if (!syscall_verify_scrivi(a, sizeof(*a))) return ERR(EFAULT);
    r = lseek_chiuso((int32_t)FR_A1(frame), offset, whence, 0x7FFFFFFFFFFFFFFFll, &dove);
    if (r == 0) *a = dove;
    return r;
}

/* =============================================================================
 * SYS_PREAD (8) / SYS_PWRITE (9) — at a position, without moving the file's
 * (24 October 2026)
 *
 * ebx = fd, ecx = buffer, edx = bytes, esi = position. Return the bytes, or
 * a negative error. Only files (ESPIPE otherwise, as POSIX says).
 *
 * ! UNTIL TODAY THE LIBC MADE pread OUT OF lseek + read + lseek, and the
 * position is the GROUP's: two threads of one program reading the same
 * descriptor at the same time read each other's place. On the CQ60 Firefox's
 * fonts came back as «Unable to load glyph: 20» (bytes from elsewhere in the
 * file: no text on the screen), and logins.db as «file is not a database»;
 * and it is the «wrong read once in fifteen» of 19 October. Here the
 * position is not touched at all: vfs_read takes it as an argument.
 * ============================================================================= */
static int32_t a_posizione(InterruptFrame *frame, uint64_t pos, int scrivi)
{
    int32_t   fd    = (int32_t)FR_A1(frame);
    void     *buf   = (void *)FR_A2(frame);
    uint32_t  count = UT_CONTO(FR_A3(frame));
    Process  *proc  = proc_get_current();

    if ((int64_t)pos < 0)                     return ERR(EINVAL);
    if (fd < 0 || fd >= FD_N(proc))          return ERR(EBADF);
    if (!conto_utente(buf, &count, !scrivi))  return ERR(EFAULT);
    if (FDV(proc, fd).type == FD_UNUSED)     return ERR(EBADF);
    if (FDV(proc, fd).type != FD_FILE && FDV(proc, fd).type != FD_SHM) return ERR(ESPIPE);
    if ((FDV(proc, fd).flags & 3u) == (scrivi ? O_RDONLY : O_WRONLY)) return ERR(EBADF);
    if (FDV(proc, fd).type == FD_SHM)        /* memfd (D45) */
        return shm_a(FDV(proc, fd).inode, pos, buf, count, scrivi);

    if (scrivi) {
        int32_t e = limite_file(proc, pos, &count);

        if (e != 0) return e;
    }
    vm_precarica_utente(IN_NUMERO(buf), count);
    return scrivi ? vfs_write((int)FDV(proc, fd).inode, buf, count, pos)
                  : vfs_read((int)FDV(proc, fd).inode, buf, count, pos);
}

/* =============================================================================
 * SYS_VLEGGI (330), SYS_VSCRIVI (331): readv, writev, preadv, pwritev (0.409,
 * listabug L4)
 *
 * ebx = fd, ecx = the pieces {base, len}, edx = how many (0..1024), esi and
 * edi = the position, low and high half; both ~0 = the file's own.
 *
 * ! ONE writev IS ONE WRITE. The libc did one write per piece: four processes
 * appending lines to one log cut each other's in half. Here a file's pieces
 * go under one turn of the VFS lock (vfs_scrivi_pezzi), nothing copied; for
 * everything else (pipes, unix ends, ptys) they are gathered in chunks of
 * PIPE_BUF, so what POSIX calls atomic is.
 *
 * A socket of ip.drv never comes here: the libc makes a sendmsg of it, one
 * datagram.
 * ============================================================================= */
#define VETT_MAX    1024u           /* IOV_MAX */

/* the program's list, copied once, checked and cut where its memory ends.
 * *out is kmalloc'd (NULL if there is nothing to do); 0 or -errno */
static int32_t vettore_prendi(uintptr_t u, int32_t n, int scrivi_mem, VfsPezzo **out,
                              uint32_t *quanti, uint32_t *totale)
{
    VfsPezzo *v;
    uint32_t  i, k = 0, tot = 0;

    *out = NULL; *quanti = 0; *totale = 0;
    if (n < 0 || (uint32_t)n > VETT_MAX) return ERR(EINVAL);
    if (n == 0) return 0;
    v = (VfsPezzo *)kmalloc((uint32_t)n * sizeof(VfsPezzo));
    if (v == NULL) return ERR(ENOMEM);
    if (copia_da_utente(v, (const void *)u, (uintptr_t)n * sizeof(VfsPezzo)) != 0) { kfree(v); return ERR(EFAULT); }
    for (i = 0; i < (uint32_t)n; i++)           /* a length "below zero" anywhere */
        if (v[i].n > (uintptr_t)-1 / 2) { kfree(v); return ERR(EINVAL); }
    for (i = 0; i < (uint32_t)n; i++) {
        uint32_t q = UT_CONTO(v[i].n), c;

        if (q > UT_CONTO_MAX - tot) q = UT_CONTO_MAX - tot;
        if (q == 0) continue;
        c = q;
        if (!conto_utente((const void *)v[i].p, &c, scrivi_mem)) {
            if (tot == 0) { kfree(v); return ERR(EFAULT); }
            break;
        }
        v[k].p = v[i].p;
        v[k].n = c;
        k++;
        tot += c;
        if (c < q) break;
    }
    if (k == 0) { kfree(v); return 0; }
    *out = v; *quanti = k; *totale = tot;
    return 0;
}

static int32_t vettore_file(Process *proc, int32_t fd, const VfsPezzo *v, uint32_t n,
                            uint32_t tot, int scrivi, int a_pos, uint64_t dove)
{
    FileDescriptor *d = &FDV(proc, fd);
    int             h = (int)d->inode, mio = 0;
    uint32_t        i;
    uint64_t        pos, *mia = NULL;
    int32_t         r = 0;

    if ((d->flags & 3u) == (scrivi ? O_RDONLY : O_WRONLY)) return ERR(EBADF);
    for (i = 0; i < n; i++) vm_precarica_utente(v[i].p, (uint32_t)v[i].n);
    if (!a_pos) { mio = fd_posizione_prendi(d); mia = fd_pos(d); }
    pos = a_pos ? dove : *mia;
    if (scrivi) {
        int in_fondo = !a_pos && (d->flags & O_APPEND);

        if (in_fondo || (r = limite_file(proc, pos, &tot)) == 0)
            r = vfs_scrivi_pezzi(h, v, n, tot, &pos, in_fondo, proc->fdt->fsize);
        if (r == ERR(EFBIG) && in_fondo && pos >= proc->fdt->fsize) r = limite_supera(proc);
        if (r > 0) pos += (uint32_t)r;
    } else {
        uint32_t fatto = 0;

        for (i = 0; i < n; i++) {
            r = vfs_read(h, (void *)v[i].p, (uint32_t)v[i].n, pos);
            if (r < 0) break;
            fatto += (uint32_t)r;
            pos   += (uint32_t)r;
            if ((uint32_t)r < (uint32_t)v[i].n) break;
        }
        if (r >= 0 || fatto > 0) r = (int32_t)fatto;
    }
    if (!a_pos) {
        if (r >= 0) *mia = pos;
        fd_posizione_lascia(d, mio);
    }
    return r;
}

/* not a file: through a buffer of the kernel's */
static int32_t vettore_flusso(Process *proc, int32_t fd, const VfsPezzo *v, uint32_t n,
                              uint32_t tot, int scrivi)
{
    FDType   t = FDV(proc, fd).type;
    uint32_t dim, i = 0, dentro = 0, fatto = 0;
    int32_t  r = 0;
    char    *k;

    /* A read waits ONCE, so a terminal fills the first piece and that is a
     * short read; pipes and counters go through the buffer. */
    if (!scrivi && t != FD_PIPE_R && t != FD_UNIX && t != FD_EVENTFD && t != FD_INOTIFY)
        return leggi_da(proc, fd, (char *)v[0].p, (uint32_t)v[0].n);
    dim = scrivi ? PIPE_BUF : PIPE_DIM;
    if (dim > tot) dim = tot;
    k = (char *)kmalloc(dim);
    if (k == NULL) return ERR(ENOMEM);
    if (!scrivi) {
        r = leggi_da(proc, fd, k, dim);
        for (; r > 0 && fatto < (uint32_t)r; i++) {
            uint32_t q = (uint32_t)v[i].n;

            if (q > (uint32_t)r - fatto) q = (uint32_t)r - fatto;
            if (copia_a_utente((void *)v[i].p, k + fatto, q) != 0) { r = ERR(EFAULT); break; }
            fatto += q;
        }
        kfree(k);
        return r;
    }
    while (fatto < tot) {
        uint32_t c = 0;

        while (c < dim && i < n) {
            uint32_t q = (uint32_t)v[i].n - dentro;

            if (q > dim - c) q = dim - c;
            if (copia_da_utente(k + c, (const void *)(v[i].p + dentro), q) != 0) {
                kfree(k);
                return fatto ? (int32_t)fatto : ERR(EFAULT);
            }
            c += q;
            dentro += q;
            if (dentro == (uint32_t)v[i].n) { i++; dentro = 0; }
        }
        r = scrivi_su(proc, fd, k, c);
        if (r < 0) break;
        fatto += (uint32_t)r;
        if ((uint32_t)r < c) break;
    }
    kfree(k);
    return fatto ? (int32_t)fatto : r;
}

static int32_t vettore(InterruptFrame *frame, int scrivi)
{
    Process  *proc = proc_get_current();
    int32_t   fd   = (int32_t)FR_A1(frame), r;
    uint32_t  lo   = (uint32_t)FR_A4(frame), hi = (uint32_t)FR_A5(frame), n, tot;
    int       a_pos = !(lo == 0xFFFFFFFFu && hi == 0xFFFFFFFFu);
    VfsPezzo *v;

    if (fd < 0 || fd >= FD_N(proc) || FDV(proc, fd).type == FD_UNUSED) return ERR(EBADF);
    if (a_pos && (hi & 0x80000000u)) return ERR(EINVAL);
    if (a_pos && FDV(proc, fd).type != FD_FILE) return ERR(ESPIPE);
    r = vettore_prendi((uintptr_t)FR_A2(frame), (int32_t)FR_A3(frame), !scrivi, &v, &n, &tot);
    if (v == NULL) return r;
    r = FDV(proc, fd).type == FD_FILE
        ? vettore_file(proc, fd, v, n, tot, scrivi, a_pos, ((uint64_t)hi << 32) | lo)
        : vettore_flusso(proc, fd, v, n, tot, scrivi);
    kfree(v);
    return r;
}

int32_t sys_vleggi(InterruptFrame *frame)  { return vettore(frame, 0); }
int32_t sys_vscrivi(InterruptFrame *frame) { return vettore(frame, 1); }

int32_t sys_pread(InterruptFrame *frame)  { return a_posizione(frame, (uint32_t)FR_A4(frame), 0); }
int32_t sys_pwrite(InterruptFrame *frame) { return a_posizione(frame, (uint32_t)FR_A4(frame), 1); }
int32_t sys_ftruncate64(InterruptFrame *frame)
{ return tronca_fd((int32_t)FR_A1(frame), COPPIA(FR_A2(frame), FR_A3(frame))); }
int32_t sys_pread64(InterruptFrame *frame)  { return a_posizione(frame, COPPIA(FR_A4(frame), FR_A5(frame)), 0); }
int32_t sys_pwrite64(InterruptFrame *frame) { return a_posizione(frame, COPPIA(FR_A4(frame), FR_A5(frame)), 1); }

/* =============================================================================
 * SYS_READDIR (141) -- Elenca il contenuto di una directory
 *
 * ebx = path*        (NULL, "" o "/" per la root; "/NOME" per una
 *                      subdirectory di un livello, es. "/bin")
 * ecx = DirEntry* buf (buffer utente, gia' allocato dal chiamante)
 * edx = max_entries  (capacita' del buffer, in numero di DirEntry)
 * esi = start        (indice della prima voce da restituire: permette di
 *                      percorrere a blocchi una directory piu' grande del
 *                      buffer)
 *
 * PAGINAZIONE AGGIUNTA (luglio 2026). Prima la syscall restituiva sempre
 * e solo le PRIME voci, con un tetto interno di 64 indipendente da quanto
 * chiedeva il chiamante. Il troncamento era SILENZIOSO: /bin/ls mostrava
 * una directory incompleta senza dirlo, e /bin/delete cancellava solo i
 * file corrispondenti fra i primi 64 lasciando gli altri, facendo credere
 * di aver finito. Il tetto resta (protegge lo stack del kernel), ma ora il
 * chiamante puo' continuare da dove era arrivato.
 *
 * Ritorna il numero di entry scritte in buf (>= 0), o errno negativo.
 * Wrapper sottile su vfs_readdir(): legge in un buffer kernel intermedio
 * (mai esporre puntatori interni allo userspace), poi copia nel buffer
 * utente gia' verificato.
 *
 * PASSA DAL VFS (0.132): cosi' `ls /disk` elenca il disco montato, e
 * `ls /` mostra i punti di montaggio insieme ai file del floppy.
 * ============================================================================= */
#define READDIR_MAX_BATCH 16   /* limite di sicurezza, indipendente da
                                   quanto richiesto dal chiamante */

int32_t sys_readdir(InterruptFrame *frame)
{
    const char *path        = (const char *)FR_A1(frame);
    DirEntry   *user_buf    = (DirEntry *)FR_A2(frame);
    uint32_t    max_entries = FR_A3(frame);
    uint32_t    start       = FR_A4(frame);
    char        kpath[PERCORSO_MAX];
    VfsDirEntry ventries[READDIR_MAX_BATCH];
    uint32_t    fcount, cap, i;

    if (max_entries == 0) return ERR(EINVAL);

    cap = max_entries;
    if (cap > READDIR_MAX_BATCH) cap = READDIR_MAX_BATCH;

    if (!syscall_verify_scrivi(user_buf, sizeof(DirEntry) * cap)) return ERR(EFAULT);

    /* path == NULL significa "la directory corrente". Prima finiva a
     * fat12_readdir_path(NULL), che intendeva la root: con il VFS un
     * percorso vuoto non individuerebbe alcun montaggio, quindi la cwd
     * va resa esplicita qui. */
    char primo = '\0';

    if (path && copia_da_utente(&primo, path, 1) != 0) return ERR(EFAULT);
    if (primo != '\0') {                       /* "" too: this call is ours, not POSIX's */
        int32_t e = risolvi_utente(path, kpath, sizeof(kpath));

        if (e != 0) return e;
    } else {
        if (resolve_path(".", kpath, sizeof(kpath)) != 0) return ERR(EINVAL);
    }

    {
        int r = vfs_readdir(kpath, ventries, cap, &fcount, start);
        if (r == ERR(EACCES)) return r;            /* no r on it (voce 111) */
        if (r != 0) {
            klog(LOG_DEBUG, "SYSCALL readdir('%s'): non trovata o non e' una directory", kpath);
            return ERR(ENOENT);
        }
    }

    for (i = 0; i < fcount; i++) {
        DirEntry de;
        kstrcpy(de.name, ventries[i].nome, DIRENT_NAME_MAX);
        de.size   = ventries[i].dimensione > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)ventries[i].dimensione;
        /* L'identita' del file, che diventa d_ino nella readdir() della
         * libc. Vedi DirEntry in kernel/include/syscall.h per cosa costava
         * lo zero che c'era prima. */
        de.ident  = ventries[i].ident;
        de.is_dir = ventries[i].is_dir;
        de.tipo   = ventries[i].collegamento ? DIRENT_TIPO_LINK :
                    ventries[i].is_dir ? DIRENT_TIPO_DIR : DIRENT_TIPO_FILE;
        user_buf[i] = de;
    }

    klog(LOG_DEBUG, "SYSCALL readdir('%s', da %u): %u entry",
         kpath, start, fcount);
    return (int32_t)fcount;
}

/* =============================================================================
 * SYS_GETENV (184) -- Legge una variabile della sezione [env] di kernel.cfg
 *
 * ebx = key*   (nome della variabile, stringa null-terminated)
 * ecx = buf*   (buffer utente dove copiare il valore)
 * edx = size   (dimensione del buffer)
 *
 * Ritorna la lunghezza del valore copiato (>=0), -ENOENT se la variabile
 * non esiste, -EINVAL se il buffer è troppo piccolo.
 *
 * PERCHÉ ESISTE (luglio 2026): la sezione [env] di /boot/kernel.cfg
 * veniva letta, memorizzata e perfino stampata nel log di boot, ma
 * cfg_getenv() non aveva UN SOLO chiamante in tutto il progetto. I
 * processi utente non avevano alcun modo di raggiungere quei valori, e
 * la shell si limitava a ri-hardcodare le stesse coppie chiave/valore in
 * env_init() — due copie della stessa verità, destinate a divergere al
 * primo che avesse modificato kernel.cfg aspettandosi un effetto.
 *
 * Il valore viene copiato in un buffer utente, mai esposto come
 * puntatore interno: stessa regola già seguita da sys_getcwd e
 * sys_readdir.
 * ============================================================================= */
int32_t sys_getenv(InterruptFrame *frame)
{
    const char *key  = (const char *)FR_A1(frame);
    char       *buf  = (char *)FR_A2(frame);
    uint32_t    size = FR_A3(frame);
    const char *val;
    uint32_t    len;

    if (!syscall_verify_str(key, CFG_NAME_LEN)) return ERR(EFAULT);
    if (!syscall_verify_scrivi(buf, size))          return ERR(EFAULT);
    if (size == 0)                                return ERR(EINVAL);

    val = cfg_getenv(key);
    if (val == NULL) val = cfg_get_option(key);   /* opzioni fuori da [env] */
    if (val == NULL) return ERR(ENOENT);

    len = kstrlen(val);
    if (len + 1 > size) return ERR(EINVAL);

    kstrcpy(buf, val, size);
    return (int32_t)len;
}

/* =============================================================================
 * SYS_MKDIR (39) -- Crea una directory
 *
 * ebx = path*  (assoluto o relativo alla directory corrente)
 *
 * Ritorna 0, -EEXIST se esiste già, -ENOSYS se il percorso richiederebbe
 * più di un livello di annidamento (limite del driver FAT12, vedi
 * fat12_mkdir), o un altro errore negativo.
 *
 * Il secondo argomento POSIX (mode) non esiste: FAT12 non ha permessi.
 * ============================================================================= */
int32_t sys_mkdir(InterruptFrame *frame)
{
    const char *path = (const char *)FR_A1(frame);
    char        abs[PERCORSO_MAX];
    int         r;

    {
        int32_t e_ = risolvi_utente(path, abs, sizeof(abs));

        if (e_ != 0) return e_;
    }

    {
        uint32_t m = FR_A2(frame);              /* the mode, with EXOS_MODO_DATO (0.388) */

        m = ((m & EXOS_MODO_TAG) == EXOS_MODO_DATO ? (m & 07777u) : 0777u) & ~umask_di(proc_get_current());
        r = vfs_mkdir_modo(abs, m);
    }
    klog(LOG_INFO, "SYSCALL mkdir('%s') -> %d", abs, r);

    /* fat12_mkdir usa già la convenzione degli errno negativi. */
    return (int32_t)r;
}

/* =============================================================================
 * umask (0.388): the program's, on its group leader (as the signal actions)
 * ============================================================================= */
static Process *umask_capo(Process *p)
{
    if (p != NULL && p->tgid != 0 && p->tgid != p->pid) {
        Process *c = proc_get_by_pid(p->tgid);
        if (c != NULL) return c;
    }
    return p;
}

static uint32_t umask_di(Process *p)
{
    Process *c = umask_capo(p);
    return c ? (c->umask & 0777u) : 022u;
}

int32_t sys_umask(InterruptFrame *frame)
{
    Process *c = umask_capo(proc_get_current());
    uint32_t vecchia;

    if (c == NULL) return ERR(ESRCH);
    vecchia  = c->umask & 0777u;
    c->umask = FR_A1(frame) & 0777u;
    return (int32_t)vecchia;
}

/* =============================================================================
 * SYS_RMDIR (40) -- Cancella una directory vuota
 *
 * ebx = path*  (assoluto o relativo alla directory corrente)
 *
 * Ritorna 0, oppure: -ENOENT non trovata, -ENOTDIR non è una directory,
 * -ENOTEMPTY se contiene qualcosa, -ENOSYS per percorsi annidati.
 * ============================================================================= */
int32_t sys_mknod(InterruptFrame *frame)
{
    const char *path = (const char *)FR_A1(frame);
    uint32_t    modo = FR_A2(frame);
    uint32_t    tipo = modo & 0xF000u, perm = modo & 07777u;
    char        abs[PERCORSO_MAX];
    int         r;

    {
        int32_t e_ = risolvi_utente(path, abs, sizeof(abs));

        if (e_ != 0) return e_;
    }
    if (dev_speciale(abs) >= 0) return ERR(EEXIST);
    perm &= ~umask_di(proc_get_current());      /* the kernel takes it away (0.388) */
    switch (tipo) {
    case 0x1000u:                               /* S_IFIFO */
    case 0xC000u:                               /* S_IFSOCK */
        return (int32_t)vfs_mknod(abs, tipo | perm);
    case 0x0000u:
    case 0x8000u:                               /* S_IFREG: an empty file */
        r = vfs_open_modo(abs, O_CREAT | O_EXCL | O_WRONLY, perm);
        if (r < 0) return (int32_t)r;
        vfs_close(r);
        return 0;
    case 0x2000u:                               /* S_IFCHR */
    case 0x6000u:                               /* S_IFBLK */
        return ERR(EPERM);
    default:
        return ERR(EINVAL);
    }
}

/* =============================================================================
 * SYS_XATTR (303, 0.388, D29): the twelve *xattr calls of <sys/xattr.h> in
 * one, by a request in the caller's memory (XattrChiesta: the same at 32
 * and 64 bit). Names are copied in, values through a kernel buffer of at
 * most 64 KB (Linux's XATTR_SIZE_MAX: bigger E2BIG on a set, cut to it on a
 * read). The rules are vfs_xattr's.
 * ============================================================================= */
/* XattrChiesta lives in syscall.h: seccomp's Linux view reads it too */

#define XA_DIM_MAX 65536u

int32_t sys_xattr(InterruptFrame *frame)
{
    Process      *proc = proc_get_current();
    const XattrChiesta *u = (const XattrChiesta *)FR_A1(frame);
    XattrChiesta  c;
    char          abs[PERCORSO_MAX], nome[XA_NOME_MAX + 32u];
    const char   *un;
    uint8_t      *kb;
    uint32_t      dim, i;
    int           h = -1;
    int32_t       r;

    if (proc == NULL || !syscall_verify_ptr(u, sizeof(c))) return ERR(EFAULT);
    c = *u;
    if (c.op > 3u || (c.flags & ~3u) || (c.op == 1u && c.flags == 3u)) return ERR(EINVAL);
    if (c.op == 1u && c.dim > XA_DIM_MAX) return ERR(E2BIG);
    dim = c.dim > XA_DIM_MAX ? XA_DIM_MAX : (uint32_t)c.dim;

    nome[0] = 0;
    if (c.op != 2u) {                           /* the name: 0-terminated within reach */
        un = (const char *)(uintptr_t)c.nome;
        if (!syscall_verify_ptr(un, 1)) return ERR(EFAULT);
        for (i = 0; i < sizeof(nome); i++) {
            if ((uintptr_t)(un + i) >= USER_SPACE_END) return ERR(EFAULT);
            if ((nome[i] = un[i]) == 0) break;
        }
        if (i == sizeof(nome)) return ERR(ERANGE);
    }
    if (c.fd == -1) {
        const char *path = (const char *)(uintptr_t)c.percorso;

        {
            int32_t e_ = risolvi_utente(path, abs, sizeof(abs));

            if (e_ != 0) return e_;
        }
    } else {
        if (c.fd < 0 || c.fd >= FD_N(proc) || FDV(proc, c.fd).type == FD_UNUSED) return ERR(EBADF);
        if (FDV(proc, c.fd).type != FD_FILE) return ERR(EOPNOTSUPP);   /* pipes, ttys: as Linux */
        h = (int)FDV(proc, c.fd).inode;
    }
    if (dim && !(c.op == 1u ? syscall_verify_ptr((const void *)(uintptr_t)c.buf, dim)
                            : syscall_verify_scrivi((void *)(uintptr_t)c.buf, dim))) return ERR(EFAULT);

    kb = (uint8_t *)kmalloc(dim ? dim : 1u);
    if (kb == NULL) return ERR(ENOMEM);
    if (c.op == 1u) for (i = 0; i < dim; i++) kb[i] = ((const uint8_t *)(uintptr_t)c.buf)[i];

    r = (int32_t)vfs_xattr(h < 0 ? abs : NULL, h, (int)c.segui, (int)c.op,
                           c.op == 2u ? NULL : nome, kb, dim, (int)c.flags);
    if (r > 0 && dim && (c.op == 0u || c.op == 2u))
        for (i = 0; i < (uint32_t)r; i++) ((uint8_t *)(uintptr_t)c.buf)[i] = kb[i];
    kfree(kb);
    return r;
}


int32_t sys_rmdir(InterruptFrame *frame)
{
    const char *path = (const char *)FR_A1(frame);
    char        abs[PERCORSO_MAX];
    uint32_t    coda;
    int         r;

    {
        int32_t e_ = risolvi_coda(path, abs, sizeof(abs), &coda);

        if (e_ == 0 && (coda & CODA_PUNTO)) e_ = ERR(EINVAL);       /* listabug K6 */
        if (e_ == 0 && (coda & CODA_DUE))   e_ = ERR(ENOTEMPTY);
        if (e_ == 0) e_ = percorso_cartella(abs, coda);
        if (e_ != 0) return e_;
    }

    r = vfs_rmdir(abs);
    klog(LOG_INFO, "SYSCALL rmdir('%s') -> %d", abs, r);
    return (int32_t)r;
}

/* =============================================================================
 * SYS_UNLINK (10) -- Cancella un file
 *
 * ebx = path*  (assoluto o relativo alla directory corrente)
 *
 * Ritorna 0, -ENOENT se non esiste, -EISDIR se è una directory (per
 * quelle c'è rmdir). Nessuna espansione di caratteri jolly qui: il
 * kernel cancella un nome preciso, l'espansione la fa /bin/delete
 * elencando la directory — così il programma può anche dire all'utente
 * quali file sta per togliere.
 * ============================================================================= */
int32_t sys_unlink(InterruptFrame *frame)
{
    const char *path = (const char *)FR_A1(frame);
    char        abs[PERCORSO_MAX];
    int         r;

    {
        int32_t e_ = risolvi_utente(path, abs, sizeof(abs));

        if (e_ != 0) return e_;
    }

    r = vfs_unlink(abs);
    klog(LOG_INFO, "SYSCALL unlink('%s') -> %d", abs, r);
    return (int32_t)r;
}

/* =============================================================================
 * SYS_RENAME (38) -- rinomina SENZA spostare i dati
 *
 * ebx = vecchio percorso, ecx = nuovo percorso.
 *
 * ! NON E' LA rename() DI POSIX, e le due differenze vanno sapute:
 *   - solo NELLA STESSA DIRECTORY e nello stesso montaggio (ENOSYS);
 *   - NON sostituisce la destinazione (EEXIST).
 *
 * Vedi vfs_rename in kernel/fs/vfs.c per il perche' di entrambe. La
 * garanzia che invece si da', e che serve a `install`, e' che i blocchi
 * del file non si spostano: una mappa dei settori calcolata prima della
 * rinomina vale ancora dopo.
 * ============================================================================= */
int32_t sys_rename(InterruptFrame *frame)
{
    const char *u_da = (const char *)FR_A1(frame);
    const char *u_a  = (const char *)FR_A2(frame);
    char        abs_da[PERCORSO_MAX], abs_a[PERCORSO_MAX];
    int         r;

    if ((r = risolvi_utente(u_da, abs_da, sizeof(abs_da))) != 0) return r;
    if ((r = risolvi_utente(u_a,  abs_a,  sizeof(abs_a)))  != 0) return r;

    r = vfs_rename(abs_da, abs_a);
    klog(LOG_INFO, "SYSCALL rename('%s' -> '%s') -> %d", abs_da, abs_a, r);
    return (int32_t)r;
}

/* =============================================================================
 * SYS_VERSION (185) -- Copia l'identità del sistema in un buffer utente
 *
 * ebx = buf*   (buffer utente)
 * ecx = size   (dimensione del buffer)
 *
 * Ritorna la lunghezza della stringa copiata (>=0), -EINVAL se il buffer
 * è troppo piccolo (nessuna copia parziale: o tutto o niente, così il
 * chiamante non stampa mai un'identità troncata a metà frase).
 *
 * La sorgente è `g_os_version`, la variabile globale definita in
 * kernel/version.c — unica fonte di verità per nome, versione, autore e
 * licenza. La shell la espone con i comandi `ver` e `version`.
 * ============================================================================= */
int32_t sys_version(InterruptFrame *frame)
{
    char    *buf  = (char *)FR_A1(frame);
    uint32_t size = FR_A2(frame);
    uint32_t len;

    if (!syscall_verify_scrivi(buf, size)) return ERR(EFAULT);
    if (size == 0)                       return ERR(EINVAL);

    len = kstrlen(g_os_version);
    if (len + 1 > size) return ERR(EINVAL);

    kstrcpy(buf, g_os_version, size);
    return (int32_t)len;
}

/* =============================================================================
 * SYS_UPTIME (186) -- Millisecondi trascorsi dall'avvio
 *
 * Nessun argomento. Ritorna i millisecondi come valore di ritorno.
 *
 * PERCHE' ESISTE (kernel 0.120). Prima di questa syscall un processo ring3
 * non aveva NESSUN modo di leggere l'ora: poteva solo dormire con
 * SYS_SLEEP. Un driver che deve dare una scadenza a un'attesa era quindi
 * costretto a scegliere fra due cose sbagliate:
 *
 *   - contare iterazioni, che dipende dalla velocita' della CPU — il
 *     difetto gia' corretto due volte in questo progetto (i loop di NOP
 *     dell'FDC a giugno, KBC_POLL_MAX in drivers/kbd/kbd.c);
 *   - dormire a passi, che non puo' avere granularita' migliore di un
 *     tick (10 ms a 100Hz) e che al primo tentativo mi e' costato un
 *     kbd_hw_init() da oltre 40 secondi, vedi HANDOFF sessione (d).
 *
 * Con questa syscall si puo' fare la cosa giusta: leggere l'ora, poi
 * ciclare finche' non e' passato il tempo dichiarato, cedendo la CPU nel
 * frattempo. La scadenza e' reale e la granularita' del POLLING non e'
 * piu' legata a quella del temporizzatore.
 *
 * La sorgente e' g_ticks (PIT a 100Hz, kernel/sched/sched.c), quindi la
 * risoluzione resta di 10 ms: il valore avanza a scatti di 10. E' l'ora
 * vera, non una stima — e' esattamente cio' che serviva.
 *
 * ATTENZIONE ALL'ARITMETICA NEL CHIAMANTE: il ritorno e' int32_t e i
 * millisecondi tornano a zero dopo ~24,8 giorni di uptime. Un chiamante
 * deve confrontare DIFFERENZE fra letture in aritmetica senza segno
 * (`(unsigned)(ora - inizio) >= timeout`), che attraversa il wrap
 * correttamente, e non valori assoluti.
 * ============================================================================= */
int32_t sys_uptime(InterruptFrame *frame)
{
    (void)frame;
    return (int32_t)(g_ticks * 10u);
}

/* =============================================================================
 * SYS_MEMINFO (187) -- Stato della memoria fisica, per fascia
 *
 * ebx = puntatore a MemInfo (utente)
 * ecx = sizeof(MemInfo) visto dal chiamante
 *
 * Il chiamante passa la propria sizeof e il kernel rifiuta se non
 * coincide. La struttura e' duplicata a mano fra kernel/include/syscall.h
 * e lib/include/libc.h — convenzione gia' usata altrove nel progetto
 * (DirEntry, i numeri di syscall in bin/sh/shell.c) — e senza questo
 * controllo una desincronizzazione fra le due copie si manifesterebbe
 * come numeri sbagliati invece che come un errore.
 *
 * Si compila su un MemInfo locale e si copia in fondo: se la verifica del
 * puntatore fallisse a meta' compilazione, il chiamante resterebbe con una
 * struttura riempita a meta'.
 * ============================================================================= */
/* =============================================================================
 * SYS_CPU_INFO (181) — i processori che smp_init() ha trovato
 *
 * ebx = buffer, ecx = its size: the header (SMP_TESTA_BYTE), then room for
 * as many SmpCpu as the caller wants. The header goes out, then the first
 * processors that fit; `n` in the header says how many there are, so a
 * caller with less room knows to ask again with more (0.319: no ceiling).
 * A program built up to 0.318 passes header + 16 entries and gets exactly
 * what it got then. A size that is not header + whole entries is refused.
 * ========================================================================== */
int32_t sys_cpu_info(InterruptFrame *frame)
{
    uint8_t       *dst  = (uint8_t *)FR_A1(frame);
    uint32_t       size = FR_A2(frame);
    const SmpInfo *si   = smp_info();
    const uint8_t *src;
    uint32_t       i, voci, dentro;

    if (size < SMP_TESTA_BYTE || (size - SMP_TESTA_BYTE) % sizeof(SmpCpu) != 0)
        return ERR(EINVAL);
    if (!syscall_verify_scrivi(dst, size)) return ERR(EFAULT);

    voci   = (size - SMP_TESTA_BYTE) / sizeof(SmpCpu);
    dentro = voci < si->n ? voci : si->n;
    src    = (const uint8_t *)si;
    for (i = 0; i < SMP_TESTA_BYTE; i++) dst[i] = src[i];
    src = (const uint8_t *)si->cpu;
    for (i = 0; i < dentro * sizeof(SmpCpu); i++) dst[SMP_TESTA_BYTE + i] = src[i];
    for (; i < voci * sizeof(SmpCpu); i++) dst[SMP_TESTA_BYTE + i] = 0;

    /* ! OGNI LETTURA MANDA UN MESSAGGIO AI PROCESSORI IN ATTESA, dopo aver
     * copiato: chi rilegge poco dopo trova `messaggi` cresciuto di uno su
     * ognuno, ed e' la prova — fatta da dentro una chiamata di sistema, con
     * le pagine di un processo qualunque — che l'APIC si raggiunge da li' e
     * che gli altri processori ricevono. E' cio' su cui poggia la tappa 3. */
    smp_chiama_tutti();
    return 0;
}

/* I dischi all'AHCI per questa sessione: quel che fa `ahci = 1` in kernel.cfg,
 * chiesto a macchina accesa. Solo l'amministratore. Rende quanti sono passati. */
/* I processori parcheggiati cominciano a eseguire processi, da adesso (solo
 * root). Rende quanti lavorano; 0 se non ce ne sono. Vedi smp_accendi_lavoro. */
int32_t sys_smp_lavora(InterruptFrame *frame)
{
    Process *self = proc_get_current();

    (void)frame;
    if (self == NULL || self->uid != 0) return ERR(EPERM);
    return (int32_t)smp_accendi_lavoro();
}

/* SYS_CPUFREQ (261, kernel 0.311): the CPU frequency, see cpufreq.c.
 * ebx = CPUFREQ_OP_INFO: ecx = CpuFreqInfo*, edx = its size; anyone.
 * ebx = CPUFREQ_OP_MODO: ecx = modo, edx = fisso; root only. */
int32_t sys_cpufreq(InterruptFrame *frame)
{
    Process *self = proc_get_current();
    uint32_t op = (uint32_t)FR_A1(frame);

    if (op == CPUFREQ_OP_INFO) {
        CpuFreqInfo *dst  = (CpuFreqInfo *)FR_A2(frame);
        uint32_t     size = (uint32_t)FR_A3(frame);

        if (size != sizeof(CpuFreqInfo))   return ERR(EINVAL);
        if (!syscall_verify_scrivi(dst, size)) return ERR(EFAULT);
        return (int32_t)cpufreq_info(dst);
    }
    if (op == CPUFREQ_OP_MODO) {
        int r;

        if (self == NULL || self->uid != 0) return ERR(EPERM);
        r = cpufreq_modo((uint32_t)FR_A2(frame), (uint32_t)FR_A3(frame));
        return r < 0 ? ERR(-r) : 0;
    }
    if (op == CPUFREQ_OP_CPU) {
        CpuFreqCpu *dst    = (CpuFreqCpu *)FR_A2(frame);
        uint32_t    quanti = (uint32_t)FR_A3(frame);

        if (quanti > 0x10000u) return ERR(EINVAL);
        if (quanti > 0 && !syscall_verify_scrivi(dst, quanti * sizeof(CpuFreqCpu)))
            return ERR(EFAULT);
        return (int32_t)cpufreq_cpu(dst, quanti);
    }
    return ERR(EINVAL);
}

/* SYS_IRQ_FRONTI (266, kernel 0.323, voce 98): see syscall.h and isr.c. */
static int e_un_driver(Process *p, const char *chi);

int32_t sys_irq_fronti(InterruptFrame *frame)
{
    /* no check of its own: only the owner of the line gets through, and
     * irq_bind already asked who may own it */
    Process *p = proc_get_current();

    if (!e_un_driver(p, "irq_fronti")) return ERR(EPERM);   /* voce 13 */
    return irq_fronti((uint32_t)FR_A1(frame), (uint8_t)FR_A2(frame),
                      (uintptr_t)FR_A3(frame), (uint32_t)FR_A4(frame), p->pid);
}

/* SYS_CPU_AFFINITA (265, kernel 0.319, voce 92): see syscall.h and
 * «AFFINITY AND RESERVATIONS» in sched.c. The sets are copied through a
 * kernel buffer: the user's pointer is checked once, then only read or
 * written whole. */
int32_t sys_cpu_affinita(InterruptFrame *frame)
{
    uint32_t  op = (uint32_t)FR_A1(frame), pid = (uint32_t)FR_A2(frame);
    uint32_t  a3 = (uint32_t)FR_A3(frame), n = (uint32_t)FR_A4(frame), i;
    uint32_t *u  = (uint32_t *)(uintptr_t)FR_A3(frame), *k;
    int32_t   r;

    switch (op) {
    case AFF_QUI:     return (int32_t)sched_cpu_qui();
    case AFF_RISERVA: return sched_riserva(pid, a3);
    case AFF_LIBERA:  return sched_libera(a3);
    case AFF_LEGGI:
    case AFF_SCRIVI:
    case AFF_RISERVE:
        if (n == 0 || n > 0x10000u) return ERR(EINVAL);
        if (!(op == AFF_SCRIVI ? syscall_verify_ptr(u, n * sizeof(uint32_t))
                               : syscall_verify_scrivi(u, n * sizeof(uint32_t)))) return ERR(EFAULT);
        k = (uint32_t *)kmalloc(n * sizeof(uint32_t));
        if (k == NULL) return ERR(ENOMEM);
        if (op == AFF_SCRIVI) {
            for (i = 0; i < n; i++) k[i] = u[i];
            r = sched_aff_scrivi(pid, k, n);
        } else {
            r = op == AFF_LEGGI ? sched_aff_leggi(pid, k, n) : (int32_t)sched_riserve(k, n);
            if (r >= 0) for (i = 0; i < n; i++) u[i] = k[i];
        }
        kfree(k);
        return r;
    default:
        return ERR(EINVAL);
    }
}

/* SYS_ATTIVITA (262, kernel 0.312): the tick of the last input event.
 * ! THE TICKS, NOT THE MILLISECONDS: uptime in ms wraps after 24.8 days in 32
 * bits, ticks after 497 days, and the difference below is unsigned, so it
 * crosses the wrap too. One store, no lock: a torn read can only make one
 * answer 10 ms wrong. */
static volatile uint32_t g_attivita_tick;

int32_t sys_attivita(InterruptFrame *frame)
{
    uint32_t op = (uint32_t)FR_A1(frame), d;

    if (op == ATTIVITA_TOCCA) { g_attivita_tick = g_ticks; return 0; }
    if (op == ATTIVITA_DA) {
        d = g_ticks - g_attivita_tick;
        if (d > 0x7FFFFFFFu / 10u) return 0x7FFFFFFF;
        return (int32_t)(d * 10u);
    }
    return ERR(EINVAL);
}

int32_t sys_guardia(InterruptFrame *frame)
{
    Process *self = proc_get_current();

    if (self == NULL || self->uid != 0) return ERR(EPERM);
    return (int32_t)guardia_imposta((uint32_t)FR_A1(frame));
}

int32_t sys_ahci_passa(InterruptFrame *frame)
{
    Process *self = proc_get_current();

    if (self == NULL || self->uid != 0) return ERR(EPERM);
    /* ebx = 1: guardare e basta, i registri nel log (sola lettura). */
    if (FR_A1(frame) == 1) return (int32_t)ahci_guarda();
    /* ebx = 2: solo la domanda «si puo'? e' gia' fatto?» (sola lettura). */
    if (FR_A1(frame) == 2) return (int32_t)ata_ahci_stato();
    /* ebx = 3: with an HBA reset, compared with what IDE read. */
    if (FR_A1(frame) == 3) return (int32_t)ata_prova_ahci();
    /* ebx = 4: did the pass need that reset? (read only) */
    if (FR_A1(frame) == 4) return (int32_t)ata_ahci_col_reset();
    return (int32_t)ata_passa_ad_ahci();
}

static int console_ammette(uint32_t uid);     /* see WHO SITS AT THE CONSOLES */

/* Il registro dei messaggi del kernel, per `dmesg`. Vedi kprintf.c.
 * ! (0.367, debug/bug_PRIV001) ROOT AND WHO SITS AT THE CONSOLE: in it are
 * the names that got su wrong, the zones of other users' windows, physical
 * addresses. A user from telnet or ssh, or a CGI, read it all until 0.367.
 * The owner of the machine keeps dmesg and ExWin's log, as before. */
int32_t sys_klog(InterruptFrame *frame)
{
    char    *dst  = (char *)FR_A1(frame);
    uint32_t size = FR_A2(frame);
    Process *self = proc_get_current();

    if (self != NULL && !console_ammette(self->uid)) return ERR(EPERM);
    if (size == 0 || size > 65536u)     return ERR(EINVAL);
    if (FR_A3(frame) > 1u)                return ERR(EINVAL);
    if (!syscall_verify_scrivi(dst, size)) return ERR(EFAULT);
    return (int32_t)klog_copia(dst, size, (int)FR_A3(frame));
}

int32_t sys_meminfo(InterruptFrame *frame)
{
    MemInfo  *dst  = (MemInfo *)FR_A1(frame);
    uint32_t  size = FR_A2(frame);
    MemInfo   mi;
    uint32_t  tot, libere;
    uint32_t  ext_pagine, ext_max;

    if (size != sizeof(MemInfo) && size != MEMINFO_SIZE_V1) return ERR(EINVAL);
    if (!syscall_verify_scrivi(dst, size))   return ERR(EFAULT);

    /* Convenzionale: 0x00000-0x9FFFF (640 KB) */
    pmm_region_stat(0x00000000, 0xA0000, &tot, &libere);
    mi.conv_total_kb = tot * (PAGE_SIZE / 1024);
    mi.conv_free_kb  = libere * (PAGE_SIZE / 1024);

    /* Area superiore: 0xA0000-0xFFFFF (384 KB) */
    pmm_region_stat(0x000A0000, 0x60000, &tot, &libere);
    mi.uma_total_kb = tot * (PAGE_SIZE / 1024);
    mi.uma_free_kb  = libere * (PAGE_SIZE / 1024);

    /* Estesa: da 1 MB fino alla fine della RAM.
     * La lunghezza si calcola in pagine e si limita per non far
     * traboccare base+len su una macchina con 4 GB. */
    ext_pagine = pmm_get_total_pages();
    ext_pagine = (ext_pagine > 256) ? ext_pagine - 256 : 0;   /* 1 MB = 256 pagine */
    ext_max    = (0xFFFFFFFFu - 0x00100000u) / PAGE_SIZE;
    if (ext_pagine > ext_max) ext_pagine = ext_max;

    pmm_region_stat(0x00100000, ext_pagine * PAGE_SIZE, &tot, &libere);
    mi.ext_total_kb = tot * (PAGE_SIZE / 1024);
    mi.ext_free_kb  = libere * (PAGE_SIZE / 1024);
#if defined(__x86_64__)
    /* the RAM above 4 GB is extended memory too (pmm.c, @EXOS64-SPAZIO) */
    mi.ext_total_kb += pmm_alta_totali() * (PAGE_SIZE / 1024);
    mi.ext_free_kb  += pmm_alta_libere() * (PAGE_SIZE / 1024);
#endif

    /* Espansa: non esiste su questo sistema, e non e' una lacuna.
     * Vedi il commento su MemInfo in kernel/include/syscall.h. */
    mi.ems_total_kb = 0;
    mi.ems_free_kb  = 0;

    mi.total_kb  = pmm_get_total_pages() * (PAGE_SIZE / 1024);
    mi.free_kb   = pmm_get_free_pages()  * (PAGE_SIZE / 1024);
#if defined(__x86_64__)
    mi.total_kb += pmm_alta_totali() * (PAGE_SIZE / 1024);
    mi.free_kb  += pmm_alta_libere() * (PAGE_SIZE / 1024);
#endif
    mi.page_size = PAGE_SIZE;

    {
        uint32_t slot, usati;

        swap_conta(&slot, &usati);
        mi.swap_total_kb = slot  * (PAGE_SIZE / 1024);
        mi.swap_used_kb  = usati * (PAGE_SIZE / 1024);
        swap_traffico(&mi.swap_out, &mi.swap_in);
    }

    /* a program built before 0.276 gets the first eleven fields only */
    {
        const uint8_t *s = (const uint8_t *)&mi;
        uint8_t       *d = (uint8_t *)dst;
        uint32_t       i;

        for (i = 0; i < size; i++) d[i] = s[i];
    }
    return 0;
}

/* =============================================================================
 * SYS_PROCINFO (188) -- Elenca i processi vivi e i loro stack
 *
 * ebx = ProcInfo* (buffer utente)
 * ecx = numero massimo di voci richieste
 * edx = indice della prima voce da restituire (paginazione)
 * esi = sizeof(ProcInfo) visto dal chiamante
 *
 * Ritorna: numero di voci scritte (0 = finito), o errore negativo.
 *
 * La paginazione e' quella gia' usata da sys_readdir, e per lo stesso
 * motivo: il tetto per singola chiamata (PROCINFO_MAX_BATCH) protegge lo
 * stack del kernel, ma non deve diventare un tetto sul TOTALE — quello fu
 * il difetto silenzioso di ls e delete corretto nella sessione (l), dove
 * un elenco piu' lungo del batch veniva troncato senza dirlo.
 *
 * L'indice conta solo gli slot NON liberi, cosi' il chiamante puo'
 * percorrere il pool a blocchi senza sapere nulla di come e' fatto.
 *
 * Gli slot UNUSED sono saltati; gli ZOMBIE no — un processo terminato e
 * non ancora raccolto occupa comunque risorse, ed e' proprio quello che
 * un elenco del genere serve a far vedere.
 * ============================================================================= */
int32_t sys_procinfo(InterruptFrame *frame)
{
    ProcInfo *user_buf = (ProcInfo *)FR_A1(frame);
    uint32_t  max      = FR_A2(frame);
    uint32_t  start    = FR_A3(frame);
    uint32_t  size     = FR_A4(frame);

    ProcInfo  batch[PROCINFO_MAX_BATCH];
    uint32_t  cap, i, visti = 0, scritti = 0;

    if (size != sizeof(ProcInfo)) return ERR(EINVAL);
    if (max == 0)                 return ERR(EINVAL);

    cap = max;
    if (cap > PROCINFO_MAX_BATCH) cap = PROCINFO_MAX_BATCH;

    if (!syscall_verify_scrivi(user_buf, sizeof(ProcInfo) * cap)) return ERR(EFAULT);

    for (i = 0; i < g_proc_posti && scritti < cap; i++) {
        Process  *p = PROC_POSTO(i);
        ProcInfo *o;
        uint32_t  n;

        if (p->state == PROC_UNUSED) continue;

        if (visti++ < start) continue;   /* gia' consegnato in un blocco precedente */

        o = &batch[scritti];
        o->pid   = p->pid;
        o->ppid  = p->ppid;
        o->state = (uint32_t)p->state;
        o->prio  = p->priority;

        for (n = 0; n < PROCINFO_NAME_MAX - 1 && p->name[n]; n++) {
            o->name[n] = p->name[n];
        }
        o->name[n] = '\0';

        o->ustack_top   = p->user_stack_top;
        o->ustack_base  = p->user_stack_base;
        o->ustack_limit = p->user_stack_limit;
        o->kstack_base  = (uint32_t)p->kernel_stack_base;   /* low 32 bits (0.315) */
        o->kstack_top   = (uint32_t)p->kernel_stack_top;

        scritti++;
    }

    for (i = 0; i < scritti; i++) user_buf[i] = batch[i];

    return (int32_t)scritti;
}

/* =============================================================================
 * SYS_PROC_USO (180) -- i processi, e chi usa un montaggio (@RDBOOT passo 4)
 *
 * ebx = ProcUso*, ecx = max, edx = da quale (paginazione come procinfo),
 * esi = punto di montaggio o 0, edi = sizeof(ProcUso) visto dal chiamante.
 *
 * ! SI CONFRONTANO I PUNTI, COME FA umount. vfs_umount_nl rifiuta se un file
 * aperto sta nello slot del montaggio; qui si chiede al VFS il punto di ogni
 * handle (vfs_punto_di_handle), cosi' la risposta e' la stessa domanda:
 * «cosa impedisce a umount di riuscire», piu' la directory corrente, che non
 * lo impedisce ma che dopo non porterebbe da nessuna parte.
 *
 * ! L'INDICE CONTA SOLO LE VOCI CHE SI CONSEGNANO: con un punto, solo chi lo
 * usa. Un elenco che cambia fra un blocco e l'altro puo' saltare o ripetere
 * un processo, come procinfo: e' una fotografia, non una transazione.
 * ============================================================================= */
static int stesso_punto(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

int32_t sys_proc_uso(InterruptFrame *frame)
{
    ProcUso    *user_buf = (ProcUso *)FR_A1(frame);
    uint32_t    max      = FR_A2(frame);
    uint32_t    start    = FR_A3(frame);
    const char *upunto   = (const char *)FR_A4(frame);
    uint32_t    size     = FR_A5(frame);

    ProcUso  batch[PROCINFO_MAX_BATCH];
    char     punto[PROCUSO_PUNTO_MAX], qui[PROCUSO_PUNTO_MAX];
    uint32_t cap, i, visti = 0, scritti = 0;

    if (size != sizeof(ProcUso)) return ERR(EINVAL);
    if (max == 0)                return ERR(EINVAL);

    punto[0] = '\0';
    if (upunto != NULL) {
        uint32_t l;

        if (!syscall_verify_str(upunto, PROCUSO_PUNTO_MAX)) return ERR(EFAULT);
        kstrcpy(punto, upunto, sizeof(punto));
        /* "/disk/" e "/disk" sono lo stesso montaggio */
        l = kstrlen(punto);
        while (l > 1 && punto[l - 1] == '/') punto[--l] = '\0';
        if (punto[0] != '/') return ERR(EINVAL);
    }

    cap = max;
    if (cap > PROCINFO_MAX_BATCH) cap = PROCINFO_MAX_BATCH;
    if (!syscall_verify_scrivi(user_buf, sizeof(ProcUso) * cap)) return ERR(EFAULT);

    for (i = 0; i < g_proc_posti && scritti < cap; i++) {
        Process  *p = PROC_POSTO(i);
        ProcUso   v;
        uint32_t  n, fd;

        if (p->state == PROC_UNUSED) continue;
        if (p->tgid != p->pid) continue;          /* un filo: lo dice il capogruppo */

        for (n = 0; n < sizeof(v); n++) ((uint8_t *)&v)[n] = 0;
        v.pid   = p->pid;
        v.ppid  = p->ppid;
        v.state = (uint32_t)p->state;
        v.uid   = p->uid;
        for (n = 0; n < PROCINFO_NAME_MAX - 1 && p->name[n]; n++) v.name[n] = p->name[n];

        if (p->exe_handle >= 0 &&
            vfs_punto_di_handle(p->exe_handle, qui, sizeof(qui)) == 0) {
            kstrcpy(v.punto_prog, qui, sizeof(v.punto_prog));
            if (punto[0] && stesso_punto(qui, punto)) v.perche |= PROCUSO_PROGRAMMA;
        }

        if (p->fdt != NULL && p->state != PROC_ZOMBIE) {
            for (fd = 0; fd < (uint32_t)FD_N(p); fd++) {
                if (FDV(p, fd).type != FD_FILE) continue;
                if (!punto[0]) { v.n_file++; continue; }
                if (vfs_punto_di_handle((int)FDV(p, fd).inode, qui, sizeof(qui)) == 0 &&
                    stesso_punto(qui, punto)) {
                    v.perche |= PROCUSO_FILE;
                    v.n_file++;
                }
            }
        }

        if (punto[0] && p->cwdt != NULL && p->cwdt[0] == '/' &&
            vfs_punto_di_percorso(p->cwdt, qui, sizeof(qui)) == 0 &&
            stesso_punto(qui, punto))
            v.perche |= PROCUSO_CARTELLA;

        if (punto[0] && v.perche == 0) continue;
        if (visti++ < start) continue;
        batch[scritti++] = v;
    }

    for (i = 0; i < scritti; i++) user_buf[i] = batch[i];
    return (int32_t)scritti;
}

/* =============================================================================
 * SYS_SU (254) -- diventare root provando di sapere una password
 *
 * Il perche' sta in kernel/include/syscall.h. Qui c'e' solo come si verifica.
 *
 * ! IL FORMATO DEI DUE FILE E' RIPETUTO QUI, e non si puo' evitare: lo stesso
 * codice sta in lib/exuser, ma quello gira in ring 3 e questo no. Le due copie
 * devono restare d'accordo — nome:uid:gid in /boot/utenti, nome:sale:impronta
 * in /boot/ombra — e chi cambia il formato deve cambiare tutt'e due.
 * ============================================================================= */
#define SU_FILE_MAX   8192

/* Un intero senza segno da una stringa. Il kernel non ha atoi. */
static uint32_t su_numero(const char *s)
{
    uint32_t v = 0;

    while (*s >= '0' && *s <= '9') { v = v * 10u + (uint32_t)(*s - '0'); s++; }
    return v;
}

/* The whole file in a buffer of its own size (kfree, after su_azzera): NULL
 * if it does not open.
 * ! UNTIL 0.367 A STATIC 8 KB BUFFER SHARED BY EVERY CALL (debug/bug_SU001):
 * vfs_read can sleep, two sys_su overwrote each other's text and the right
 * password was refused; past ~90 users the last ones were cut off, silently. */
#define SU_FILE_TETTO (1024u * 1024u)
static char *su_leggi(const char *percorso, int32_t *n_out)
{
    int      h = vfs_open_autorita(percorso, 0);
    VfsStat  st;
    uint32_t max;
    char    *buf;
    int      n;

    *n_out = 0;
    if (h < 0) return NULL;
    max = (vfs_fstat(h, &st) == 0 && st.dimensione > 0) ? st.dimensione + 1u : SU_FILE_MAX;
    if (max > SU_FILE_TETTO) {
        klog(LOG_WARN, "SYSCALL su: %s e' piu' grande di %u KB: letto solo l'inizio",
             percorso, SU_FILE_TETTO / 1024u);
        max = SU_FILE_TETTO;
    }
    buf = (char *)kmalloc(max);
    if (buf == NULL) { vfs_close(h); return NULL; }
    n = vfs_read(h, buf, max - 1, 0);
    vfs_close(h);
    if (n < 0) n = 0;
    buf[n] = '\0';
    *n_out = n;
    return buf;
}

/* Hashes and passwords do not stay in the kernel heap or stack. */
static void su_azzera(volatile char *b, uint32_t n)
{
    while (n--) *b++ = 0;
}

/* Il campo `quale` (0,1,2) della riga che comincia col nome dato. Rende 1 se
 * l'ha trovato. */
static int su_campo(const char *testo, int n, const char *nome, int quale,
                    char *out, uint32_t max)
{
    int i = 0;

    while (i < n) {
        int p = i, c[3], nc = 0, k, l;

        while (i < n && testo[i] != '\n') i++;
        l = i - p;
        if (i < n) i++;
        if (l <= 0 || testo[p] == '#') continue;

        for (k = 0; k < l && nc < 3; k++)
            if (testo[p + k] == ':') c[nc++] = k;
        if (nc < 2) continue;

        /* il nome e' il campo 0 */
        for (k = 0; k < c[0] && nome[k]; k++)
            if (testo[p + k] != nome[k]) break;
        if (k != c[0] || nome[k] != '\0') continue;

        {
            int da = (quale == 0) ? 0 : c[quale - 1] + 1;
            int a  = (quale >= nc) ? l : c[quale];
            uint32_t q = 0;

            if (quale == 0) a = c[0];
            for (k = da; k < a && q + 1 < max; k++) out[q++] = testo[p + k];
            out[q] = '\0';
            return 1;
        }
    }
    return 0;
}

/* 1 se il nome sta in /boot/amministratori, una riga per nome. */
static int su_amministratore(const char *nome)
{
    int32_t n;
    char   *testo = su_leggi("/boot/amministratori", &n);
    int     i = 0, si = 0;

    if (testo == NULL) return 0;

    while (i < n) {
        int p = i, l, k;

        while (i < n && testo[i] != '\n') i++;
        l = i - p;
        if (i < n) i++;
        while (l > 0 && (testo[p + l - 1] == '\r' || testo[p + l - 1] == ' ')) l--;
        if (l <= 0 || testo[p] == '#') continue;

        for (k = 0; k < l && nome[k]; k++)
            if (testo[p + k] != nome[k]) break;
        if (k == l && nome[k] == '\0') { si = 1; break; }
    }
    kfree(testo);
    return si;
}

/* =============================================================================
 * THE BRAKE (0.367, debug/bug_SU001)
 *
 * SYS_SU answers any process, and until 0.367 it answered as fast as the
 * kernel could hash: a dictionary on root's password at thousands of tries a
 * second, with only a WARN in the log. Now, per CALLING uid (fork does not
 * multiply it):
 *   - every failure costs 1 s, slept after the check, holding nothing;
 *   - from the 3rd failure in a row the uid is held off for 2^(n-3) s, at
 *     most 5 minutes: EAGAIN, without even looking at the password;
 *   - a success clears it, and so do 15 minutes without failures.
 * A typo in sudo costs a second; a dictionary gets ~300 tries a day.
 * ! THE SAME uid SHARES THE BRAKE: whoever runs as you can hold off your own
 * sudo for a few minutes. That is the price of not being fooled by fork.
 * ============================================================================= */
#define SU_FRENO_MAX_S   300u
#define SU_FRENO_OBLIO   (15u * 60u * 100u)  /* ticks: 15 minutes */

typedef struct SuFreno {
    struct SuFreno *dopo;
    uint32_t        uid, falliti, fino_a, ultimo;
} SuFreno;
static SuFreno *g_su_freni;    /* one per uid that ever failed; never freed */

static SuFreno *su_freno(uint32_t uid)
{
    SuFreno *f;

    for (f = g_su_freni; f != NULL; f = f->dopo)
        if (f->uid == uid) break;
    if (f == NULL) {
        f = (SuFreno *)kmalloc(sizeof(*f));
        if (f == NULL) return NULL;
        f->uid = uid; f->falliti = 0; f->fino_a = f->ultimo = g_ticks;
        f->dopo = g_su_freni;
        g_su_freni = f;
    }
    if (f->falliti && (uint32_t)(g_ticks - f->ultimo) > SU_FRENO_OBLIO) f->falliti = 0;
    return f;
}

/* A failure: the hold-off grows, then the fixed second. Always EPERM. */
static int32_t su_fallito(SuFreno *f)
{
    if (f != NULL) {
        f->falliti++;
        f->ultimo = g_ticks;
        if (f->falliti >= 3) {
            uint32_t sec = f->falliti - 3 >= 9 ? SU_FRENO_MAX_S : (1u << (f->falliti - 3));

            if (sec > SU_FRENO_MAX_S) sec = SU_FRENO_MAX_S;
            /* + the fixed second below: the hold-off starts when we return */
            f->fino_a = g_ticks + 100u + sec * 100u;
        }
    }
    {
        uint32_t fino = g_ticks + 100u;   /* 1 s, in slices like sys_sleep */

        while ((int32_t)(fino - g_ticks) > 0) {
            uint32_t ora = g_ticks, resto = fino - ora;

            sched_dormi_fino(ora + (resto < 10u ? resto : 10u));
            if (proc_da_interrompere()) break;
        }
    }
    return ERR(EPERM);
}

int32_t sys_su(InterruptFrame *frame)
{
    const char *nome = (const char *)FR_A1(frame);
    const char *pass = (const char *)FR_A2(frame);
    Process    *self = proc_get_current();

    char    *testo;
    SuFreno *freno = NULL;
    char  sale[72], imp[80], misto[200], prova[65], su_[16], sg_[16];
    int32_t n;
    uint32_t i = 0, j;
    int   trovato, amm;
    uint8_t diff;

    if (self == NULL) return ERR(ESRCH);
    /* D42: no_new_privs and seccomp mean "never more than now" */
    if (self->sc_nnp || self->sc_modo) return ERR(EPERM);
    if (!syscall_verify_str(nome, 64) || !syscall_verify_str(pass, 128))
        return ERR(EFAULT);

    /* --- the brake: root is already root, everyone else waits its turn  */
    if (self->uid != 0) {
        freno = su_freno(self->uid);
        if (freno != NULL && freno->falliti >= 3 && (int32_t)(freno->fino_a - g_ticks) > 0)
            return ERR(EAGAIN);
    }

    /* --- chi e' costui: uid e gid dal file pubblico --------------------- */
    su_[0] = sg_[0] = sale[0] = imp[0] = '\0';
    testo = su_leggi("/boot/utenti", &n);
    trovato = testo != NULL &&
              su_campo(testo, n, nome, 1, su_, sizeof(su_)) &&
              su_campo(testo, n, nome, 2, sg_, sizeof(sg_));
    if (testo) kfree(testo);

    /* --- l'impronta, dal file che solo il kernel e root leggono --------- */
    testo = su_leggi("/boot/ombra", &n);
    if (testo != NULL) {
        trovato = trovato &&
                  su_campo(testo, n, nome, 1, sale, sizeof(sale)) &&
                  su_campo(testo, n, nome, 2, imp,  sizeof(imp));
        su_azzera(testo, (uint32_t)n);
        kfree(testo);
    } else trovato = 0;

    /* L'impronta e' SHA-256 di "sale:password", come la scrive lib/exuser.
     * Computed even for a name that is not there: same cost, same answer. */
    for (j = 0; sale[j] && i < sizeof(misto) - 2; j++) misto[i++] = sale[j];
    misto[i++] = ':';
    for (j = 0; pass[j] && i < sizeof(misto) - 1; j++) misto[i++] = pass[j];
    misto[i] = '\0';
    sha256_esa(misto, i, prova);
    su_azzera(misto, sizeof(misto));

    /* ! CONSTANT TIME, AND THE ADMINISTRATORS' FILE READ EVERY TIME: until
     * 0.367 the loop left at the first different digit, and only a right
     * password went on to read /boot/amministratori and log "password giusta
     * ma non e' amministratore" - an oracle on the password of every user. */
    for (diff = 0, j = 0; j < 64; j++) diff |= (uint8_t)(prova[j] ^ imp[j]);
    amm = su_amministratore(nome);
    if (!trovato || diff != 0 || imp[64] != '\0' ||
        (su_numero(su_) != 0 && !amm)) {
        klog(LOG_WARN, "SYSCALL su: rifiutato per '%s' (PID %u, uid %u)",
             nome, self->pid, self->uid);
        su_azzera(prova, sizeof(prova));
        return su_fallito(freno);
    }
    su_azzera(prova, sizeof(prova));
    if (freno != NULL) freno->falliti = 0;

    /* --- puo' fare root: si' -------------------------------------------- */
    {
        self->uid = self->ruid = self->suid = 0;
        self->gid = self->rgid = self->sgid = 0;
        gruppi_libera(self);

        klog(LOG_INFO, "SYSCALL su: PID %u e' diventato root provando di essere "
             "'%s'", self->pid, nome);
    }
    return 0;
}

/* =============================================================================
 * SYS_STATPERM (253) -- proprietario e permessi di un file
 *
 * Il perche' di una chiamata a parte sta in kernel/include/syscall.h.
 * ============================================================================= */
int32_t sys_statperm(InterruptFrame *frame)
{
    const char *path = (const char *)FR_A1(frame);
    StatPerm   *out  = (StatPerm *)FR_A2(frame);
    uint32_t    size = FR_A3(frame);
    char        abs[PERCORSO_MAX];
    VfsStat     vs;
    int32_t     rc;

    /* ! LA MISURA SI CONTROLLA, come in procinfo: e' cosi' che ci si accorge
     * di una copia della struttura andata fuori sincrono fra kernel e libc,
     * invece di scriverne un pezzo a caso nello spazio utente. */
    if (size != sizeof(StatPerm))                   return ERR(EINVAL);
    if (!syscall_verify_scrivi(out, sizeof(StatPerm))) return ERR(EFAULT);

    if ((rc = risolvi_utente(path, abs, sizeof(abs))) != 0) return rc;

    rc = vfs_stat_utente(abs, &vs);
    if (rc != 0) return rc;

    out->modo = vs.modo;
    out->uid  = vs.uid;
    out->gid  = vs.gid;
    return 0;
}

/* =============================================================================
 * SYS_DISKINFO (189) -- Un disco fisico e la sua tabella delle partizioni
 *
 * ebx = indice unita' ATA (0..3: primario master/slave, secondario m/s)
 * ecx = DiskInfo* (buffer utente)
 * edx = sizeof(DiskInfo) visto dal chiamante
 *
 * Ritorna 0, o errore negativo. Uno slot vuoto NON e' un errore: ritorna 0
 * con presente = 0, cosi' il chiamante puo' scorrere i quattro slot senza
 * distinguere "non c'e' niente" da "la chiamata e' fallita".
 *
 * La tabella delle partizioni viene riletta dal disco a ogni chiamata
 * invece che tenuta in cache. E' una scelta: una cache di qualcosa che un
 * altro programma puo' aver appena riscritto e' un modo perfetto per
 * mostrare una mappa del disco che non esiste piu'. Costa una lettura di
 * un settore, e per un comando interattivo non e' un costo.
 * ============================================================================= */
int32_t sys_diskinfo(InterruptFrame *frame)
{
    uint32_t          idx  = FR_A1(frame);
    DiskInfo         *dst  = (DiskInfo *)FR_A2(frame);
    uint32_t          size = FR_A3(frame);
    const AtaDevice  *d;
    TabellaPartizioni tab;
    DiskInfo          di;
    uint32_t          i, n;

    if (size != sizeof(DiskInfo))       return ERR(EINVAL);
    if (idx >= ATA_MAX_DEVICES)         return ERR(EINVAL);
    if (!syscall_verify_scrivi(dst, size)) return ERR(EFAULT);

    /* Si compila una copia locale e la si consegna alla fine: una
     * struttura utente riempita a meta' in caso di errore sarebbe peggio
     * di nessuna struttura. */
    {
        uint8_t *z = (uint8_t *)&di;
        uint32_t k = sizeof(di);
        while (k--) *z++ = 0;
    }

    d = ata_get_device((int)idx);
    if (d == NULL || !d->presente) {
        *dst = di;              /* presente = 0 */
        return 0;
    }

    di.presente = 1;
    di.tipo     = d->tipo;
    di.canale   = d->canale;
    di.unita    = d->unita;
    di.lba48    = d->lba48;
    di.hpa      = d->hpa;
    di.clippato = d->clippato;

    di.settori_lo = (uint32_t)(d->settori & 0xFFFFFFFFu);
    di.settori_hi = (uint32_t)(d->settori >> 32);
    di.nativi_lo  = (uint32_t)(d->settori_nativi & 0xFFFFFFFFu);
    di.nativi_hi  = (uint32_t)(d->settori_nativi >> 32);

    kstrcpy(di.modello,  d->modello,  sizeof(di.modello));
    kstrcpy(di.seriale,  d->seriale,  sizeof(di.seriale));
    kstrcpy(di.firmware, d->firmware, sizeof(di.firmware));

    /* Le partizioni hanno senso solo su un disco vero: su un ATAPI non si
     * legge il settore 0 con i comandi ATA. */
    if (d->tipo == ATA_TYPE_ATA && mbr_leggi((int)idx, &tab) == 0) {
        di.schema   = (uint32_t)tab.schema;
        di.problemi = tab.problemi;

        n = (uint32_t)tab.n;
        /* ! the kernel has them all (0.347); this ABI shows 16, and says so */
        if (n > DISKINFO_MAX_PART) { n = DISKINFO_MAX_PART; di.problemi |= PT_PROB_TRONCATA; }
        di.n_part = n;

        for (i = 0; i < n; i++) {
            di.part[i].attiva     = tab.p[i].attiva;
            di.part[i].tipo       = tab.p[i].tipo;
            di.part[i].logica     = tab.p[i].logica;
            di.part[i].inizio_lo  = (uint32_t)(tab.p[i].inizio & 0xFFFFFFFFu);
            di.part[i].inizio_hi  = (uint32_t)(tab.p[i].inizio >> 32);
            di.part[i].settori_lo = (uint32_t)(tab.p[i].settori & 0xFFFFFFFFu);
            di.part[i].settori_hi = (uint32_t)(tab.p[i].settori >> 32);

            /* Il filesystem si guarda dentro la partizione, non si deduce
             * dal byte di tipo. Le partizioni ESTESE sono contenitori e
             * non hanno un BPB: sondarle darebbe risultati casuali. */
            di.part[i].numero = tab.p[i].numero;

            if (tab.p[i].tipo != 0x05 && tab.p[i].tipo != 0x0F &&
                tab.p[i].tipo != 0x85) {
                VolumeInfo vi;
                /* Si passa dal DISPOSITIVO A BLOCCHI, non dagli LBA
                 * assoluti: cosi' il riconoscimento del filesystem usa
                 * esattamente la stessa finestra che user
                 * il driver FAT quando montera' quella partizione. Se la
                 * finestra fosse sbagliata, qui si vedrebbe subito. */
                int bd = blk_per_partizione((int)idx, tab.p[i].numero);
                if (bd >= 0 && (vol_identifica(bd, &vi) == 0 ||
                                vi.tipo == VOL_FS_ILLEGGIBILE)) {
                    /* ext3 and ext4 are the same driver and two numbers
                     * of their own here: 3 and 4 mean nothing else. */
                    di.part[i].fs_tipo         = (vi.tipo == VOL_FS_EXT2) ? vi.ext_gen
                                                                          : vi.tipo;
                    di.part[i].fs_incoerente   = vi.incoerente;
                    di.part[i].fs_sett_per_clu = vi.sett_per_clu;
                    di.part[i].fs_n_cluster    = vi.n_cluster;
                    kstrcpy(di.part[i].fs_etichetta, vi.etichetta,
                            sizeof(di.part[i].fs_etichetta));
                }
            }
        }
        mbr_libera(&tab);
    }

    *dst = di;
    return 0;
}

/* =============================================================================
 * SYS_BLKINFO (190) -- Elenca i dispositivi a blocchi
 *
 * ebx = BlkInfo* (buffer utente)   ecx = max voci
 * edx = indice di partenza          esi = sizeof(BlkInfo)
 *
 * Ritorna quante voci ha scritto, 0 quando sono finite.
 * ============================================================================= */
int32_t sys_blkinfo(InterruptFrame *frame)
{
    BlkInfo  *user_buf = (BlkInfo *)FR_A1(frame);
    uint32_t  max      = FR_A2(frame);
    uint32_t  start    = FR_A3(frame);
    uint32_t  size     = FR_A4(frame);
    BlkInfo   batch[8];
    uint32_t  cap, i, scritti = 0;
    int       tot;

    if (size != sizeof(BlkInfo)) return ERR(EINVAL);
    if (max == 0)                return ERR(EINVAL);

    cap = max;
    if (cap > 8) cap = 8;

    if (!syscall_verify_scrivi(user_buf, sizeof(BlkInfo) * cap)) return ERR(EFAULT);

    tot = blk_conta();

    for (i = start; i < (uint32_t)tot && scritti < cap; i++) {
        const BlkDev *d = blk_get((int)i);
        BlkInfo      *o;
        uint32_t      k;

        if (d == NULL || !d->usato) continue;

        o = &batch[scritti];
        for (k = 0; k < BLKINFO_NOME_MAX - 1 && d->nome[k]; k++) o->nome[k] = d->nome[k];
        o->nome[k]      = 0;
        o->tipo         = d->tipo;
        o->sola_lettura = d->sola_lettura;
        o->primo_lo     = (uint32_t)(d->primo & 0xFFFFFFFFu);
        o->primo_hi     = (uint32_t)(d->primo >> 32);
        o->settori_lo   = (uint32_t)(d->settori & 0xFFFFFFFFu);
        o->settori_hi   = (uint32_t)(d->settori >> 32);
        o->guasto       = d->guasto;
        scritti++;
    }

    for (i = 0; i < scritti; i++) user_buf[i] = batch[i];
    return (int32_t)scritti;
}

/* =============================================================================
 * SYS_MOUNT (191) -- Monta un dispositivo a blocchi su un punto
 *
 * ebx = dev*    ("hd0p1")
 * ecx = punto*  ("/disk", assoluto)
 * edx = flag    (bit 0 = monta in sola lettura)
 *
 * Ritorna 0, o un errno negativo. I controlli veri (esistenza del
 * dispositivo, filesystem riconoscibile, punto libero) stanno in
 * vfs_mount(): qui si verificano solo i puntatori utente.
 * ============================================================================= */
int32_t sys_mount(InterruptFrame *frame)
{
    if (!solo_root("mount")) return ERR(EPERM);

    const char *dev   = (const char *)FR_A1(frame);
    const char *punto = (const char *)FR_A2(frame);
    uint32_t    flag  = FR_A3(frame);
    char kdev[BLKINFO_NOME_MAX], kpunto[MOUNTINFO_PUNTO_MAX];

    if (!syscall_verify_str(dev,   BLKINFO_NOME_MAX))   return ERR(EFAULT);
    if (!syscall_verify_str(punto, MOUNTINFO_PUNTO_MAX)) return ERR(EFAULT);

    /* Copiati in memoria kernel PRIMA dell'uso: le stringhe utente
     * restano scrivibili dal processo, e usarle direttamente
     * significherebbe che il montaggio decide su un valore che puo'
     * cambiare fra il controllo e l'uso. */
    kstrcpy(kdev,   dev,   sizeof(kdev));
    kstrcpy(kpunto, punto, sizeof(kpunto));

    klog(LOG_INFO, "SYSCALL mount('%s', '%s')%s", kdev, kpunto,
         (flag & MNT_SOLA_LETTURA) ? " sola lettura" : "");
    return vfs_mount(kdev, kpunto, (flag & MNT_SOLA_LETTURA) ? 1 : 0);
}

/* =============================================================================
 * SYS_UMOUNT (192) -- Smonta un punto di montaggio
 *
 * ebx = punto*
 * ============================================================================= */
int32_t sys_umount(InterruptFrame *frame)
{
    if (!solo_root("umount")) return ERR(EPERM);

    const char *punto = (const char *)FR_A1(frame);
    char kpunto[MOUNTINFO_PUNTO_MAX];

    if (!syscall_verify_str(punto, MOUNTINFO_PUNTO_MAX)) return ERR(EFAULT);
    kstrcpy(kpunto, punto, sizeof(kpunto));

    klog(LOG_INFO, "SYSCALL umount('%s')", kpunto);
    {
        int r = vfs_umount(kpunto);

        /* ! THE CURRENT DIRECTORIES THAT WERE ON THE DISK (@RDBOOT step 5,
         * 23 October 2026). `umount /` puts the base system back as the root;
         * a shell whose directory was /root, which the base does not have,
         * would be left in a directory that no longer exists, and every
         * relative path would fail. Those go to "/". A directory the base
         * also has (/, /rdboot/...) stays as it is. */
        if (r == 0 && kpunto[0] == '/' && kpunto[1] == '\0') {
            uint32_t i;

            for (i = 0; i < g_proc_posti; i++) {
                Process *p = PROC_POSTO(i);
                VfsStat  st;

                if (p->state == PROC_UNUSED || p->cwd[0] == '\0') continue;
                if (vfs_stat(p->cwd, &st) == 0) continue;
                klog(LOG_INFO, "SYSCALL umount('/'): PID %u era in %s, ora in /",
                     p->pid, p->cwd);
                p->cwd[0] = '/'; p->cwd[1] = '\0';
            }
        }
        return r;
    }
}

/* =============================================================================
 * SYS_MOUNTINFO (193) -- Elenca i montaggi attivi
 *
 * ebx = buf*, ecx = max, edx = start, esi = sizeof(MountInfo)
 * ============================================================================= */
int32_t sys_mountinfo(InterruptFrame *frame)
{
    MountInfo *user_buf = (MountInfo *)FR_A1(frame);
    uint32_t   max      = FR_A2(frame);
    uint32_t   start    = FR_A3(frame);
    uint32_t   size     = FR_A4(frame);
    MountInfo  batch[4];
    uint32_t   cap, i, scritti = 0;
    int        tot;

    if (size != sizeof(MountInfo)) return ERR(EINVAL);
    if (max == 0)                  return ERR(EINVAL);

    cap = max;
    if (cap > 4) cap = 4;

    if (!syscall_verify_scrivi(user_buf, sizeof(MountInfo) * cap)) return ERR(EFAULT);

    tot = vfs_conta();

    for (i = start; i < (uint32_t)tot && scritti < cap; i++) {
        const VfsMount *m = vfs_get((int)i);
        MountInfo      *o;

        if (m == NULL) continue;

        o = &batch[scritti];
        kstrcpy(o->punto, m->punto, MOUNTINFO_PUNTO_MAX);
        kstrcpy(o->dev,   m->dev,   BLKINFO_NOME_MAX);
        /* L'handle `mnt` appartiene al driver del montaggio: passarlo a
         * fat_tipo() quando il montaggio e' ext2 significa leggere la
         * tabella dei montaggi di fat.c a un indice che li' descrive
         * tutt'altro volume — o niente. Il tipo va scelto PRIMA di
         * chiamare chiunque. */
        if      (m->tipo == VFS_FS_FAT12FD) o->fs = 12;
        else if (m->tipo == VFS_FS_EXT2)    o->fs = ext2_generazione(m->mnt);
        else if (m->tipo == VFS_FS_ISO)     o->fs = VOL_FS_ISO9660;
        /* ! /proc HAS NO HANDLE (mnt = -1): fat_tipo(-1) answered -1, and
         * mount printed "FAT4294967295" (voce 93, 0.325) */
        else if (m->tipo == VFS_FS_PROC)    o->fs = VOL_FS_PROC;
        else                                o->fs = (uint32_t)fat_tipo(m->mnt);
        o->sola_lettura = m->sola_lettura;
        scritti++;
    }

    for (i = 0; i < scritti; i++) user_buf[i] = batch[i];
    return (int32_t)scritti;
}

/* =============================================================================
 * SYS_BOOTINSTALL (194) -- Installa MBR + settore di avvio su un disco
 *
 * ebx = punto*  (punto di montaggio gia' attivo, es. "/disk")
 * ecx = info*   (BootInstallInfo, riempita con cio' che e' stato scritto)
 * edx = sizeof(BootInstallInfo)
 *
 * Qui si verificano solo i puntatori utente: le due invarianti che
 * contano — tabella delle partizioni e BPB intatti — sono garantite da
 * boot_installa(), che e' l'unico posto in cui esistono. Vedi
 * kernel/boot/bootinst.c per il perche' non stiano in userspace.
 * ============================================================================= */
int32_t sys_bootinstall(InterruptFrame *frame)
{
    if (!solo_root("bootinstall")) return ERR(EPERM);

    const char      *punto = (const char *)FR_A1(frame);
    BootInstallInfo *uinfo = (BootInstallInfo *)FR_A2(frame);
    uint32_t         size  = FR_A3(frame);
    char             kpunto[MOUNTINFO_PUNTO_MAX];
    BootInstEsito    e;
    int32_t          r;

    if (size != sizeof(BootInstallInfo)) return ERR(EINVAL);
    if (!syscall_verify_str(punto, MOUNTINFO_PUNTO_MAX)) return ERR(EFAULT);
    if (!syscall_verify_scrivi(uinfo, sizeof(BootInstallInfo))) return ERR(EFAULT);

    kstrcpy(kpunto, punto, sizeof(kpunto));

    /* ! ESI PORTA LA MODALITA', e vale 0 per chi non lo imposta.
     *
     * Il quarto registro invece di un numero di syscall nuovo: la
     * struttura in uscita e il percorso in ingresso sono gli stessi, e
     * cambia solo se si scrive o no. Un programma compilato per la forma
     * a tre argomenti lascia in ESI un valore qualunque — per questo si
     * accetta SOLO il valore 1 come "verifica", e qualunque altra cosa
     * vale "installa", che e' il comportamento di prima. */
    {
        int verifica = (FR_A4(frame) == BOOTINST_VERIFICA) ? 1 : 0;
        const char *n_s2 = NULL, *n_k = NULL;
        char k_s2[64], k_k[64];

        /* ecx+edx sono gia' presi: i nomi alternativi viaggiano in EDI
         * come una coppia di stringhe consecutive, o NULL per i nomi
         * predefiniti. */
        if (FR_A5(frame) != 0) {
            const char *u = (const char *)FR_A5(frame);
            if (!syscall_verify_str(u, sizeof(k_s2))) return ERR(EFAULT);
            kstrcpy(k_s2, u, sizeof(k_s2));
            u += kstrlen(k_s2) + 1;
            if (!syscall_verify_str(u, sizeof(k_k))) return ERR(EFAULT);
            kstrcpy(k_k, u, sizeof(k_k));
            n_s2 = k_s2; n_k = k_k;
        }

        klog(LOG_INFO, "SYSCALL bootinstall('%s')%s", kpunto,
             verifica ? " [sola verifica]" : "");

        r = (int32_t)boot_installa_ex(kpunto, n_s2, n_k, verifica, &e);
    }
    if (r != 0) return r;

    uinfo->s2_lba = e.s2_lba; uinfo->s2_cnt = e.s2_cnt;
    uinfo->k_lba  = e.k_lba;  uinfo->k_cnt  = e.k_cnt;
    uinfo->k_next = e.k_next;
    uinfo->disco  = e.disco;  uinfo->voce   = e.voce;
    return 0;
}

/* =============================================================================
 * SYS_PARTWRITE (195) -- Riscrive la tabella delle partizioni di un disco
 *
 * ebx = indice del disco ATA (0..3)
 * ecx = tab*   (PartTabella: 4 voci in ingresso, `problemi` in uscita)
 * edx = sizeof(PartTabella)
 *
 * Questa funzione non decide NIENTE. Copia la proposta in memoria kernel,
 * la converte nel tipo interno e la consegna a blk_ripartiziona(), che e'
 * l'unico punto in cui esistono le garanzie: nessuna partizione in uso,
 * validazione identica a quella della lettura, i 446 byte del codice di
 * avvio intatti, rilettura dei dispositivi.
 *
 * PERCHE' LA COPIA IN MEMORIA KERNEL E' OBBLIGATORIA, e non una cortesia:
 * la struttura utente resta scrivibile dal processo per tutto il tempo
 * della chiamata. Validare i numeri direttamente li' e poi scriverli sul
 * disco significa validare un valore e scriverne un altro — la tabella
 * finirebbe sul disco senza essere mai passata da mbr_valida().
 *
 * PERMESSI: come sys_reboot e sys_bootinstall, qualunque processo puo'
 * chiamarla. Non esiste ancora un concetto di utente in EX-OS, quindi non
 * c'e' nulla su cui basare un controllo. Cio' che protegge il sistema qui
 * non e' un permesso ma il conteggio degli usi: il disco da cui EX-OS sta
 * girando ha la sua partizione acquisita dalla root, e viene rifiutato.
 * ============================================================================= */
int32_t sys_partwrite(InterruptFrame *frame)
{
    if (!solo_root("partwrite")) return ERR(EPERM);

    uint32_t     disco = FR_A1(frame);
    PartTabella *utab  = (PartTabella *)FR_A2(frame);
    uint32_t     size  = FR_A3(frame);
    PartTabella  ktab;
    Partizione   voci[PARTWRITE_MAX_VOCI];
    uint32_t     problemi = 0;
    int32_t      r;
    int          i;

    if (size != sizeof(PartTabella))          return ERR(EINVAL);
    if (disco >= ATA_MAX_DEVICES)             return ERR(EINVAL);
    if (!syscall_verify_scrivi(utab, size))   return ERR(EFAULT);

    ktab = *utab;               /* la copia: vedi sopra */

    for (i = 0; i < PARTWRITE_MAX_VOCI; i++) {
        const PartVoce *v = &ktab.voce[i];

        voci[i].attiva  = (uint8_t)v->attiva;
        voci[i].tipo    = (uint8_t)v->tipo;
        voci[i].logica  = 0;            /* da qui si scrivono solo primarie */
        voci[i].numero  = (uint8_t)(i + 1);
        voci[i].inizio  = ((uint64_t)v->inizio_hi  << 32) | v->inizio_lo;
        voci[i].settori = ((uint64_t)v->settori_hi << 32) | v->settori_lo;
    }

    klog(LOG_INFO, "SYSCALL partwrite(hd%u)", disco);

    r = (int32_t)blk_ripartiziona((int)disco, voci, PARTWRITE_MAX_VOCI,
                                  &problemi);

    /* Il dettaglio del rifiuto torna indietro anche — soprattutto —
     * quando la chiamata fallisce. */
    utab->problemi = problemi;
    return r;
}

/* =============================================================================
 * SYS_BLKREAD (196) / SYS_BLKWRITE (197) -- Settori grezzi di una partizione
 *
 * Le condizioni e il perche' stanno in kernel/include/syscall.h, sopra
 * BLKIO_MAX_SETT. Qui c'e' il controllo, in un punto solo per entrambe:
 * scriverlo due volte significherebbe che un giorno le due divergono, e la
 * lettura permette cio' che la scrittura nega o viceversa.
 *
 * Ritorna l'indice del dispositivo, o un errno negativo.
 * ============================================================================= */
static int32_t blkio_apri(const char *unome, uint32_t lba, uint32_t n,
                          const void *ubuf, int per_scrittura, int *out_dev)
{
    const BlkDev *b;
    char          knome[BLKINFO_NOME_MAX];
    int           dev;

    if (n == 0 || n > BLKIO_MAX_SETT)                     return ERR(EINVAL);
    if (!syscall_verify_str(unome, BLKINFO_NOME_MAX))     return ERR(EFAULT);
    if (!(per_scrittura ? syscall_verify_ptr(ubuf, n * 512u) : syscall_verify_scrivi((void *)ubuf, n * 512u))) return ERR(EFAULT);

    kstrcpy(knome, unome, sizeof(knome));

    dev = blk_trova(knome);
    if (dev < 0) return ERR(ENOENT);

    b = blk_get(dev);
    if (b == NULL) return ERR(ENODEV);

    /* Solo le partizioni. E' questa riga — non un permesso, non un
     * controllo sull'LBA — che rende la tabella delle partizioni
     * irraggiungibile da userspace: il settore 0 sta fuori da ogni
     * finestra di tipo PART, e i dispositivi che lo contengono non sono
     * nominabili qui. */
    /* ! E I DISCHI SERVITI DA UN PROCESSO, che partizioni non sono.
     *
     * Una chiavetta USB e' quasi sempre un volume SENZA tabella delle
     * partizioni — un filesystem che comincia al settore 0. Applicarle la
     * riga qui sopra vorrebbe dire un sistema che sa leggere le chiavette e
     * non sa prepararne una: `mkfs` rifiuterebbe l'unico nome che quel
     * dispositivo ha.
     *
     * E cio' che la riga qui sopra protegge — la tabella delle partizioni —
     * su un dispositivo cosi' non c'e'. Quando ce n'e' una, il disco viene
     * registrato con le sue finestre di tipo PART, ed e' li' che si
     * formatta: scrivere sul disco INTERO resta una cosa che si fa
     * conoscendone il nome, non per sbaglio.
     *
     * ! IL PATTO E' DICHIARATO: un `mkfs usb0` su una chiavetta partizionata
     * le porta via la tabella. E' lo stesso patto di `dd` su Linux, ed e' il
     * prezzo di poter preparare un supporto rimovibile da dentro EX-OS. */
    if (b->tipo != BLK_TIPO_PART && b->tipo != BLK_TIPO_RING3) {
        klog(LOG_ERROR, "BLKIO: '%s' non e' una partizione: rifiutato", knome);
        return ERR(EPERM);
    }

    /* Una partizione montata ha una cache write-back sopra: scriverci
     * sotto vuol dire che il primo sync la ricopre con i settori vecchi,
     * e leggerla da' dati che non sono quelli che il filesystem crede di
     * avere. In entrambi i casi il danno e' silenzioso. */
    if (blk_occupato(dev)) {
        klog(LOG_ERROR, "BLKIO: '%s' e' montato: accesso grezzo rifiutato", knome);
        return ERR(EBUSY);
    }

    if (per_scrittura && b->sola_lettura) return ERR(EROFS);

    /* Il limite della finestra lo fa rispettare blk_read/blk_write. Qui si
     * anticipa solo per restituire l'errore giusto invece di un -1. */
    if (lba + n < lba || lba + n > b->settori) return ERR(EINVAL);

    *out_dev = dev;
    return 0;
}

int32_t sys_blkread(InterruptFrame *frame)
{
    if (!solo_root("blkread")) return ERR(EPERM);

    const char *unome = (const char *)FR_A1(frame);
    uint32_t    lba   = FR_A2(frame);
    uint32_t    n     = FR_A3(frame);
    uint8_t    *ubuf  = (uint8_t *)FR_A4(frame);
    uint8_t     sett[512];
    int32_t     r;
    int         dev;
    uint32_t    k, i;

    r = blkio_apri(unome, lba, n, ubuf, 0, &dev);
    if (r != 0) return r;

    /* Un settore per volta: il buffer di rimbalzo resta 512 byte
     * qualunque sia n, quindi il costo sullo stack kernel non dipende da
     * cio' che chiede il processo. */
    for (k = 0; k < n; k++) {
        if (blk_read(dev, lba + k, 1, sett) != 0) {
            klog(LOG_ERROR, "BLKIO: lettura fallita a lba %u", lba + k);
            return (k > 0) ? (int32_t)k : ERR(EIO);
        }
        for (i = 0; i < 512; i++) ubuf[k * 512 + i] = sett[i];
    }

    return (int32_t)n;
}

int32_t sys_blkwrite(InterruptFrame *frame)
{
    if (!solo_root("blkwrite")) return ERR(EPERM);

    const char *unome = (const char *)FR_A1(frame);
    uint32_t    lba   = FR_A2(frame);
    uint32_t    n     = FR_A3(frame);
    const uint8_t *ubuf = (const uint8_t *)FR_A4(frame);
    uint8_t     sett[512];
    int32_t     r;
    int         dev;
    uint32_t    k, i;

    r = blkio_apri(unome, lba, n, ubuf, 1, &dev);
    if (r != 0) return r;

    for (k = 0; k < n; k++) {
        /* La copia in memoria kernel PRIMA della scrittura non e' una
         * cortesia: il buffer utente resta scrivibile dal processo per
         * tutta la durata della chiamata, e passarlo direttamente al
         * driver significherebbe scrivere su disco byte che possono
         * cambiare mentre li si scrive. */
        for (i = 0; i < 512; i++) sett[i] = ubuf[k * 512 + i];

        if (blk_write(dev, lba + k, 1, sett) != 0) {
            klog(LOG_ERROR, "BLKIO: scrittura fallita a lba %u", lba + k);
            return (k > 0) ? (int32_t)k : ERR(EIO);
        }
    }

    blk_flush(dev);
    return (int32_t)n;
}

/* =============================================================================
 * SYS_TRUNCATE (92) -- Cambia la dimensione di un file
 *
 * ebx = percorso*   ecx = nuova dimensione in byte
 *
 * Allungare non alloca niente: lo spazio in mezzo diventa un buco che si
 * legge come zeri. Accorciare libera i blocchi in coda.
 * ============================================================================= */
static int32_t tronca_nome(const char *path, uint64_t dim)
{
    char    abs[PERCORSO_MAX];
    int32_t r;

    if ((int64_t)dim < 0) return ERR(EINVAL);
    if ((r = risolvi_utente(path, abs, sizeof(abs))) != 0) return r;
    r = vfs_truncate(abs, dim);
    klog(LOG_INFO, "SYSCALL truncate('%s', %u MB + %u) -> %d", abs, (uint32_t)(dim >> 20),
         (uint32_t)dim & 0xFFFFFu, r);
    return r;
}

int32_t sys_truncate(InterruptFrame *frame)
{ return tronca_nome((const char *)FR_A1(frame), (uint32_t)FR_A2(frame)); }

int32_t sys_truncate64(InterruptFrame *frame)
{ return tronca_nome((const char *)FR_A1(frame), COPPIA(FR_A2(frame), FR_A3(frame))); }

/* =============================================================================
 * SYS_REBOOT (88) -- Spegne, riavvia o ferma il sistema
 *
 * ebx = comando: EXOS_RB_POWEROFF / EXOS_RB_RESTART / EXOS_RB_HALT
 *
 * Non ritorna mai (se non con errore su comando non valido).
 *
 * PERCHÉ SERVE UNA SYSCALL: prima la shell eseguiva `cli; hlt` per halt e
 * `inb`/`outb` sulla porta 0x64 per reboot, direttamente nel proprio
 * codice ring3. Sono istruzioni PRIVILEGIATE: in ring3 sollevano #GP, e
 * il #GP finiva nel ramo di default di isr_handler() producendo un
 * KERNEL PANIC. Entrambi i comandi erano quindi rotti allo stesso modo.
 * La sequenza di arresto ora sta nel kernel (kernel/arch/x86/power.c),
 * dove quelle istruzioni sono legali, e include la sincronizzazione del
 * filesystem — che dalla shell non era comunque possibile fare.
 *
 * =============================================================================
 * ! CHI PUO' SPEGNERE: ROOT SEMPRE, E CHI E' DAVANTI ALLA MACCHINA.
 *
 * Questa era `solo_root`, ed era la risposta sbagliata alla domanda giusta.
 * Spegnere non e' un privilegio amministrativo: e' il gesto di chi ha il
 * computer davanti, e su quella macchina c'e' comunque il pulsante
 * dell'alimentazione. Negarlo all'utente normale non protegge niente — lo
 * costringe a staccare la corrente, che e' il modo PEGGIORE di spegnere,
 * perche' salta la sincronizzazione del filesystem che questa syscall fa.
 *
 * ! MA UNA SESSIONE REMOTA NON SPEGNE LA MACCHINA DI QUALCUN ALTRO. Ed e' la
 * distinzione che conta davvero: chi entra via telnet non ha il pulsante, non
 * vede chi sta lavorando alla console, e spegnendo interrompe il lavoro di una
 * persona che non ha chiesto niente. E' la stessa regola dei sistemi veri, che
 * concedono l'arresto alle sessioni LOCALI e non a quelle di rete.
 *
 * ! IL CRITERIO E' IL DESCRITTORE 0, e non «da dove viene la connessione».
 * Una sessione remota — telnet, o un terminale dentro una finestra — legge da
 * uno pseudo-terminale; una console vera e' FD_STDIN. Chiedere al descrittore
 * invece che al protocollo vuol dire che il giorno che arriva ssh la regola
 * vale gia', senza che nessuno se ne debba ricordare.
 *
 * ! E root RESTA ROOT: da remoto un amministratore spegne, perche' quello si'
 * che e' amministrazione.
 * ============================================================================= */
static uint32_t g_console_utente[VGA_N_CONSOLE];   /* see WHO SITS AT THE CONSOLES */

static int puo_spegnere(void)
{
    Process *self = proc_get_current();

    if (self == NULL || self->uid == 0) return 1;      /* root, o il kernel */

    /* Una console vera: chi ha la macchina davanti.
     * ! (0.367, debug/bug_PRIV001) AND IT IS HIM: fd 0 is inherited, and
     * every process started down a chain from the console had it - a daemon
     * that did setuid(1000), its children. Now the uid logged in at the
     * console this process belongs to, as console_ammette asks. */
    if (FDV(self, 0).type == FD_STDIN && self->console < VGA_N_CONSOLE &&
        g_console_utente[self->console] == self->uid) return 1;

    klog(LOG_WARN, "SYSCALL reboot: rifiutata al PID %u (uid %u): "
         "non e' root e non e' su una console di questa macchina",
         self->pid, self->uid);
    return 0;
}

int32_t sys_reboot(InterruptFrame *frame)
{
    if (!puo_spegnere()) return ERR(EPERM);

    uint32_t cmd  = FR_A1(frame);
    Process *self = proc_get_current();

    klog(LOG_INFO, "SYSCALL reboot(cmd=%u) richiesta da PID %u '%s'",
         cmd, self ? self->pid : 0, self ? self->name : "?");
    if (cmd != EXOS_RB_POWEROFF && cmd != EXOS_RB_RESTART && cmd != EXOS_RB_HALT)
        return ERR(EINVAL);

    /* ! ON PROCESSOR 0, BEFORE ANYTHING ELSE (0.320): the countdown and the
     * disks wait for the clock, which runs there (see sched_sul_primo). From
     * processor 1 the laptop stopped at "Spegnimento fra 3..." for good. */
    sched_sul_primo();

    /* ! THE PROGRAMS FIRST, THEN THE DISKS (0.279): a service such as MariaDB
     * writes its buffers when it gets SIGTERM, and those writes must be on
     * the disk before power_sync. Up to 30 seconds, then it goes on anyway:
     * a program that does not end must not keep the machine on. */
    segnali_arresto(30000);
    proc_chiudi_miei_fd();
    /* A program that just ended is a zombie holding its executable open
     * until init_reaper_task passes, every 100 ms: three rounds, or / is
     * busy with a file of a program that no longer exists. */
    sched_sleep(300);

    switch (cmd) {
        case EXOS_RB_POWEROFF: power_off();    /* non ritorna */
        case EXOS_RB_RESTART:  power_reboot(); /* non ritorna */
        case EXOS_RB_HALT:     power_halt();   /* non ritorna */
        default:
            return ERR(EINVAL);
    }
}

/* =============================================================================
 * SYS_IPC_SEND (220) -- Invia un messaggio a un altro processo
 *
 * ebx = dest_pid
 * ecx = type      (tipo applicativo del messaggio, libero per il chiamante)
 * edx = data*     (puntatore ai dati in userspace, può essere NULL se len=0)
 * esi = len       (byte da inviare, troncati a IPC_MSG_MAX_DATA)
 *
 * Il kernel copia i dati dal buffer utente a un buffer kernel prima di
 * qualunque operazione — mai un puntatore utente attraversa il confine
 * di processo. Ritorna 0 su successo, <0 su errore.
 * ============================================================================= */
/* =============================================================================
 * WHO SITS AT THE CONSOLES (0.359, voce 111 step 4b)
 *
 * One uid per console, CONSOLE_NESSUNO when nobody logged in there. login
 * writes it (root only) after the password and empties it when the shell is
 * gone; a session from telnet never writes it. The devices of the machine -
 * keyboard, mouse, audio, screen - take messages from root and from these
 * users only (IPC_FILTRO_CONSOLE): a user from the network does not read the
 * line typed at the console, nor the sudo password in it.
 *
 * ! EVERY CONSOLE COUNTS, NOT ONLY THE VISIBLE ONE: ExWin keeps its mouse and
 * screen while its user looks at a text console with Alt+F1.
 * ============================================================================= */
static uint32_t g_console_utente[VGA_N_CONSOLE] = {
    CONSOLE_NESSUNO, CONSOLE_NESSUNO, CONSOLE_NESSUNO, CONSOLE_NESSUNO, CONSOLE_NESSUNO
};

/* root, or a user logged in at one of the consoles */
static int console_ammette(uint32_t uid)
{
    uint32_t i;

    if (uid == 0) return 1;
    for (i = 0; i < VGA_N_CONSOLE; i++)
        if (g_console_utente[i] == uid) return 1;
    return 0;
}

static int ipc_filtro_ammette(const Process *dest, const Process *self)
{
    /* ! ROOT TOO, AS syscall.h PROMISES (0.378, voce 152): a program of the
     * Start menu started as root (<root=1>, ExPackage) draws on the desktop
     * of the user who started it; with "same uid only" it never found it */
    if (dest->ipc_filtro == IPC_FILTRO_MIO) return self->uid == 0 || self->uid == dest->uid;
    return console_ammette(self->uid);
}

/* SYS_IPC_FILTRO (280): ebx = IPC_FILTRO_*, for the caller's own mailbox. */
int32_t sys_ipc_filtro(InterruptFrame *frame)
{
    uint32_t modo = FR_A1(frame);
    Process *proc = proc_get_current();

    if (modo > IPC_FILTRO_MIO) return ERR(EINVAL);
    proc->ipc_filtro = modo;
    return 0;
}

/* SYS_CONSOLE_UTENTE (281): see syscall.h. */
int32_t sys_console_utente(InterruptFrame *frame)
{
    uint32_t azione = FR_A1(frame);
    uint32_t arg    = FR_A2(frame);
    Process *proc   = proc_get_current();

    if (azione == 0) {
        if (arg >= VGA_N_CONSOLE) return ERR(EINVAL);
        return g_console_utente[arg] == CONSOLE_NESSUNO ? -1 : (int32_t)g_console_utente[arg];
    }
    if (proc->uid != 0) return ERR(EPERM);
    if (proc->console >= VGA_N_CONSOLE) return ERR(EINVAL);
    if (azione == 1) {
        g_console_utente[proc->console] = arg;
        klog(LOG_INFO, "CONSOLE %u: entra l'uid %u", proc->console, arg);
        return 0;
    }
    if (azione == 2) {
        if (g_console_utente[proc->console] != CONSOLE_NESSUNO)
            klog(LOG_INFO, "CONSOLE %u: esce l'uid %u", proc->console,
                 g_console_utente[proc->console]);
        g_console_utente[proc->console] = CONSOLE_NESSUNO;
        return 0;
    }
    return ERR(EINVAL);
}

int32_t sys_ipc_send(InterruptFrame *frame)
{
    uint32_t    dest_pid = FR_A1(frame);
    uint32_t    type     = FR_A2(frame);
    const void *data     = (const void *)FR_A3(frame);
    uint32_t    len       = FR_A4(frame);

    if (len > IPC_MSG_MAX_DATA) len = IPC_MSG_MAX_DATA;

    if (data != NULL && len > 0 && !syscall_verify_ptr(data, len)) {
        return ERR(EFAULT);
    }

    /* ! THE FILTER IS LOOKED AT HERE, NOT IN ipc_send (0.359, voce 111 4b):
     * this is the only door from user space, and there the current process
     * IS the sender. ipc_send is also called by the kernel on behalf of
     * nobody in particular. */
    {
        Process *self = proc_get_current();
        Process *dest = proc_get_by_pid(dest_pid);

        if (dest != NULL && dest->ipc_filtro != IPC_FILTRO_APERTO &&
            self->uid != 0 && !ipc_filtro_ammette(dest, self)) {
            if (self->ipc_rifiuti++ < 3)
                klog(LOG_WARN, "IPC: PID %u (uid %u) non puo' scrivere a PID %u (%s): %s",
                     self->pid, self->uid, dest->pid, dest->name,
                     dest->ipc_filtro == IPC_FILTRO_CONSOLE
                         ? "solo root e chi siede alla console"
                         : "solo root e il suo utente");
            return ERR(EPERM);
        }
    }

    /* (D42 step 3) a filtered process talks to ip.drv only in the socket
     * families its filter let through (seccomp_rete_ammette) */
    {
        Process *self = proc_get_current();

        if (self->sc_modo != 0 && (int32_t)dest_pid == ipc_lookup("ip") &&
            !seccomp_rete_ammette(self, type))
            return ERR(EPERM);
    }

    int32_t ret = ipc_send(dest_pid, type, data, len);
    klog(LOG_DEBUG, "SYSCALL ipc_send(dest=%u, type=%u, len=%u) -> %d",
         dest_pid, type, len, ret);
    return ret;
}

/* =============================================================================
 * SYS_IPC_RECV (221) -- Riceve il prossimo messaggio dalla propria mailbox
 *
 * ebx = out_meta*  (IpcMessage*: sender_pid/type/len — solo header, opzionale)
 * ecx = buf*       (buffer utente dove copiare il payload, opzionale)
 * edx = buf_len    (dimensione del buffer utente)
 *
 * Blocca finché non arriva un messaggio. Ritorna 0 su successo (mai <0
 * in questa implementazione, dato che il processo chiamante esiste per
 * definizione mentre esegue la propria syscall).
 * ============================================================================= */
int32_t sys_ipc_recv(InterruptFrame *frame)
{
    IpcMessage *out_meta = (IpcMessage *)FR_A1(frame);
    void       *buf      = (void *)FR_A2(frame);
    uint32_t    buf_len  = FR_A3(frame);

    /* =========================================================================
     * ! SI VERIFICA E SI COPIA SOLO L'INTESTAZIONE, NON TUTTA LA STRUTTURA.
     *
     * Prima qui c'era `*out_meta = kmeta;`, che copiava nello spazio utente
     * l'intera IpcMessage — array data[] compreso — obbligando la copia
     * userspace della struttura a essere grande uguale. Erano 512 byte di
     * traffico a ogni ricezione per un campo che nessun chiamante legge:
     * il payload arriva nel buffer separato passato in ECX.
     *
     * Da quando il limite dei messaggi è salito a 1536 (un frame Ethernet
     * intero) quella copia sarebbe diventata di 1.5 KB, pagata da ogni
     * driver a ogni messaggio. Ora la IpcMessage dello spazio utente ha i
     * soli tre campi di intestazione, e la verifica del puntatore misura
     * quello che davvero scriviamo: verificare 1548 byte per scriverne 12
     * rifiuterebbe una struttura perfettamente valida vicino alla fine
     * dello spazio utente.
     * ========================================================================= */
    const uint32_t META_LEN = 3 * sizeof(uint32_t);

    if (out_meta != NULL && !syscall_verify_scrivi(out_meta, META_LEN)) {
        return ERR(EFAULT);
    }
    if (buf != NULL && buf_len > 0 && !syscall_verify_scrivi(buf, buf_len)) {
        return ERR(EFAULT);
    }

    IpcMessage kmeta;
    int32_t ret = ipc_recv(&kmeta, buf, buf_len);
    if (ret == 0 && out_meta != NULL) {
        out_meta->sender_pid = kmeta.sender_pid;
        out_meta->tipo       = kmeta.tipo;
        out_meta->len        = kmeta.len;
    }
    return ret;
}

/* =============================================================================
 * SYS_IPC_RECV_TMO (228) -- ipc_recv con scadenza
 *
 * ebx = IpcMessage* (uscita, opzionale)
 * ecx = buf*
 * edx = buf_len
 * esi = timeout in millisecondi (0 = attesa senza scadenza)
 *
 * Ritorna 0, -ETIMEDOUT se la scadenza è passata a mailbox vuota, o un
 * altro errno negativo.
 * ============================================================================= */
int32_t sys_ipc_recv_seg(InterruptFrame *frame) { return sys_ipc_recv_tmo(frame); }

int32_t sys_ipc_recv_tmo(InterruptFrame *frame)
{
    IpcMessage *out_meta   = (IpcMessage *)FR_A1(frame);
    void       *buf        = (void *)FR_A2(frame);
    uint32_t    buf_len    = FR_A3(frame);
    uint32_t    timeout_ms = FR_A4(frame);

    /* Solo l'intestazione, come in sys_ipc_recv: il perché è là. */
    const uint32_t META_LEN = 3 * sizeof(uint32_t);

    if (out_meta != NULL && !syscall_verify_scrivi(out_meta, META_LEN)) {
        return ERR(EFAULT);
    }
    if (buf != NULL && buf_len > 0 && !syscall_verify_scrivi(buf, buf_len)) {
        return ERR(EFAULT);
    }

    IpcMessage kmeta;
    int32_t ret = (FR_NUM(frame) == SYS_IPC_RECV_SEG || FR_NUM(frame) == SYS_IPC_RECV_SEG_R)
                  ? ipc_recv_segnale(&kmeta, buf, buf_len, timeout_ms)
                  : ipc_recv_timeout(&kmeta, buf, buf_len, timeout_ms);
    if (ret == 0 && out_meta != NULL) {
        out_meta->sender_pid = kmeta.sender_pid;
        out_meta->tipo       = kmeta.tipo;
        out_meta->len        = kmeta.len;
    }
    return ret;
}

/* =============================================================================
 * SYS_IPC_RECV_CHI (275, kernel 0.356, voce 111) -- ipc_recv_timeout with the
 * sender's uid and gid, stamped by the kernel at ipc_send
 *
 * ebx = IpcChi* (out, optional): sender_pid, tipo, len, uid, gid
 * ecx = buf*, edx = buf_len, esi = timeout ms (0 = none)
 * ============================================================================= */
int32_t sys_ipc_recv_chi(InterruptFrame *frame)
{
    uint32_t   *out        = (uint32_t *)FR_A1(frame);
    void       *buf        = (void *)FR_A2(frame);
    uint32_t    buf_len    = FR_A3(frame);
    uint32_t    timeout_ms = FR_A4(frame);
    const uint32_t CHI_LEN = 5 * sizeof(uint32_t);

    if (out != NULL && !syscall_verify_scrivi(out, CHI_LEN)) return ERR(EFAULT);
    if (buf != NULL && buf_len > 0 && !syscall_verify_scrivi(buf, buf_len)) return ERR(EFAULT);

    IpcMessage kmeta;
    int32_t ret = ipc_recv_timeout(&kmeta, buf, buf_len, timeout_ms);
    if (ret == 0 && out != NULL) {
        out[0] = kmeta.sender_pid;
        out[1] = kmeta.tipo;
        out[2] = kmeta.len;
        out[3] = kmeta.sender_uid;
        out[4] = kmeta.sender_gid;
    }
    return ret;
}

/* =============================================================================
 * SYS_TIME (13) -- Data e ora dall'orologio CMOS
 *
 * ebx = RtcTime*
 *
 * Ritorna 0, -EFAULT se il puntatore non è valido, -ENODEV se
 * l'orologio non risponde o dà una data impossibile.
 * ============================================================================= */
int32_t sys_time(InterruptFrame *frame)
{
    RtcTime *out = (RtcTime *)FR_A1(frame);

    if (!syscall_verify_scrivi(out, sizeof(RtcTime))) return ERR(EFAULT);

    RtcTime t;
    if (rtc_read(&t) != 0) return ERR(ENODEV);

    *out = t;
    return 0;
}

/* =============================================================================
 * SYS_TIME_SET (213) -- Rimette l'orologio CMOS
 *
 * ebx = const RtcTime*
 *
 * ! E' DI root. Vedi il commento accanto al numero, in kernel/include/syscall.h.
 *
 * ! E LA DATA SI VALIDA DUE VOLTE, qui e dentro rtc_write. Non e' una
 * ripetizione inutile: qui si distingue -EINVAL (la data non esiste) da
 * -ENODEV (il chip non risponde), e rtc_write rende -1 per tutt'e due. Senza
 * il controllo qui, chi scrive «31 febbraio» si sentirebbe rispondere che
 * l'orologio e' rotto.
 * ============================================================================= */
int32_t sys_time_set(InterruptFrame *frame)
{
    const RtcTime *in = (const RtcTime *)FR_A1(frame);
    RtcTime t;

    if (!syscall_verify_ptr((void *)in, sizeof(RtcTime))) return ERR(EFAULT);
    if (!solo_root("time_set")) return ERR(EPERM);

    t = *in;

    if (t.anno < 1980 || t.anno > 2099) return ERR(EINVAL);
    if (t.mese < 1 || t.mese > 12) return ERR(EINVAL);
    if (t.giorno < 1 || t.giorno > 31) return ERR(EINVAL);
    if (t.ora > 23 || t.minuto > 59 || t.secondo > 59) return ERR(EINVAL);

    if (rtc_write(&t) != 0) {
        /* Il chip ha detto di no. O e' assente, o il giorno non esiste in
         * quel mese — l'unico controllo che qui sopra non si fa, perche'
         * vuole l'anno bisestile. */
        RtcTime prova;

        if (rtc_read(&prova) != 0) return ERR(ENODEV);
        return ERR(EINVAL);
    }

    klog(LOG_INFO, "SYSCALL time_set: orologio rimesso a %u-%02u-%02u %02u:%02u:%02u",
         t.anno, t.mese, t.giorno, t.ora, t.minuto, t.secondo);
    return 0;
}

/* SYS_FUSO (270), SYS_FUSO_SET (271): the time zone, see syscall.h. */
int32_t sys_fuso(InterruptFrame *frame)
{
    int32_t *out = (int32_t *)FR_A1(frame);

    if (!syscall_verify_scrivi(out, 2 * sizeof(int32_t))) return ERR(EFAULT);
    rtc_fuso(&out[0], &out[1]);
    return 0;
}

int32_t sys_fuso_set(InterruptFrame *frame)
{
    int32_t minuti = (int32_t)FR_A1(frame), ue = (int32_t)FR_A2(frame);

    if (!solo_root("fuso_set")) return ERR(EPERM);
    if (rtc_fuso_metti(minuti, ue) != 0) return ERR(EINVAL);
    klog(LOG_INFO, "SYSCALL fuso_set: %d minuti da UTC, ora legale %s", minuti, ue ? "europea" : "mai");
    return 0;
}

/* =============================================================================
 * SYS_IPC_REGISTER (222) -- Registra il processo chiamante come servizio
 *
 * ebx = name*   (stringa null-terminated, max IPC_NAME_LEN-1 caratteri)
 *
 * Usata da driver e servizi all'avvio per farsi trovare dai client
 * tramite nome invece che PID (assegnato dinamicamente). Ritorna 0 su
 * successo, -EEXIST se il nome è già registrato da un processo vivo.
 * ============================================================================= */
int32_t sys_ipc_register(InterruptFrame *frame)
{
    const char *name = (const char *)FR_A1(frame);

    if (!syscall_verify_str(name, IPC_NAME_LEN)) return ERR(EFAULT);

    int32_t ret = ipc_register(name);
    klog(LOG_INFO, "SYSCALL ipc_register('%s') PID=%u -> %d",
         name, proc_get_current()->pid, ret);
    return ret;
}

/* =============================================================================
 * SYS_IPC_LOOKUP (223) -- Cerca il PID del servizio registrato con 'name'
 *
 * ebx = name*
 *
 * Ritorna il PID (>0) su successo, -ENOENT se nessun processo vivo ha
 * registrato quel nome.
 * ============================================================================= */
int32_t sys_ipc_lookup(InterruptFrame *frame)
{
    const char *name = (const char *)FR_A1(frame);

    if (!syscall_verify_str(name, IPC_NAME_LEN)) return ERR(EFAULT);

    return ipc_lookup(name);
}

/* =============================================================================
 * SYS_IRQ_BIND (224) -- Rivendica un IRQ hardware per il processo chiamante
 *
 * ebx = numero IRQ (0-15)
 *
 * Da questo momento, gli interrupt hardware su quell'IRQ arrivano come
 * messaggi IPC nella mailbox del chiamante (sender_pid=0, type=0xFFFFFFFF,
 * payload=uint32_t col numero IRQ) invece di essere ignorati dal kernel.
 * Un solo processo vivo alla volta può rivendicare un dato IRQ.
 * ============================================================================= */
int32_t sys_irq_bind(InterruptFrame *frame)
{
    uint8_t irq = (uint8_t)FR_A1(frame);
    uint32_t pid = proc_get_current()->pid;

    /* ! ANYBODY COULD OWN A LINE (analisi voce 13): irq_bind(1) and never
     * irq_done, and the keyboard was masked for good. Drivers only, as
     * ioport_bind, dma_alloc and mmio_map. */
    if (!e_un_driver(proc_get_current(), "irq_bind")) return ERR(EPERM);

    int32_t ret = irq_bind_process(irq, pid);
    klog(LOG_INFO, "SYSCALL irq_bind(irq=%u) PID=%u -> %d", irq, pid, ret);
    return ret;
}

/* =============================================================================
 * e_un_driver — il varco verso l'hardware, in un posto solo
 *
 * Lo attraversano ioport_bind, dma_alloc e mmio_map: le tre syscall con cui
 * un processo ring 3 tocca un dispositivo invece di chiedere a qualcuno di
 * toccarlo per lui. Chi passa lo decide il CARICATORE guardando il nome
 * dell'eseguibile (*.drv, vedi percorso_di_driver in kernel/loader/elf.c —
 * li' c'e' anche cosa questo criterio NON garantisce).
 *
 * ! IL CRITERIO DI PRIMA ERA CIRCOLARE, e vale la pena scriverlo perche' da
 * fuori sembrava un controllo. dma_alloc e mmio_map chiedevano
 * `io_port_count != 0`, cioe' «hai gia' delle porte I/O?»; ma le porte le
 * dava ioport_bind, che non controllava NIENTE. Due righe:
 *
 *     ioport_bind(0x3F8, 1);      // nessuno chiede chi sei
 *     mmio_map(&zona);            // e adesso sei un driver
 *
 * e un programma qualunque mappava i registri di un dispositivo qualunque.
 * Non era una difesa: era un passaggio in piu'.
 *
 * ! E SBAGLIAVA ANCHE NELL'ALTRO VERSO, che e' il motivo per cui e' stato
 * rifatto adesso e non un giorno qualsiasi: un framebuffer NON HA porte I/O.
 * Con quel criterio il server grafico — il primo utente vero di mmio_map —
 * non avrebbe potuto mappare i propri registri se non prendendosi delle
 * porte altrui per finta. Vedi DIREZIONE.md, gradino 0.
 * ============================================================================= */
static int e_un_driver(Process *p, const char *chi)
{
    /* =========================================================================
     * ! IL NOME NON BASTA: SERVE ANCHE ESSERE root. Aggiunto il 17 agosto 2026,
     * lo stesso giorno in cui i permessi hanno cominciato a mordere.
     *
     * `is_driver` lo accende il caricatore guardando SOLO il nome del file. E
     * i driver installati sono 0755: un utente normale poteva eseguire
     * /dev/ide.drv, ottenere il varco, e con ioport_bind parlare direttamente
     * al controller del disco — cioe' leggere e scrivere qualunque settore
     * SENZA passare da un solo controllo di permesso.
     *
     * ! ERA LA STESSA FORMA DEL DIFETTO DI blkwrite, un piano piu' sotto: un
     * controllo accurato sui file accanto a una porta che non chiede niente.
     * La domanda da farsi dopo ogni controllo nuovo non e' «questo e' giusto?»
     * ma «esiste un'altra strada per ottenere la stessa cosa?».
     *
     * ! E LA CONSEGUENZA E' DICHIARATA: un utente normale non puo' avviare il
     * server grafico con `exwin`. Per quello c'e' SYS_FB_MAP, che mappa SOLO
     * il framebuffer e non da' nessuna porta — una capacita' stretta al posto
     * di una larga, che e' il modo giusto di risolvere questo genere di cose.
     * ========================================================================= */
    if (p != NULL && p->is_driver && p->uid == 0) return 1;

    if (p != NULL && p->is_driver && p->uid != 0) {
        klog(LOG_WARN, "SYSCALL %s: PID %u e' un driver ma gira come uid %u - "
             "il varco dei driver e' di root", chi, p->pid, p->uid);
        return 0;
    }

    /* Il motivo va detto per intero: «permesso negato» su una syscall che il
     * driver ha appena chiamato manda a cercare il guasto nel driver. Qui il
     * guasto e' quasi sempre un eseguibile installato nel posto sbagliato. */
    klog(LOG_WARN, "SYSCALL %s: PID %u non e' un driver - l'eseguibile non si "
         "chiama *.drv, rifiutato", chi, (p != NULL) ? p->pid : 0);
    return 0;
}

/* =============================================================================
 * ONE CARD, ONE DRIVER (kernel 0.374, voce 133) - who holds which ports and
 * which MMIO windows
 *
 * Until 0.373 ioport_bind and mmio_map checked WHO asked (e_un_driver) but
 * not WHAT was already taken: a second e1000.drv started by `netdetect -c`
 * mapped the BAR of the card the first one was driving, reset it, and the
 * first one was left deaf with nobody saying anything. The drivers got a
 * check of their own (net_gia_servito); this is the one for every driver,
 * present and future.
 *
 * Rules:
 *   - a window of a card belongs to the first thread group that asks; a
 *     second group gets EBUSY and a line in the log naming the owner;
 *   - both may have it if BOTH declared it shareable (IOPORT_CONDIVISA in
 *     the count, MMIO_CONDIVISA in MmioZona.byte): the video drivers, dpms
 *     and sonda, which look at the same card on purpose;
 *   - the system's own ranges are nobody's card and stay common (PCI
 *     configuration, VGA, keyboard controller and EC, CMOS, ISA DMA), as is
 *     the legacy hole 0xA0000-0xFFFFF (VGA memory, option ROMs);
 *   - a dead group loses its windows: at reap (hw_risorse_rilascia) and,
 *     in case nobody reaped yet, when somebody else asks.
 * A list, no fixed number of entries.
 * ============================================================================= */
typedef struct HwRisorsa {
    struct HwRisorsa *succ;
    uint32_t          tgid;
    uint32_t          tipo;         /* HW_PORTE or HW_MMIO */
    paddr_t           base, fine;   /* [base, fine) */
    uint32_t          condivisa;
} HwRisorsa;

#define HW_PORTE 0u
#define HW_MMIO  1u

static HwRisorsa   *g_hw;
static volatile int g_hw_ll;

/* The PC's own ports, shared by design (not a card). */
static const struct { uint16_t base, fine; } g_porte_di_sistema[] = {
    { 0x0000, 0x0020 },     /* DMA 8 bit (sb)                        */
    { 0x0060, 0x0070 },     /* keyboard controller, EC 0x62/0x66      */
    { 0x0070, 0x0078 },     /* CMOS and its second bank (ar5k)        */
    { 0x0080, 0x0090 },     /* DMA page registers                    */
    { 0x00C0, 0x00E0 },     /* DMA 16 bit                            */
    { 0x03B0, 0x03E0 },     /* VGA: every video driver, dpms, sonda   */
    { 0x0CF8, 0x0D00 },     /* PCI configuration: every PCI driver    */
};

static int hw_di_sistema(uint32_t tipo, paddr_t base, paddr_t fine)
{
    uint32_t i;

    if (tipo == HW_MMIO) return base >= 0xA0000u && fine <= 0x100000u;
    for (i = 0; i < sizeof(g_porte_di_sistema) / sizeof(g_porte_di_sistema[0]); i++)
        if (base >= g_porte_di_sistema[i].base && fine <= g_porte_di_sistema[i].fine)
            return 1;
    return 0;
}

static uintptr_t hw_prendi(void)
{
    uintptr_t fl = read_eflags();

    interrupts_disable();
    while (__sync_lock_test_and_set(&g_hw_ll, 1)) __asm__ volatile("pause");
    return fl;
}

static void hw_lascia(uintptr_t fl)
{
    __sync_lock_release(&g_hw_ll);
    if (fl & 0x200u) interrupts_enable();
}

/* 0 = granted (and written down), -EBUSY = another live group holds it. */
static int32_t hw_rivendica(Process *self, uint32_t tipo, paddr_t base,
                            paddr_t fine, uint32_t condivisa)
{
    HwRisorsa *nuova, **pp, *morta = NULL;
    uint32_t   tgid = self->tgid ? self->tgid : self->pid;
    uint32_t   altro = 0;
    paddr_t    altro_base = 0, altro_fine = 0;
    uintptr_t  fl;

    if (hw_di_sistema(tipo, base, fine)) return 0;

    nuova = (HwRisorsa *)kmalloc(sizeof(HwRisorsa));   /* outside the lock */
    if (nuova == NULL) return ERR(ENOMEM);

    fl = hw_prendi();
    pp = &g_hw;
    while (*pp) {
        HwRisorsa *r = *pp;

        if (r->tipo != tipo || r->fine <= base || r->base >= fine ||
            r->tgid == tgid) { pp = &r->succ; continue; }
        if (proc_gruppo_vivi(r->tgid) == 0) {           /* nobody reaped it */
            *pp = r->succ;
            r->succ = morta;
            morta = r;
            continue;
        }
        if (!(condivisa && r->condivisa)) {
            altro = r->tgid; altro_base = r->base; altro_fine = r->fine;
            break;
        }
        pp = &r->succ;
    }
    if (altro == 0) {
        HwRisorsa *r;

        for (r = g_hw; r; r = r->succ)                 /* asked again */
            if (r->tgid == tgid && r->tipo == tipo && r->base == base &&
                r->fine == fine) break;
        if (r) {
            r->condivisa = condivisa;
        } else {
            nuova->tgid = tgid; nuova->tipo = tipo;
            nuova->base = base; nuova->fine = fine;
            nuova->condivisa = condivisa;
            nuova->succ = g_hw;
            g_hw = nuova;
            nuova = NULL;
        }
    }
    hw_lascia(fl);

    if (nuova) kfree(nuova);
    while (morta) { HwRisorsa *r = morta; morta = r->succ; kfree(r); }
    if (altro == 0) return 0;

    {
        Process    *o = proc_get_by_pid(altro);
        const char *nome = (o != NULL) ? o->name : "?";

        klog(LOG_WARN, "SYSCALL %s(0x%x-0x%x): PID %u (%s) rifiutato, la "
             "scheda e' gia' del processo %u (%s, 0x%x-0x%x)",
             tipo == HW_PORTE ? "ioport_bind" : "mmio_map", (uint32_t)base, (uint32_t)(fine - 1u),
             self->pid, self->name, altro, nome, (uint32_t)altro_base, (uint32_t)(altro_fine - 1u));
    }
    return ERR(EBUSY);
}

/* At reap: the group of `tgid` has no live member left. */
void hw_risorse_rilascia(uint32_t tgid)
{
    HwRisorsa *libere = NULL, **pp;
    uintptr_t  fl;

    if (tgid == 0) return;
    fl = hw_prendi();
    pp = &g_hw;
    while (*pp) {
        HwRisorsa *r = *pp;

        if (r->tgid == tgid) { *pp = r->succ; r->succ = libere; libere = r; }
        else pp = &r->succ;
    }
    hw_lascia(fl);
    while (libere) { HwRisorsa *r = libere; libere = r->succ; kfree(r); }
}

/* =============================================================================
 * SYS_IOPORT_BIND (225) -- Richiede l'accesso a un range di porte I/O
 *
 * ebx = base (indirizzo porta iniziale)
 * ecx = count (numero di porte consecutive, es. 8 per 0x60-0x67)
 *
 * Un solo range contiguo per processo — chiamate successive sovrascrivono
 * il range precedente. Nessuna verifica di conflitto con altri processi:
 * a differenza degli IRQ, più driver che condividono un bus (es. master
 * e slave PIC) potrebbero legittimamente necessitare porte overlappanti;
 * l'isolamento reale è che un processo può toccare SOLO le porte per cui
 * ha chiamato questa bind, mai porte arbitrarie.
 *
 * ! SOLO I DRIVER, DA AGOSTO 2026. Prima chiunque poteva chiamarla, e
 * l'isolamento descritto qui sopra proteggeva soltanto dalle porte NON
 * rivendicate: bastava rivendicare quelle giuste. Con 0xCF8/0xCFC si
 * riprogrammano le BAR di qualunque dispositivo PCI, con 0x1F0 si scrive
 * sul disco sotto il filesystem. Una porta I/O e' pericolosa quanto un
 * registro mappato in memoria, quindi passa dallo stesso varco.
 * ============================================================================= */
int32_t sys_ioport_bind(InterruptFrame *frame)
{
    uint32_t base  = FR_A1(frame);
    uint32_t count = FR_A2(frame) & ~IOPORT_CONDIVISA;
    uint32_t cond  = (FR_A2(frame) & IOPORT_CONDIVISA) ? 1u : 0u;
    Process *self  = proc_get_current();
    uint32_t i;
    int32_t  rc;

    if (!e_un_driver(self, "ioport_bind")) return ERR(EPERM);

    if (base > 0xFFFF || count == 0 || base + count > 0x10000) {
        return ERR(EINVAL);
    }

    /* ! ROOM FIRST, THEN THE CLAIM (30 November 2026). The claim came
     * first, and a window refused afterwards (no room) stayed claimed: the
     * card was nobody's to use and every other driver got EBUSY
     * (tools/prova_hw_proprieta.sh). The list doubles; it is swapped with
     * interrupts off because sched_switch_to reads it (ioport_mappa_per). */
    for (i = 0; i < self->io_finestre_n; i++)
        if (self->io_finestre[i].base == base && self->io_finestre[i].count == count) break;
    if (i == self->io_finestre_n && self->io_finestre_n >= self->io_finestre_posti) {
        uint32_t    posti = self->io_finestre_posti ? self->io_finestre_posti * 2u : 4u;
        IoFinestra *nuove = (IoFinestra *)kmalloc(posti * sizeof(IoFinestra));
        IoFinestra *vecchie;
        uintptr_t   flag;

        if (nuove == NULL) return ERR(ENOMEM);
        flag = read_eflags();
        interrupts_disable();
        for (i = 0; i < self->io_finestre_n; i++) nuove[i] = self->io_finestre[i];
        vecchie = self->io_finestre;
        self->io_finestre = nuove;
        self->io_finestre_posti = posti;
        if (flag & 0x200u) interrupts_enable();
        if (vecchie) kfree(vecchie);
    }

    /* one card, one driver (0.374): see hw_rivendica */
    rc = hw_rivendica(self, HW_PORTE, base, base + count, cond);
    if (rc != 0) return rc;

    /* ! SI AGGIUNGE, NON SI SOSTITUISCE — dal 1 settembre 2026. Il perche'
     * per esteso sta accanto a io_finestre in kernel/include/sched.h: un
     * driver audio ISA deve toccare quattro isole di porte lontane fra
     * loro, e coprirle con un intervallo solo vorrebbe dire dargli anche
     * il PIC e il timer.
     *
     * Chi chiama una volta sola — cioe' ogni driver scritto prima di
     * oggi — ottiene esattamente cio' che otteneva prima. */

    /* La stessa finestra chiesta due volte non ne consuma una seconda: un
     * driver che riprova dopo un reset non deve esaurire il posto. */
    for (i = 0; i < self->io_finestre_n; i++) {
        if (self->io_finestre[i].base  == base &&
            self->io_finestre[i].count == count) return 0;
    }

    self->io_finestre[self->io_finestre_n].base  = base;
    self->io_finestre[self->io_finestre_n].count = count;
    self->io_finestre_n++;
    /* a window asked after ioport_diretto is direct too, at once */
    if (self->io_diretto) {
        uintptr_t flag = read_eflags();

        interrupts_disable();
        gdt_porte_apri(base, count);
        if (flag & 0x200u) interrupts_enable();
    }

    klog(LOG_INFO, "SYSCALL ioport_bind(base=0x%x, count=%u) PID=%u "
         "[finestra %u]", base, count, self->pid, self->io_finestre_n);
    return 0;
}

/* The I/O bitmap of THIS processor for `p` (0.324): every port closed,
 * then the windows of `p` open if it asked for it. From sched_switch_to
 * and from the calls that change them, interrupts off. */
void ioport_mappa_per(const Process *p)
{
    uint32_t i;

    gdt_porte_chiudi();
    if (p == NULL || !p->io_diretto) return;
    for (i = 0; i < p->io_finestre_n; i++)
        gdt_porte_apri(p->io_finestre[i].base, p->io_finestre[i].count);
}

/* SYS_IOPORT_DIRETTO (267): see syscall.h. */
int32_t sys_ioport_diretto(InterruptFrame *frame)
{
    uint32_t  acceso = FR_A1(frame) ? 1u : 0u;
    Process  *self   = proc_get_current();
    uintptr_t flag;

    if (!e_un_driver(self, "ioport_diretto")) return ERR(EPERM);
    if (acceso && self->io_finestre_n == 0) return ERR(EINVAL);
    flag = read_eflags();
    interrupts_disable();
    self->io_diretto = acceso;
    ioport_mappa_per(self);         /* on this processor, now */
    if (flag & 0x200u) interrupts_enable();
    klog(LOG_INFO, "SYSCALL ioport_diretto(%u) PID=%u, %u finestre", acceso,
         self->pid, self->io_finestre_n);
    return 0;
}

/* ioperm's windows: room for one more (they double) - false = no memory */
static int ioperm_posto(Process *p)
{
    IoFinestra *nuove, *vecchie;
    uint32_t    posti, i;
    uintptr_t   flag;

    if (p->io_finestre_n < p->io_finestre_posti) return 1;
    posti = p->io_finestre_posti ? p->io_finestre_posti * 2u : 4u;
    nuove = (IoFinestra *)kmalloc(posti * sizeof(IoFinestra));
    if (nuove == NULL) return 0;
    flag = read_eflags();
    interrupts_disable();
    for (i = 0; i < p->io_finestre_n; i++) nuove[i] = p->io_finestre[i];
    vecchie = p->io_finestre;
    p->io_finestre = nuove;
    p->io_finestre_posti = posti;
    if (flag & 0x200u) interrupts_enable();
    if (vecchie) kfree(vecchie);
    return 1;
}

/* SYS_IOPERM (310): see syscall.h */
int32_t sys_ioperm(InterruptFrame *frame)
{
    uint32_t  da = FR_A1(frame), n = FR_A2(frame), su = FR_A3(frame) ? 1u : 0u;
    uint32_t  a, i;
    Process  *self = proc_get_current();
    uintptr_t flag;

    if (self == NULL) return ERR(ESRCH);
    if (da > 0x10000u || n > 0x10000u - da) return ERR(EINVAL);
    if (self->uid != 0) return ERR(EPERM);
    /* a driver's claimed windows are not ioperm's to cut or to hand down */
    if (self->is_driver) return ERR(EPERM);
    if (n == 0) return 0;
    a = da + n;

    if (su) {
        for (i = 0; i < self->io_finestre_n; i++)
            if (self->io_finestre[i].base <= da &&
                self->io_finestre[i].base + self->io_finestre[i].count >= a) break;
        if (i == self->io_finestre_n) {
            if (!ioperm_posto(self)) return ERR(ENOMEM);
            self->io_finestre[self->io_finestre_n].base  = da;
            self->io_finestre[self->io_finestre_n].count = n;
            self->io_finestre_n++;
        }
    } else {
        /* every window loses [da, a): the part before stays, the part
         * after becomes a window of its own */
        for (i = 0; i < self->io_finestre_n; ) {
            uint32_t b = self->io_finestre[i].base;
            uint32_t e = b + self->io_finestre[i].count;

            if (e <= da || b >= a) { i++; continue; }
            if (b < da && e > a) {
                if (!ioperm_posto(self)) return ERR(ENOMEM);
                self->io_finestre[self->io_finestre_n].base  = a;
                self->io_finestre[self->io_finestre_n].count = e - a;
                self->io_finestre_n++;
                self->io_finestre[i].count = da - b;
                i++;
            } else if (b < da) {
                self->io_finestre[i].count = da - b; i++;
            } else if (e > a) {
                self->io_finestre[i].base = a; self->io_finestre[i].count = e - a; i++;
            } else {
                self->io_finestre[i] = self->io_finestre[--self->io_finestre_n];
            }
        }
    }
    flag = read_eflags();
    interrupts_disable();
    self->io_ioperm = self->io_finestre_n != 0;
    self->io_diretto = self->io_finestre_n != 0;
    ioport_mappa_per(self);         /* on this processor, now */
    if (flag & 0x200u) interrupts_enable();
    klog(LOG_INFO, "SYSCALL ioperm(0x%x, %u, %u) PID=%u, %u finestre", da, n, su,
         self->pid, self->io_finestre_n);
    return 0;
}

/* fork, spawn and a new thread take ioperm's windows, as Linux (0.389) */
void ioport_eredita(Process *figlio, const Process *padre)
{
    uint32_t i;

    if (figlio == NULL || padre == NULL || !padre->io_ioperm) return;
    for (i = 0; i < padre->io_finestre_n; i++) {
        if (!ioperm_posto(figlio)) return;          /* no memory: no ports */
        figlio->io_finestre[figlio->io_finestre_n++] = padre->io_finestre[i];
    }
    figlio->io_ioperm = 1;
    figlio->io_diretto = 1;
}

/* Verifica che 'port' stia in UNA delle finestre rivendicate dal chiamante */
static int ioport_allowed(Process *p, uint16_t port)
{
    uint32_t i;

    for (i = 0; i < p->io_finestre_n; i++) {
        if (port >= p->io_finestre[i].base &&
            port <  p->io_finestre[i].base + p->io_finestre[i].count) return 1;
    }
    return 0;
}

/* =============================================================================
 * SYS_IOPORT_IN (226) -- Legge un byte da una porta I/O
 *
 * ebx = porta
 * Ritorna il byte letto (0-255) su successo, -EPERM se la porta non è
 * nel range rivendicato con SYS_IOPORT_BIND.
 * ============================================================================= */
int32_t sys_ioport_in(InterruptFrame *frame)
{
    uint16_t port = (uint16_t)FR_A1(frame);
    Process *self = proc_get_current();

    if (!ioport_allowed(self, port)) {
        klog(LOG_WARN, "SYSCALL ioport_in: PID %u nega'to accesso a porta 0x%x",
             self->pid, port);
        return ERR(EPERM);
    }

    return (int32_t)port_inb(port);
}

/* =============================================================================
 * SYS_IOPORT_OUT (227) -- Scrive un byte su una porta I/O
 *
 * ebx = porta
 * ecx = valore (0-255)
 * Ritorna 0 su successo, -EPERM se la porta non è in whitelist.
 * ============================================================================= */
int32_t sys_ioport_out(InterruptFrame *frame)
{
    uint16_t port  = (uint16_t)FR_A1(frame);
    uint8_t  value = (uint8_t)FR_A2(frame);
    Process *self  = proc_get_current();

    if (!ioport_allowed(self, port)) {
        klog(LOG_WARN, "SYSCALL ioport_out: PID %u negato accesso a porta 0x%x",
             self->pid, port);
        return ERR(EPERM);
    }

    port_outb(port, value);
    return 0;
}

/* =============================================================================
 * Accessi I/O a 16 e 32 bit (SYS_IOPORT_IN16/OUT16/IN32/OUT32)
 *
 * Il perché servano — e perché siano quattro numeri di syscall invece di
 * un argomento "ampiezza" — sta in kernel/include/syscall.h.
 *
 * ! QUI IL CONTROLLO DEL RANGE DEVE COPRIRE TUTTI I BYTE TOCCATI.
 * ioport_allowed() verifica UNA porta. Una out32 su 0xCF8 scrive su
 * 0xCF8..0xCFB: se ci si limitasse a controllare la prima, un processo
 * che ha rivendicato la sola 0xCF8 potrebbe scrivere su 0xCF9 — che su
 * molti chipset e' il registro di reset della piattaforma. Il controllo
 * si fa quindi su base e ultimo byte, e siccome il range e' contiguo,
 * questi due bastano a coprire anche quelli in mezzo.
 *
 * ! (UNTIL 0.380) ALLINEAMENTO OBBLIGATORIO - see "NOT ANY MORE" below. Un accesso a 32 bit su una porta non
 * multipla di 4 viene spezzato dal chipset in due cicli, e sul bus PCI
 * il secondo non e' piu' un ciclo di configurazione: il risultato e'
 * silenziosamente sbagliato. Meglio -EINVAL subito che un dispositivo
 * enumerato con dati inventati.
 *
 * ! NOT ANY MORE (kernel 0.381, voce 155): unaligned ports are real devices.
 * The Bochs display interface of QEMU and VirtualBox has its 16-bit data
 * register at 0x1CF (Linux's bochs driver does outw there), and VMware's SVGA
 * II - VirtualBox's VMSVGA - its 32-bit value register at BAR0 + 1 (outl in
 * vmwgfx; QEMU declares the region "unaligned"). Refusing them with EINVAL
 * made bga.drv read -22 as the interface's id. PCI configuration is
 * pci.drv's: it accesses 0xCFC aligned, and nobody else can bind those
 * ports. The range check above still covers every byte touched.
 * ============================================================================= */

/* Vero se TUTTI i byte da 'port' a 'port+ampiezza-1' sono nel range del
 * processo. Ritorna falso anche in caso di traboccamento a 0x10000. */
static int ioport_allowed_range(Process *p, uint32_t port, uint32_t ampiezza)
{
    if (port + ampiezza > 0x10000) return 0;
    return ioport_allowed(p, (uint16_t)port) &&
           ioport_allowed(p, (uint16_t)(port + ampiezza - 1));
}

/* Parte comune ai quattro: controlla i permessi, e registra
 * il rifiuto una volta sola invece che in quattro punti diversi. */
static int32_t ioport_prepara(uint32_t port, uint32_t ampiezza, const char *chi)
{
    Process *self = proc_get_current();

    if (!ioport_allowed_range(self, port, ampiezza)) {
        klog(LOG_WARN, "SYSCALL %s: PID %u negato accesso a 0x%x (%u byte)",
             chi, self->pid, port, ampiezza);
        return ERR(EPERM);
    }
    return 0;
}

/* ebx = porta. Ritorna 0..65535, oppure un errore negativo. */
int32_t sys_ioport_in16(InterruptFrame *frame)
{
    uint32_t port = FR_A1(frame);
    int32_t  err  = ioport_prepara(port, 2, "ioport_in16");

    if (err != 0) return err;
    return (int32_t)port_inw((uint16_t)port);
}

/* ebx = porta, ecx = valore (0..65535) */
int32_t sys_ioport_out16(InterruptFrame *frame)
{
    uint32_t port = FR_A1(frame);
    int32_t  err  = ioport_prepara(port, 2, "ioport_out16");

    if (err != 0) return err;
    port_outw((uint16_t)port, (uint16_t)FR_A2(frame));
    return 0;
}

/* ebx = porta, ecx = uint32_t* dove scrivere il valore letto.
 * Ritorna 0 su successo: il valore NON passa dal ritorno perché
 * 0xFFFFFFFF è una risposta legittima del bus PCI e sarebbe
 * indistinguibile da -1. */
int32_t sys_ioport_in32(InterruptFrame *frame)
{
    uint32_t  port = FR_A1(frame);
    uint32_t *dst  = (uint32_t *)FR_A2(frame);
    int32_t   err  = ioport_prepara(port, 4, "ioport_in32");

    if (err != 0) return err;
    if (!syscall_verify_scrivi(dst, sizeof(uint32_t))) return ERR(EFAULT);

    *dst = port_inl((uint16_t)port);
    return 0;
}

/* ebx = porta, ecx = valore a 32 bit */
int32_t sys_ioport_out32(InterruptFrame *frame)
{
    uint32_t port = FR_A1(frame);
    int32_t  err  = ioport_prepara(port, 4, "ioport_out32");

    if (err != 0) return err;
    port_outl((uint16_t)port, FR_A2(frame));
    return 0;
}

/* =============================================================================
 * SYS_IRQ_DONE (237) -- «ho servito l'interrupt, riapri la linea»
 *
 * ebx = numero IRQ
 *
 * Il dispatcher maschera l'IRQ nel PIC prima di consegnare la notifica al
 * driver ring3; questa è la contropartita. Il perché per esteso sta in
 * kernel/arch/x86/isr.c, sopra pic_mask_irq().
 *
 * Nessun log qui: su una scheda di rete carica passerebbe di qui una volta
 * per pacchetto, e riempire il log seriale di righe identiche significa
 * seppellire quelle che servono davvero.
 * ============================================================================= */
int32_t sys_irq_done(InterruptFrame *frame)
{
    return irq_done_process((uint8_t)FR_A1(frame), proc_get_current()->pid);
}

/* =============================================================================
 * SYS_FDPROVA (198) — vedi kernel/include/syscall.h per il contratto
 * ========================================================================== */
int32_t sys_fdprova(InterruptFrame *frame)
{
    Process *self = proc_get_current();

    (void)frame;

    /* ! SOLO root, e non per abitudine: la prova muove la testina e azzera il
     * controller del disco da cui il sistema sta girando. Un utente qualunque
     * non deve poter fermare il floppy sotto i piedi di chi sta scrivendo. */
    if (self->uid != 0) return ERR(EPERM);

    {
        FdPasso     *out = (FdPasso *)FR_A1(frame);
        unsigned int max = FR_A2(frame);

        /* Con un buffer nullo la prova si fa lo stesso: la cronaca a schermo
         * e' meta' del valore, e chi la lancia a mano puo' non volere il log. */
        if (out != 0) {
            if (max == 0 || max > 64) return ERR(EINVAL);
            if (!syscall_verify_scrivi(out, max * sizeof(FdPasso))) return ERR(EFAULT);
        }

        return (int32_t)fat12_diagnostica(out, max);
    }
}

/* =============================================================================
 * SYS_KBPROVA (199) — vedi kernel/include/syscall.h per il contratto
 * ========================================================================== */
int kbd_diagnostica(FdPasso *out, unsigned int max);  /* kernel/arch/x86/kbdprova.c */
int kbd_stato(FdPasso *out, unsigned int max);

int32_t sys_kbprova(InterruptFrame *frame)
{
    Process     *self = proc_get_current();
    FdPasso     *out  = (FdPasso *)FR_A1(frame);
    unsigned int max  = FR_A2(frame);

    if (self->uid != 0) return ERR(EPERM);

    if (out != 0) {
        if (max == 0 || max > 64) return ERR(EINVAL);
        if (!syscall_verify_scrivi(out, max * sizeof(FdPasso))) return ERR(EFAULT);
    }

        if (FR_A3(frame) == KBP_STATO) return (int32_t)kbd_stato(out, max);
        return (int32_t)kbd_diagnostica(out, max);
}

/* =============================================================================
 * SYS_IRQ_UNBIND (219) — vedi kernel/include/syscall.h per il contratto
 * ========================================================================== */
int32_t sys_irq_unbind(InterruptFrame *frame)
{
    uint8_t  irq = (uint8_t)FR_A1(frame);
    uint32_t pid = proc_get_current()->pid;

    int32_t ret = irq_unbind_uno(irq, pid);
    klog(LOG_INFO, "SYSCALL irq_unbind(irq=%u) PID=%u -> %d", irq, pid, ret);
    return ret;
}

/* =============================================================================
 * SYS_DMA_ALLOC (239) — memoria per un bus master
 *
 * Il perche' sta in kernel/include/syscall.h, accanto alla definizione di
 * DmaZona. Qui restano le due decisioni che si vedono solo nel codice.
 * ============================================================================= */
/* =============================================================================
 * SYS_RANDOM (240) — vedi kernel/include/syscall.h per il contratto
 * ============================================================================= */
int32_t sys_random(InterruptFrame *frame)
{
    uint8_t *buf = (uint8_t *)FR_A1(frame);
    uint32_t len = FR_A2(frame);
    uint32_t fatti = 0;

    if (len == 0) return 0;

    /* ! IL PUNTATORE SI VERIFICA UNA VOLTA SOLA, PER TUTTA LA LUNGHEZZA.
     * entropia_preleva serve a pezzi (4 KB qui) e una richiesta
     * piu' grande si compone di piu' prelievi, ma ogni scrittura resta
     * dentro l'intervallo gia' controllato qui: ricontrollarlo a ogni
     * giro non aggiungerebbe sicurezza, e dimenticarsene una volta la
     * toglierebbe tutta. */
    if (!syscall_verify_scrivi(buf, len)) return ERR(EFAULT);

    while (fatti < len) {
        uint32_t chiedo = len - fatti;
        int      n;

        if (chiedo > 4096u) chiedo = 4096u;     /* a generator since 0.331 (voce 67) */

        n = entropia_preleva(buf + fatti, chiedo);
        if (n <= 0) {
            /* Niente entropia: se non se n'e' consegnata nemmeno un po'
             * si riporta l'errore, altrimenti si dice quanto si e'
             * fatto — un riempimento parziale e' onesto, uno silenzioso
             * no. */
            return (fatti > 0) ? (int32_t)fatti : ERR(EAGAIN);
        }

        fatti += (uint32_t)n;
    }

    return (int32_t)fatti;
}

/* The most one dma_alloc may take, in pages: a sixteenth of the RAM
 * (kernel 0.287, see syscall.h). */
static uint32_t dma_tetto(void)
{
    return pmm_get_total_pages() / 16u;
}

int32_t sys_dma_alloc(InterruptFrame *frame)
{
    DmaZona  *z    = (DmaZona *)FR_A1(frame);
    Process  *proc = proc_get_current();
    uint32_t  pagine, fisico, vaddr, i, isa;

    if (!syscall_verify_scrivi(z, sizeof(DmaZona))) return ERR(EFAULT);
    isa = z->byte & DMA_ISA;
    if ((z->byte & ~DMA_ISA) == 0) return ERR(EINVAL);

    if (!e_un_driver(proc, "dma_alloc")) return ERR(EPERM);

    pagine = ALIGN_UP(z->byte & ~DMA_ISA, PAGE_SIZE) / PAGE_SIZE;
    if (pagine > dma_tetto()) return ERR(ENOMEM);

    /* ! pmm_alloc_pages E NON pmm_alloc_page IN CICLO. Sono le uniche
     * pagine del sistema che devono essere contigue FISICAMENTE: la
     * scheda percorre un anello di descrittori sommando all'indirizzo di
     * partenza, senza tabelle di pagine di mezzo. Allocarle una per una
     * darebbe pagine sparse, e la scheda scriverebbe nella RAM di
     * qualcun altro a partire dalla seconda. */
    fisico = isa ? pmm_alloc_pages_isa(pagine) : pmm_alloc_pages(pagine);
    if (fisico == 0) return ERR(ENOMEM);

    if (proc->heap_max == 0) { pmm_free_pages(fisico, pagine); return ERR(ENOMEM); }

    vaddr = ALIGN_UP(proc->heap_end, PAGE_SIZE);
    if (vaddr < USER_SPACE_BASE) vaddr = USER_SPACE_BASE;
    if (vaddr > proc->heap_max ||
        pagine > (proc->heap_max - vaddr) / PAGE_SIZE) {
        pmm_free_pages(fisico, pagine);
        return ERR(ENOMEM);
    }

    for (i = 0; i < pagine; i++) {
        paging_azzera_fisica(fisico + i * PAGE_SIZE);
        if (paging_map_page(proc->page_directory,
                            vaddr + i * PAGE_SIZE,
                            fisico + i * PAGE_SIZE,
                            PG_PRESENT | PG_USER | PG_WRITABLE | PG_NOEXEC | PG_FISSA) != 0) {
            uint32_t j;
            for (j = 0; j < i; j++)
                paging_unmap_page(proc->page_directory, vaddr + j * PAGE_SIZE);
            pmm_free_pages(fisico, pagine);
            return ERR(ENOMEM);
        }
    }

    proc->heap_end = vaddr + pagine * PAGE_SIZE;

    z->virt   = vaddr;
    z->fisico = fisico;

    klog(LOG_INFO, "SYSCALL dma_alloc: PID %u, %u pagine, virt 0x%08x "
         "fisico 0x%08x", proc->pid, pagine, vaddr, fisico);
    return 0;
}

/* =============================================================================
 * SYS_MODO_TESTO (245) — vedi kernel/include/syscall.h e vga_modo3.c
 * ========================================================================== */
int32_t sys_modo_testo(InterruptFrame *frame)
{
    Process *self = proc_get_current();

    (void)frame;

    /* ! (0.367, debug/bug_PRIV001) THE SAME DOOR AS fb_map: the screen is
     * whoever sits at the machine's. Until 0.367 a user from telnet put the
     * console back to text under a living wserver, in a loop if he liked.
     * Not root only: it is the net typed blind at the console when the
     * graphics died, and that person is the console's user. */
    if (self != NULL && !console_ammette(self->uid)) {
        klog(LOG_WARN, "SYSCALL modo_testo: PID %u (uid %u) non siede alla console: rifiutato",
             self->pid, self->uid);
        return ERR(EPERM);
    }

    klog(LOG_WARN, "SYSCALL modo_testo: PID %u rimette lo schermo",
         self ? self->pid : 0);

    vga_ripristina_testo();
    return 0;
}

/* =============================================================================
 * SYS_VIDEO_INFO (246) — dov'e' il framebuffer e che forma ha
 *
 * Il perche' sta in kernel/include/syscall.h. Qui c'e' solo la copia, e
 * l'unica cosa da non sbagliare e':
 *
 * ! SI RIEMPIE UNA COPIA NEL KERNEL E POI SI SCRIVE, invece di far scrivere
 * vga_info_fb() direttamente nella memoria dell'utente. Quelle pagine possono
 * non essere presenti — EX-OS carica su richiesta — e passare puntatori
 * dell'utente a codice che non se lo aspetta e' il modo di prendersi un page
 * fault dentro una funzione che non c'entra niente.
 * ========================================================================== */
/* =============================================================================
 * SYS_PTY_APRI (251) -- una coppia master/slave
 *
 * ebx = int fd[2]:  fd[0] = master, fd[1] = slave
 *
 * ! I DUE DESCRITTORI NASCONO NELLO STESSO PROCESSO, e poi si separano con uno
 * spawn: il padre tiene il master e da' lo slave al figlio come stdin, stdout e
 * stderr. E' la stessa forma di pipe(), ed e' voluto — chi sa usare una pipe
 * sa usare questo senza imparare niente di nuovo.
 *
 * ! E CHI TIENE IL MASTER DEVE CHIUDERE LO SLAVE, esattamente come con le pipe.
 * Se non lo fa, il pty conta ancora un capo aperto dalla parte della shell e
 * chi legge il master non vedra' mai la fine — aspettera' per sempre l'uscita
 * di un programma che e' gia' morto.
 * ============================================================================= */
int32_t sys_pty_apri(InterruptFrame *frame)
{
    int32_t *ufd  = (int32_t *)FR_A1(frame);
    Process *proc = proc_get_current();
    int      h, hs, m = -1, sl = -1;
    int32_t  r;

    if (!syscall_verify_scrivi(ufd, 2 * sizeof(int32_t))) return ERR(EFAULT);

    r = pty_apri(&h, &hs);
    if (r < 0) return r;

    m = find_free_fd(proc);
    if (m < 0) { pty_chiudi(h, 1); pty_chiudi(h, 0); return ERR(EMFILE); }

    FDV(proc, m).type        = FD_PTY_M;
    FDV(proc, m).flags       = O_RDWR;
    FDV(proc, m).offset      = 0;
    FDV(proc, m).inode       = (uint32_t)h;
    FDV(proc, m).driver_data = NULL;

    sl = find_free_fd(proc);
    if (sl < 0) {
        FDV(proc, m).type = FD_UNUSED;
        fd_rilasciato(proc, m);
        pty_chiudi(h, 1); pty_chiudi(h, 0);
        return ERR(EMFILE);
    }
    FDV(proc, sl).type        = FD_PTY_S;
    FDV(proc, sl).flags       = O_RDWR;
    FDV(proc, sl).offset      = 0;
    FDV(proc, sl).inode       = (uint32_t)h;
    FDV(proc, sl).driver_data = NULL;

    ufd[0] = m;
    ufd[1] = sl;

    klog(LOG_INFO, "SYSCALL pty_apri() PID=%u -> master %d, slave %d",
         proc->pid, m, sl);
    return 0;
}

/* =============================================================================
 * SYS_PTY_CTL (252) -- primo piano, modo, misura
 *
 * ebx = fd (una delle due estremita'), ecx = comando, edx = argomento
 *
 * ! IL PRIMO PIANO LO DICHIARA CHI LANCIA, cioe' la shell, e non lo indovina
 * il kernel. Il pty potrebbe interrompere «l'ultimo che ha letto», ma quello e'
 * quasi sempre la shell stessa: un Ctrl+C ammazzerebbe la sessione invece del
 * programma che sta girando. Senza dichiarazione non si interrompe nessuno —
 * un Ctrl+C che non morde e' meglio di uno che uccide la cosa sbagliata.
 *
 * ! E LA MISURA STA QUI E NON IN UNA VARIABILE D'AMBIENTE, perche' cambia
 * mentre il programma gira: chi ridimensiona la finestra la scrive nel pty, e
 * chi disegna a schermo pieno la rilegge. Una variabile la si legge all'avvio
 * e resta quella di allora.
 * ============================================================================= */
int32_t sys_pty_ctl(InterruptFrame *frame)
{
    int32_t   fd  = (int32_t)FR_A1(frame);
    uint32_t  cmd = FR_A2(frame);
    uint32_t  arg = FR_A3(frame);
    Process  *proc = proc_get_current();

    if (fd < 0 || fd >= FD_N(proc)) return ERR(EBADF);
    if (cmd == PTY_CTL_FG) {
        int32_t e = primo_piano_permesso(proc, arg);

        if (e != 0) return e;
    }

    /* ! ON THE KEYBOARD OF A TEXT CONSOLE ONE COMMAND MEANS SOMETHING TOO:
     * «who Ctrl+C stops» (@TASTI-SISTEMA, 28 September 2026). The shell
     * already said it to every stdin, and the console answered ENOTTY; now
     * it keeps the pid for the keyboard driver, which asks before stopping.
     * Everything else stays ENOTTY: a console has no size to set here and
     * no line discipline of the kernel's. */
    if ((FDV(proc, fd).type == FD_STDIN || FDV(proc, fd).type == FD_TTY) && cmd == PTY_CTL_FG) {
        sched_set_console_ctrlc(proc->console, fg_nomina(proc, arg));
        return 0;
    }
    if (FDV(proc, fd).type != FD_PTY_M && FDV(proc, fd).type != FD_PTY_S)
        return ERR(ENOTTY);

    return pty_ctl((int)FDV(proc, fd).inode, cmd, arg);
}

/* =============================================================================
 * SYS_INTERROMPI (250) -- «smettila», detto da fuori
 *
 * ebx = pid
 *
 * ! E' IL PEZZO CHE MANCAVA PER Ctrl+C, e per giorni la coda ha detto «serve un
 * modo di chiedere al kernel: interrompi quel processo». Fino a oggi Ctrl+C era
 * il CARATTERE 3 e basta: arrivava nel buffer della tastiera come una lettera
 * qualunque, e il programma che ci girava sopra non se ne accorgeva.
 *
 * ! NON E' UN SEGNALE, E NON DIVENTERA' UN SEGNALE PER SBAGLIO. Chi viene
 * interrotto esce con codice 130 — 128 piu' 2, come riporta una shell Unix per
 * un Ctrl+C — e non c'e' modo di intercettarlo. I segnali veri vogliono lo
 * stack del processo riscritto al ritorno da trap per farlo saltare in un
 * gestore e poi tornare indietro: un sottosistema che si aggiunge il giorno che
 * serve davvero, non una riga da infilare qui adesso.
 *
 * ! SI PUO' INTERROMPERE SOLO CHI E' TUO. La regola e' la stessa dei file: uid
 * uguale, oppure root. Senza, un utente qualunque fermerebbe i processi di un
 * altro — e su un sistema dove il server grafico gira come utente normale
 * vorrebbe dire spegnere la sessione di chi ti sta accanto.
 *
 * ! E init NON SI TOCCA. E' il processo che rilancia il login: interromperlo
 * vorrebbe dire un sistema acceso in cui non si puo' piu' entrare, e nessuno
 * lo farebbe apposta — succederebbe con un pid sbagliato.
 * ============================================================================= */
int32_t sys_interrompi(InterruptFrame *frame)
{
    uint32_t  pid  = FR_A1(frame);
    Process  *self = proc_get_current();
    Process  *p;

    if (self == NULL) return ERR(EINVAL);

    /* ! CHI VUOLE FERMARE SE STESSO CHIAMA exit(), e questo rifiuto non e'
     * pedanteria: interrompersi da soli vorrebbe dire alzare il flag e poi
     * tornare in ring 3 per morire un istante dopo, cioe' un exit scritto in
     * un modo che nasconde di esserlo. */
    if (pid == self->pid) return ERR(EINVAL);

    if (pid <= 1) return ERR(EPERM);        /* init non si tocca */

    p = proc_get_by_pid(pid);
    if (p == NULL) return ERR(ESRCH);

    if (self->uid != 0 && self->uid != p->uid) return ERR(EPERM);

    /* ! ALZARE IL FLAG E SVEGLIARE STANNO INSIEME IN proc_interrompi(), e non
     * qui: la disciplina di linea di un pty fa la stessa cosa davanti a un
     * Ctrl+C, e due copie di questa coppia divergerebbero alla prima
     * modifica. Senza il risveglio, chi aspetta un tasto resterebbe BLOCKED
     * col flag alzato — cioe' Ctrl+C funzionerebbe solo battendo qualcos'altro
     * dopo, che e' il modo piu' sconcertante di funzionare. */
    /* the keyboard driver after its question: the whole group the console
     * named, or make dies and its compilers go on (L11) */
    if (self->is_driver && p->console < VGA_N_CONSOLE && gruppo_di(p) != 0 &&
        sched_console_ctrlc(p->console) == -(int32_t)gruppo_di(p))
        gruppo_interrompi(gruppo_di(p));
    else
        proc_interrompi(pid);

    klog(LOG_INFO, "SYSCALL interrompi(%u) da PID %u", pid, self->pid);
    return 0;
}

/* =============================================================================
 * SYS_FB_MAP (249) — il framebuffer, e SOLO quello
 *
 * ! E' UNA CAPACITA' STRETTA AL POSTO DI UNA LARGA, ed e' il punto. mmio_map()
 * mappa un indirizzo fisico QUALUNQUE scelto da chi chiama, e per questo e'
 * riservata a root: con i registri di un dispositivo si arriva al DMA, e col
 * DMA a tutta la RAM. Il server grafico pero' non vuole «un indirizzo
 * qualunque»: vuole IL framebuffer, che il kernel conosce gia'.
 *
 * Chiedere al kernel «mappami quello che sai tu» invece di «mappami questo
 * indirizzo» toglie a chi chiama la possibilita' di sbagliare e a chi attacca
 * la possibilita' di scegliere. Non serve nessun privilegio.
 *
 * ! ED E' COSI' CHE LA GRAFICA GIRA IN MULTIUTENZA. Senza, o il server e' di
 * root — e allora ogni utente che vuole le finestre ha bisogno
 * dell'amministratore — oppure il varco dei driver resta aperto a tutti, e
 * allora i permessi sui file non valgono niente.
 *
 * Rende l'indirizzo virtuale, oppure un -errno.
 * ========================================================================== */
int32_t sys_fb_map(InterruptFrame *frame)
{
    Process *proc = proc_get_current();
    uint32_t passo, larg, alt, bit;
    uint32_t pagine, vaddr, i, byte;
    paddr_t  fisico, base, fine;

    (void)frame;
    if (proc == NULL) return ERR(ESRCH);
    /* ! THE SCREEN IS OF WHO SITS AT THE MACHINE (0.359, voce 111 step 4b):
     * until 0.358 any process mapped it, and a user from telnet read the
     * desktop of the one at the console. */
    if (!console_ammette(proc->uid)) {
        klog(LOG_WARN, "SYSCALL fb_map: PID %u (uid %u) non siede alla console - rifiutato",
             proc->pid, proc->uid);
        return ERR(EPERM);
    }

    vga_info_fb(NULL, &passo, &larg, &alt, &bit);
    fisico = vga_fb_fisico();           /* all of it: with UEFI it may be above 4 GB */
    if (fisico == 0 || passo == 0 || alt == 0) return ERR(ENODEV);

    byte = passo * alt;

    /* ! LA MISURA LA DECIDE IL KERNEL, non chi chiama. Se fosse un parametro,
     * chiedere piu' byte del framebuffer vorrebbe dire mappare cio' che gli
     * sta dietro — ed e' esattamente il modo in cui una capacita' stretta
     * torna a essere larga. */
    base   = fisico - (fisico & (PAGE_SIZE - 1));
    fine   = base + ALIGN_UP((uint32_t)(fisico - base) + byte, PAGE_SIZE);
    pagine = (uint32_t)(fine - base) / PAGE_SIZE;

    if (fine < base) return ERR(EINVAL);
    if (proc->heap_max == 0) return ERR(ENOMEM);
    if (g_console_grafica_pausa && proc_spazio_capo(proc) == fb_capo_tenente())
        return ERR(EBUSY);              /* the card is changing mode */

    /* ! AGAIN AFTER A MODE CHANGE (0.392, voce 184): the screen of before is
     * taken away first, and the same pages serve when the new one fits -
     * calling fb_map twice used to map the screen twice, one after the
     * other, and a bigger mode needs more pages than the first took. */
    {
        Process *c = proc_spazio_capo(proc);

        if (c == NULL) c = proc;
        fb_smappa(c);
        if (c->fb_posti != 0 && pagine <= c->fb_posti) {
            vaddr = (uint32_t)c->fb_va;
        } else {
            vaddr = ALIGN_UP(proc->heap_end, PAGE_SIZE);
            if (vaddr < USER_SPACE_BASE) vaddr = USER_SPACE_BASE;
            if (vaddr > proc->heap_max ||
                pagine > (proc->heap_max - vaddr) / PAGE_SIZE) return ERR(ENOMEM);
        }

        for (i = 0; i < pagine; i++) {
            /* pat_flag_wc(): combinabile in scrittura (vedi mtrr.c, il PAT) */
            if (paging_map_page(proc->page_directory, vaddr + i * PAGE_SIZE,
                                base + (paddr_t)i * PAGE_SIZE,
                                PG_PRESENT | PG_USER | PG_WRITABLE | PG_NOEXEC | PG_FISSA | pat_flag_wc()) != 0) {
                uint32_t j;
                for (j = 0; j < i; j++)
                    paging_unmap_page(proc->page_directory, vaddr + j * PAGE_SIZE);
                return ERR(ENOMEM);
            }
        }
        if (vaddr != (uint32_t)c->fb_va || c->fb_posti == 0) {
            c->fb_va    = vaddr;
            c->fb_posti = pagine;
            if (vaddr + pagine * PAGE_SIZE > proc->heap_end)
                proc->heap_end = vaddr + pagine * PAGE_SIZE;
        }
        c->fb_mappato = pagine;
    }

    klog(LOG_INFO, "SYSCALL fb_map: PID %u (uid %u) -> 0x%08x, %u KB",
         proc->pid, proc->uid, vaddr + (uint32_t)(fisico - base), byte / 1024u);

    return (int32_t)(vaddr + (uint32_t)(fisico - base));
}

int32_t sys_video_info(InterruptFrame *frame)
{
    VideoInfo *u = (VideoInfo *)FR_A1(frame);
    VideoInfo  v;

    if (!syscall_verify_scrivi(u, sizeof(VideoInfo))) return ERR(EFAULT);

    vga_info_fb(&v.fisico, &v.passo, &v.larghezza, &v.altezza, &v.bit);

    *u = v;
    return 0;
}

/* SYS_VIDEO_AVVIO (312, 0.393): the boot mode - see syscall.h */
int32_t sys_video_avvio(InterruptFrame *frame)
{
    VideoInfo *u = (VideoInfo *)FR_A1(frame);
    VideoInfo  v;

    if (!syscall_verify_scrivi(u, sizeof(VideoInfo))) return ERR(EFAULT);
    vga_info_avvio(&v.fisico, &v.passo, &v.larghezza, &v.altezza, &v.bit);
    *u = v;
    return 0;
}

/* SYS_BIOS_BASSA (313, 0.393): see syscall.h. Filled by kernel_main first. */
uint8_t g_bios_bassa[BIOS_BASSA_BYTE];

int32_t sys_bios_bassa(InterruptFrame *frame)
{
    uint8_t *u    = (uint8_t *)FR_A1(frame);
    Process *proc = proc_get_current();
    uint32_t i;

    if (proc == NULL) return ERR(ESRCH);
    if (proc->uid != 0 || !e_un_driver(proc, "bios_bassa")) return ERR(EPERM);
    if (!syscall_verify_scrivi(u, BIOS_BASSA_BYTE)) return ERR(EFAULT);
    for (i = 0; i < BIOS_BASSA_BYTE; i++) u[i] = g_bios_bassa[i];
    return 0;
}

/* =============================================================================
 * SYS_MONOTONO (314, 0.393, voce 182): the monotonic clock with the TSC's
 * resolution. ! GTK 4 SPUN ON THE 10 MS CLOCK: its frame clock waits until
 * the smoothed frame time plus a period, and with a clock standing still
 * for 10 ms every wait came out "already late" - 60000 empty frames a
 * second, the processor full with an idle window (measured with ciaogtk4,
 * GTK-OROLOGIO: 500 different readings in 5 s).
 * The cycles since the last tick are capped below one tick: the TSCs of two
 * processors need not agree, and cpufreq may slow an old CPU's TSC - never
 * more than 10 ms wrong, and the last answer is a floor, so it never goes
 * back. Everything runs under the kernel's lock (IRQ0 too): no sequence.
 * ============================================================================= */
int32_t sys_monotono(InterruptFrame *frame)
{
    uint32_t *u = (uint32_t *)FR_A1(frame);
    uint32_t  us;

    if (!syscall_verify_scrivi(u, 2 * sizeof(uint32_t))) return ERR(EFAULT);
    /* the same clock the deadlines are kept in (0.409): who sleeps 1 ms and
     * measures it never finds less */
    u[0] = (uint32_t)tempo_dividi(tempo_us(), 1000000u, &us);
    u[1] = us * 1000u;
    return 0;
}

/* =============================================================================
 * SYS_BLOCCA (316, 0.393, voce 181 step 1): mlock, munlock, mlockall,
 * munlockall - see syscall.h. ! mlock WAS A STUB IN THE LIBC answering 0: a
 * program that locked its keys (gpg, ssh-agent) believed them out of the
 * swap, and a disk driver outside the kernel could wait for its own page.
 * ============================================================================= */
static uint32_t blocca_limite_kb(Process *p)
{
    KernelConfig *cfg = cfg_get();

    if (p->uid == 0) return 0xFFFFFFFFu;            /* root: CAP_IPC_LOCK */
    return (cfg != NULL && cfg->mem_blocca_kb != 0) ? cfg->mem_blocca_kb : 8192u;
}

int32_t sys_blocca(InterruptFrame *frame)
{
    uint32_t  op = FR_A1(frame), lung = FR_A3(frame);
    uintptr_t ind = FR_A2(frame);
    Process  *p = proc_get_current(), *capo;
    uint32_t  limite, da, a, va;

    if (p == NULL || (capo = proc_spazio_capo(p)) == NULL) return ERR(ESRCH);
    limite = blocca_limite_kb(p);
    switch (op) {
    case BLOCCA_LIMITE:
        return (int32_t)limite;
    case BLOCCA_PAGINE:
    case BLOCCA_SBLOCCA:
        /* as Linux: the start rounded down to its page, the end up */
        if (ind < USER_SPACE_BASE || ind >= USER_SPACE_END ||
            lung > USER_SPACE_END - ind) return ERR(ENOMEM);
        da = (uint32_t)ind & ~(uint32_t)(PAGE_SIZE - 1);
        a  = (uint32_t)ALIGN_UP((uint32_t)ind + lung, PAGE_SIZE);
        if (a <= da) return 0;
        if (op == BLOCCA_SBLOCCA) { blocchi_togli(capo, da, a); return 0; }
        if (limite != 0xFFFFFFFFu) {
            if (limite == 0) return ERR(EPERM);     /* Linux, a limit of 0 */
            if ((uint64_t)(capo->blocchi_pagine + (a - da) / PAGE_SIZE) * (PAGE_SIZE / 1024) > limite)
                return ERR(ENOMEM);
        }
        for (va = da; va < a; va += PAGE_SIZE)
            if (!paging_porta_dentro(p, va)) return ERR(ENOMEM);
        return blocchi_aggiungi(capo, da, a) == 0 ? 0 : ERR(EAGAIN);
    case BLOCCA_TUTTO: {
        uint32_t fl = (uint32_t)ind;

        if (fl == 0 || (fl & ~7u) || fl == 4u) return ERR(EINVAL);   /* MCL_ONFAULT alone */
        if (limite != 0xFFFFFFFFu) {
            uint32_t presenti = 0, fuori = 0;

            if (limite == 0) return ERR(EPERM);
            paging_conta_utente(p->page_directory, &presenti, &fuori);
            if ((uint64_t)(presenti + fuori) * (PAGE_SIZE / 1024) > limite) return ERR(ENOMEM);
        }
        /* ! EVERY PAGE, NOW AND LATER, for MCL_CURRENT and MCL_FUTURE alike:
         * no PTE bit is left to tell a page locked now from one that comes
         * after (see sched.h), so it errs on the side of resident */
        capo->blocca_tutto = 1;
        if ((fl & 1u) && !(fl & 4u) && paging_porta_dentro_tutto(p) != 0) return ERR(ENOMEM);
        return 0;
    }
    case BLOCCA_NIENTE:
        blocchi_via(capo);
        return 0;
    default:
        return ERR(EINVAL);
    }
}

/* SYS_TCB (315, voce 180 J): how big the TCB above tp is - see sched.h */
int32_t sys_tcb(InterruptFrame *frame)
{
    (void)frame;
    return (int32_t)TLS_TCB_SIZE;
}

int32_t sys_video_modi(InterruptFrame *frame)
{
    VideoModo *u   = (VideoModo *)FR_A1(frame);
    uint32_t   max = FR_A2(frame);
    uint32_t   n   = vga_modi_n();

    if (max > n) max = n;
    if (max > 0) {
        if (!syscall_verify_scrivi(u, max * sizeof(VideoModo))) return ERR(EFAULT);
        vga_modi_copia(u, max);
    }
    return (int32_t)n;
}

/* SYS_VIDEO_SCHEDA (29): the card and the screen. See syscall.h. */
int32_t sys_video_scheda(InterruptFrame *frame)
{
    typedef char stessa_misura[(sizeof(VideoScheda) == sizeof(VidInfoBoot) &&
                                sizeof(VidInfoBoot) == 304) ? 1 : -1];
    VideoScheda *u = (VideoScheda *)FR_A1(frame);
    VideoScheda  k;

    if (!vga_scheda_copia(&k)) return 0;
    if (!syscall_verify_scrivi(u, sizeof(*u))) return ERR(EFAULT);
    *u = k;
    return 1;
}

/* =============================================================================
 * SYS_VIDEO_CAMBIA (30) — il framebuffer si e' spostato. Vedi syscall.h.
 * ========================================================================== */
int32_t sys_video_cambia(InterruptFrame *frame)
{
    const VideoCambio *u = (const VideoCambio *)FR_A1(frame);
    Process           *proc = proc_get_current();
    VideoCambio        v;
    uint32_t           limite_ram;

    if (proc == NULL) return ERR(ESRCH);
    if (!syscall_verify_ptr(u, sizeof(*u))) return ERR(EFAULT);
    v = *u;
    if (proc->uid != 0 || !e_un_driver(proc, "video_cambia")) return ERR(EPERM);

    /* (0.393, voce 184 step A) the card is back in the boot mode */
    if (v.fisico == 0) {
        if (console_grafica_attuale() >= 0 && !g_console_grafica_pausa) return ERR(EBUSY);
        if (vga_rendi_avvio() != 0) return ERR(EIO);
        klog(LOG_INFO, "SYSCALL video_cambia: PID %u rende lo schermo al modo d'avvio",
             proc->pid);
        return 0;
    }

    if (v.bit != 16 && v.bit != 24 && v.bit != 32) return ERR(EINVAL);
    if (v.larghezza < 320 || v.altezza < 200 || v.larghezza > 4096 || v.altezza > 4096)
        return ERR(EINVAL);
    if (v.passo < v.larghezza * (v.bit / 8) || v.passo > 65536) return ERR(EINVAL);
    if (v.fisico == 0 || v.fisico + v.passo * v.altezza < v.fisico) return ERR(EINVAL);

    limite_ram = pmm_get_total_pages() * PAGE_SIZE;
    if (v.fisico < limite_ram) {
        klog(LOG_WARN, "SYSCALL video_cambia: PID %u chiede 0x%08x, che e' RAM - rifiutato",
             proc->pid, v.fisico);
        return ERR(EPERM);
    }
    /* (0.392, voce 184) with the desktop on, only while it paused */
    if (console_grafica_attuale() >= 0 && !g_console_grafica_pausa) return ERR(EBUSY);

    if (vga_cambia_fb(v.fisico, v.larghezza, v.altezza, v.passo, v.bit) != 0)
        return ERR(EIO);
    klog(LOG_INFO, "SYSCALL video_cambia: PID %u, framebuffer 0x%08x %ux%u, passo %u, %u bit",
         proc->pid, v.fisico, v.larghezza, v.altezza, v.passo, v.bit);
    return 0;
}

/* =============================================================================
 * SYS_MODULO (28) — list or load kernel modules. See syscall.h and modulo.h.
 * ========================================================================== */
int32_t sys_modulo(InterruptFrame *frame)
{
    uint32_t op   = FR_A1(frame);
    Process *self = proc_get_current();

    if (op == 0) {
        char    *u   = (char *)FR_A2(frame);
        uint32_t max = FR_A3(frame);
        char     buf[MODULO_MAX * (MODULO_NOME_MAX + 32) + 1];
        uint32_t i;
        int      n;

        if (max > sizeof(buf)) max = sizeof(buf);
        if (max == 0) return ERR(EINVAL);
        if (!syscall_verify_scrivi(u, max)) return ERR(EFAULT);
        n = modulo_elenco(buf, max);
        if (n < 0) return n;
        for (i = 0; i < max; i++) { u[i] = buf[i]; if (buf[i] == '\0') break; }
        return n;
    }

    if (op == 1) {
        const char *path = (const char *)FR_A2(frame);
        char        abs[PERCORSO_MAX];

        if (self == NULL || self->uid != 0) return ERR(EPERM);
        {
            int32_t e_ = risolvi_utente(path, abs, sizeof(abs));

            if (e_ != 0) return e_;
        }
        return modulo_carica(abs, FR_A3(frame) != 0);
    }

    return ERR(EINVAL);
}

/* =============================================================================
 * SYS_LOG (247) — una riga sulla seriale. Il perche' sta in syscall.h.
 * ========================================================================== */
int32_t sys_log(InterruptFrame *frame)
{
    const char *u   = (const char *)FR_A1(frame);
    uint32_t    len = FR_A2(frame);
    Process    *self = proc_get_current();
    char        buf[SYS_LOG_MAX + 1];
    uint32_t    i;

    if (len == 0) return 0;
    if (len > SYS_LOG_MAX) len = SYS_LOG_MAX;
    if (!syscall_verify_ptr((void *)u, len)) return ERR(EFAULT);

    /* ! SI COPIA PRIMA DI STAMPARE, e la terminazione la mettiamo noi. Passare
     * a klog un puntatore dell'utente vorrebbe dire che il processo puo'
     * cambiarlo mentre il kernel lo legge, e una stringa senza terminatore
     * farebbe leggere il kernel oltre il buffer. */
    for (i = 0; i < len; i++) {
        char c = u[i];
        /* Una riga: i caratteri di controllo diventano spazi, o un processo
         * potrebbe scrivere sequenze ANSI nel log di chi lo sta leggendo. */
        buf[i] = (c >= 0x20 && c < 0x7F) ? c : ' ';
    }
    buf[len] = '\0';

    /* ! SI SCRIVE CON vga_putchar(), NON CON klog(). klog passa dalla console
     * CORRENTE, e se quella non e' la console di sistema il messaggio non
     * arriva sulla seriale — cioe' proprio nel caso per cui questa syscall
     * esiste: un processo che gira su una console che nessuno guarda.
     * vga_putchar() specchia sempre sulla seriale. */
    {
        char testa[32];
        uint32_t pid = self ? self->pid : 0;
        uint32_t k = 0, d, cifre = 0;
        char rov[12];

        for (k = 0; k < 6; k++) testa[k] = "[PID "[k];
        k = 5;
        d = pid;
        if (d == 0) rov[cifre++] = '0';
        while (d > 0) { rov[cifre++] = (char)('0' + (d % 10)); d /= 10; }
        while (cifre > 0) testa[k++] = rov[--cifre];
        testa[k++] = ']';
        testa[k++] = ' ';

        /* ! SULLA SERIALE E NEL REGISTRO, NON A SCHERMO (9 ottobre 2026).
         * Qui si usava vga_putchar(), che oltre alla seriale scrive sulla
         * console di sistema: il diario dei programmi grafici — ogni foglio
         * di stile del navigatore, ogni errore di uno script — restava sullo
         * schermo di testo, e uscendo dalla grafica lo si trovava pieno di
         * righe che sembravano guasti. Chi le vuole le legge con `dmesg`. */
        for (d = 0; d < k; d++)   { vga_solo_seriale(testa[d]); klog_registra(testa[d]); }
        for (d = 0; d < len; d++) { vga_solo_seriale(buf[d]);   klog_registra(buf[d]); }
        vga_solo_seriale('\r'); vga_solo_seriale('\n'); klog_registra('\n');
    }
    return 0;
}

/* =============================================================================
 * SYS_GETUID (24) / SYS_SETUID (23) — l'identita' di chi sta girando
 *
 * Il perche' delle regole sta in kernel/include/syscall.h. Qui c'e' il come, e
 * il come e' due righe di controllo.
 * ========================================================================== */
int32_t sys_getuid(InterruptFrame *frame)
{
    Process *self = proc_get_current();

    (void)frame;
    return self ? (int32_t)self->uid : ERR(ESRCH);
}

int32_t sys_proc_uid(InterruptFrame *frame)
{
    Process *p = proc_get_by_pid((uint32_t)FR_A1(frame));

    if (p == NULL || p->state == PROC_UNUSED) return ERR(ESRCH);
    return (int32_t)p->uid;
}

int32_t sys_setuid(InterruptFrame *frame)
{
    Process *self = proc_get_current();
    uint32_t uid  = FR_A1(frame);
    uint32_t gid  = FR_A2(frame);

    if (self == NULL) return ERR(ESRCH);

    /* ! SOLO root, E SOLO PER SCENDERE. Senza questa riga qualunque processo
     * potrebbe diventare root chiamandola, e tutti i controlli sui file
     * diventerebbero una decorazione. Non c'e' il bit setuid sui file, quindi
     * non esiste nemmeno il caso legittimo in cui servirebbe risalire. */
    if (self->uid != 0) return ERR(EPERM);

    /* ! THE WHOLE PROGRAM, NOT THE THREAD (0.279): each thread has its own
     * Process, and POSIX setuid changes the process. MariaDB drops to its
     * user with threads already running; those threads stayed root, and the
     * files they created were root's. */
    {
        uint32_t i;

        interrupts_disable();
        for (i = 0; i < g_proc_posti; i++) {
            Process *q = PROC_POSTO(i);

            if (q->state == PROC_UNUSED || q->tgid != self->tgid) continue;
            q->uid = q->ruid = q->suid = uid;
            q->gid = q->rgid = q->sgid = gid;
        }
        interrupts_enable();
    }
    self->uid = self->ruid = self->suid = uid;
    self->gid = self->rgid = self->sgid = gid;

    klog(LOG_INFO, "SYSCALL setuid: il PID %u scende a uid %u gid %u",
         self->pid, uid, gid);
    return 0;
}

/* =============================================================================
 * SYS_SETRESUID (321) .. SYS_GETRESGID (324) -- POSIX's three ids (0.397)
 *
 * ! THE RULE OF setuid STILL HOLDS, ONE LEVEL DOWN: privilege is not lent
 * unless the process kept it. A root program can step down to a user for a
 * moment (effective = user, real or saved still 0) and come back; once all
 * three are the user's, nothing brings it up. vsftpd needs exactly that:
 * chdir into the user's home as the user, back to root, chroot, then drop.
 * ========================================================================== */
#define ID_TIENI 0xFFFFFFFFu

static int id_ammesso(uint32_t v, uint32_t r, uint32_t e, uint32_t s, uint32_t euid)
{
    return v == ID_TIENI || euid == 0 || v == r || v == e || v == s;
}

static int32_t imposta_res(InterruptFrame *frame, int gruppi)
{
    Process *self = proc_get_current();
    uint32_t r = FR_A1(frame), e = FR_A2(frame), s = FR_A3(frame), i;
    uint32_t or_, oe, os;

    if (self == NULL) return ERR(ESRCH);
    or_ = gruppi ? self->rgid : self->ruid;
    oe  = gruppi ? self->gid  : self->uid;
    os  = gruppi ? self->sgid : self->suid;
    if (!id_ammesso(r, or_, oe, os, self->uid) || !id_ammesso(e, or_, oe, os, self->uid) ||
        !id_ammesso(s, or_, oe, os, self->uid))
        return ERR(EPERM);
    if (r == ID_TIENI) r = or_;
    if (e == ID_TIENI) e = oe;
    if (s == ID_TIENI) s = os;

    /* the whole program, as setuid (0.279) */
    interrupts_disable();
    for (i = 0; i < g_proc_posti; i++) {
        Process *q = PROC_POSTO(i);

        if (q->state == PROC_UNUSED || q->tgid != self->tgid) continue;
        if (gruppi) { q->rgid = r; q->gid = e; q->sgid = s; }
        else        { q->ruid = r; q->uid = e; q->suid = s; }
    }
    interrupts_enable();
    if (gruppi) { self->rgid = r; self->gid = e; self->sgid = s; }
    else        { self->ruid = r; self->uid = e; self->suid = s; }
    return 0;
}

static int32_t leggi_res(InterruptFrame *frame, int gruppi)
{
    Process  *self = proc_get_current();
    uint32_t *pr = (uint32_t *)FR_A1(frame), *pe = (uint32_t *)FR_A2(frame);
    uint32_t *ps = (uint32_t *)FR_A3(frame);

    if (self == NULL) return ERR(ESRCH);
    if ((pr && !syscall_verify_scrivi(pr, 4)) || (pe && !syscall_verify_scrivi(pe, 4)) ||
        (ps && !syscall_verify_scrivi(ps, 4)))
        return ERR(EFAULT);
    if (pr) *pr = gruppi ? self->rgid : self->ruid;
    if (pe) *pe = gruppi ? self->gid  : self->uid;
    if (ps) *ps = gruppi ? self->sgid : self->suid;
    return 0;
}

int32_t sys_setresuid(InterruptFrame *frame) { return imposta_res(frame, 0); }
int32_t sys_getresuid(InterruptFrame *frame) { return leggi_res(frame, 0); }
int32_t sys_setresgid(InterruptFrame *frame) { return imposta_res(frame, 1); }
int32_t sys_getresgid(InterruptFrame *frame) { return leggi_res(frame, 1); }

/* SYS_SETGROUPS (327), SYS_GETGROUPS (328): kernel/sched/gruppi.c (0.404) */
int32_t sys_setgroups(InterruptFrame *frame)
{ return gruppi_imposta((const uint32_t *)FR_A2(frame), (uint32_t)FR_A1(frame)); }
int32_t sys_getgroups(InterruptFrame *frame)
{ return gruppi_leggi((uint32_t *)FR_A2(frame), (uint32_t)FR_A1(frame)); }

/* =============================================================================
 * SYS_CHOWN (182) — consegnare un file a un altro utente
 *
 * Solo root, e solo su ext2. Il perche' delle due regole sta in vfs_chown().
 * ========================================================================== */
int32_t sys_chown(InterruptFrame *frame)
{
    const char *path = (const char *)FR_A1(frame);
    char        abs[PERCORSO_MAX];

    {
        int32_t e_ = risolvi_utente(path, abs, sizeof(abs));

        if (e_ != 0) return e_;
    }

    return (int32_t)vfs_chown(abs, FR_A2(frame), FR_A3(frame));
}

/* =============================================================================
 * SYS_FCHOWN (282), SYS_FCHMOD (283) -- by descriptor (0.367)
 *
 * For now the ends of a pty, which login hands to the user after the
 * password (debug/bug_PTY001): -EOPNOTSUPP for anything else, and the libc
 * goes on doing for files what it did before.
 * ========================================================================== */
int32_t sys_fchown(InterruptFrame *frame)
{
    Process *proc = proc_get_current();
    int      fd   = (int)FR_A1(frame);

    if (proc == NULL || fd < 0 || fd >= FD_N(proc) || FDV(proc, fd).type == FD_UNUSED)
        return ERR(EBADF);
    if (FDV(proc, fd).type == FD_FILE)          /* 0.388: files too */
        return (int32_t)vfs_fchown((int)FDV(proc, fd).inode, FR_A2(frame), FR_A3(frame));
    if (FDV(proc, fd).type != FD_PTY_S && FDV(proc, fd).type != FD_PTY_M)
        return ERR(EOPNOTSUPP);
    return pty_proprietario((int)FDV(proc, fd).inode, (int32_t)FR_A2(frame),
                            (int32_t)FR_A3(frame), -1);
}

int32_t sys_fchmod(InterruptFrame *frame)
{
    Process *proc = proc_get_current();
    int      fd   = (int)FR_A1(frame);

    if (proc == NULL || fd < 0 || fd >= FD_N(proc) || FDV(proc, fd).type == FD_UNUSED)
        return ERR(EBADF);
    if (FDV(proc, fd).type == FD_FILE)          /* 0.388: files too */
        return (int32_t)vfs_fchmod((int)FDV(proc, fd).inode, FR_A2(frame) & 07777u);
    if (FDV(proc, fd).type != FD_PTY_S && FDV(proc, fd).type != FD_PTY_M)
        return ERR(EOPNOTSUPP);
    return pty_proprietario((int)FDV(proc, fd).inode, -1, -1,
                            (int32_t)(FR_A2(frame) & 0777u));
}

int32_t sys_chmod(InterruptFrame *frame)
{
    const char *path = (const char *)FR_A1(frame);
    char        abs[PERCORSO_MAX];

    {
        int32_t e_ = risolvi_utente(path, abs, sizeof(abs));

        if (e_ != 0) return e_;
    }

    return (int32_t)vfs_chmod(abs, FR_A2(frame));
}

/* =============================================================================
 * SYS_POLL (244) — aspettare piu' sorgenti insieme
 *
 * L'interfaccia e il perche' stanno in kernel/include/syscall.h. Qui c'e' il
 * come, e il come e' quasi tutto in una regola sola:
 *
 * ! GUARDARE E BLOCCARSI DEVONO ESSERE INDIVISIBILI, SU TUTTE LE SORGENTI.
 * E' la race del risveglio perduto — quella che nel luglio 2026 teneva la
 * shell ferma al prompt — moltiplicata per N. Se fra il «non e' pronto
 * niente» e il `sched_block()` gli interrupt fossero aperti, basterebbe che
 * UNA qualunque delle sorgenti diventasse pronta in quella finestra: chi
 * sveglia troverebbe il processo ancora RUNNING, la sveglia sarebbe consumata
 * a vuoto, e subito dopo ci si addormenterebbe su un evento gia' successo.
 * Con una sorgente sola e' improbabile; con N e' N volte piu' probabile.
 *
 * Percio' tutto il ciclo gira a interrupt disabilitati, e la memoria
 * dell'utente si tocca SOLO fuori: le pagine di un processo possono non
 * essere presenti (EX-OS carica su richiesta), e leggerle con il `cli` in
 * mano vorrebbe dire un page fault a interrupt disabilitati. Da qui la copia
 * dell'elenco dentro il kernel, che e' lo stesso rimbalzo di pipe.c.
 * ========================================================================== */

/* Riempie i revents di una voce sola. Da chiamare a interrupt disabilitati.
 * Rende 1 se la voce e' «pronta», cioe' se ha qualcosa da riferire. */
static int poll_guarda(Process *self, struct pollfd *v)
{
    short pronto = 0;

    v->revents = 0;

    /* POSIX: un fd negativo si salta in silenzio. Serve a spegnere una voce
     * senza ricompattare l'elenco, ed e' il modo in cui un server smette di
     * badare a un client senza rifare l'array a ogni giro. */
    if (v->fd < 0) return 0;

    if (v->fd == FD_IPC) {
        if (self->ipc_count > 0) pronto |= POLLIN;
    } else if (v->fd >= FD_N(self) || FDV(self, v->fd).type == FD_UNUSED) {
        v->revents = POLLNVAL;
        return 1;
    } else {
        FileDescriptor *d = &FDV(self, v->fd);

        switch (d->type) {
        case FD_PIPE_R: {
            uint32_t quanti = 0, scrittori = 0;
            if (pipe_stato_locked((int)d->inode, &quanti, NULL,
                                  NULL, &scrittori) != 0) {
                v->revents = POLLNVAL;
                return 1;
            }
            if (quanti > 0) pronto |= POLLIN;
            /* ! SENZA PIU' SCRITTORI LA PIPE E' PRONTA, non morta. Una read
             * li' sopra rende 0 — la fine dei dati — e ci arriva subito.
             * Dire «non e' pronta» vorrebbe dire far aspettare per sempre
             * qualcosa che non puo' piu' arrivare. Si segnala anche cio' che
             * resta da leggere: prima si finisce il buffer, poi la fine. */
            if (scrittori == 0) pronto |= POLLHUP;
            break;
        }
        case FD_PIPE_W: {
            uint32_t spazio = 0, lettori = 0;
            if (pipe_stato_locked((int)d->inode, NULL, &spazio,
                                  &lettori, NULL) != 0) {
                v->revents = POLLNVAL;
                return 1;
            }
            /* ! "WRITABLE" IS A WHOLE PIPE_BUF (0.409), as Linux: with one free
             * byte a non-blocking write of 100 is EAGAIN, and poll swore it
             * was ready, round and round */
            if (spazio >= PIPE_BUF)  pronto |= POLLOUT;
            /* Nessuno legge piu': una write darebbe EPIPE, e saperlo subito
             * e' il motivo per cui si sta guardando. */
            if (lettori == 0) pronto |= POLLERR;
            break;
        }
        case FD_STDIN:
            if (tty_input_pronto_locked(self->console)) pronto |= POLLIN;
            break;
        case FD_TTY:                    /* both ways: written at once */
            if (tty_input_pronto_locked(self->console)) pronto |= POLLIN;
            pronto |= POLLOUT;
            break;

        /* ! LE DUE ESTREMITA' DEL PTY GUARDANO BUFFER DIVERSI, e sono le
         * funzioni del pty a saperlo: qui non si sbircia dentro la struttura.
         * POLLOUT on the master only with room in the input (0.331, voce
         * 53): a full one gives EAGAIN instead of eating the bytes. */
        case FD_PTY_M:
            if (pty_pronto_master((int)d->inode)) pronto |= POLLIN;
            if (pty_spazio_master((int)d->inode)) pronto |= POLLOUT;
            break;

        case FD_NULL:                   /* end of file to read, room to write */
            pronto |= POLLIN | POLLOUT;
            break;

        case FD_INOTIFY:                /* 0.373: events waiting */
            if (inotify_pronto_locked((int)d->inode)) pronto |= POLLIN;
            break;

        case FD_EVENTFD:                /* 0.386: a count to read, room to add */
            if (eventfd_pronto_locked((int)d->inode)) pronto |= POLLIN;
            if (eventfd_spazio_locked((int)d->inode)) pronto |= POLLOUT;
            break;

        /* (0.382) a listening unix socket: a connection waits for accept.
         * Not listening and not connected: POLLHUP, as Linux says for an
         * unconnected stream socket. */
        case FD_UNIX_PRESA:
            if (!unixn_ascolta_locked((int)d->inode)) pronto |= POLLOUT | POLLHUP;
            else if (unixn_pronto_locked((int)d->inode)) pronto |= POLLIN;
            break;

        case FD_PTY_S:
            if (pty_pronto_slave((int)d->inode)) pronto |= POLLIN;
            pronto |= POLLOUT;
            break;

        /* An end of a unix pair (0.358): data in from one pipe, room out in
         * the other. The other end gone is POLLHUP, with POLLIN so that the
         * read sees the end of data (what is left first), as on Linux. */
        case FD_UNIX: {
            uint32_t quanti = 0, scrittori = 0, spazio = 0, lettori = 0;
            if (pipe_stato_locked((int)d->inode, &quanti, NULL, NULL,
                                  &scrittori) != 0 ||
                pipe_stato_locked((int)d->inode2, NULL, &spazio, &lettori,
                                  NULL) != 0) {
                v->revents = POLLNVAL;
                return 1;
            }
            if (quanti > 0)                    pronto |= POLLIN;
            if (spazio >= PIPE_BUF && lettori > 0) pronto |= POLLOUT;
            if (scrittori == 0 || lettori == 0) pronto |= POLLIN | POLLHUP;
            break;
        }

        default:
            /* File normali, stdout, stderr, driver: sempre pronti. Non e' una
             * scorciatoia, e' quello che dice POSIX — una read su un file non
             * blocca mai, al piu' arriva alla fine. */
            pronto |= POLLIN | POLLOUT;
            break;
        }
    }

    /* ! POLLERR, POLLHUP e POLLNVAL NON SI CHIEDONO E ARRIVANO LO STESSO.
     * Sono condizioni, non desideri: filtrarle con `events` vorrebbe dire che
     * chi aspetta solo POLLOUT su una pipe senza lettori non lo sapra' mai. */
    v->revents = (short)(pronto & (v->events | POLLERR | POLLHUP | POLLNVAL));
    return v->revents != 0;
}

/* Si mette in coda su tutto cio' che puo' ancora diventare pronto. Rende 0 se
 * ANCHE UNA SOLA sorgente non ha potuto prendere il proprio posto in attesa.
 * A interrupt disabilitati. */
static int poll_registra(Process *self, struct pollfd *v, uint32_t n)
{
    uint32_t i;
    int      tutte = 1;

    for (i = 0; i < n; i++) {
        FileDescriptor *d;

        if (v[i].fd < 0) continue;

        /* ! LA MAILBOX NON SI REGISTRA, E NON E' UNA DIMENTICANZA: ipc_send()
         * sveglia il destinatario per PID, qualunque cosa stia aspettando.
         * La sorgente piu' importante di questo sistema e' quella che
         * funziona gratis. */
        if (v[i].fd == FD_IPC) continue;
        if (v[i].fd >= FD_N(self)) continue;

        d = &FDV(self, v[i].fd);

        if (d->type == FD_PIPE_R && (v[i].events & POLLIN)) {
            if (!pipe_attesa_registra_locked((int)d->inode, 1, self->pid))
                tutte = 0;
        } else if (d->type == FD_PIPE_W && (v[i].events & POLLOUT)) {
            if (!pipe_attesa_registra_locked((int)d->inode, 0, self->pid))
                tutte = 0;
        } else if ((d->type == FD_STDIN || d->type == FD_TTY) && (v[i].events & POLLIN)) {
            if (!tty_attesa_registra_locked(self->pid))
                tutte = 0;
        } else if (d->type == FD_PTY_M && (v[i].events & POLLIN)) {
            if (!pty_attesa_registra_locked((int)d->inode, 1, self->pid))
                tutte = 0;
        } else if (d->type == FD_PTY_S && (v[i].events & POLLIN)) {
            if (!pty_attesa_registra_locked((int)d->inode, 0, self->pid))
                tutte = 0;
        } else if (d->type == FD_INOTIFY && (v[i].events & POLLIN)) {
            if (!inotify_attesa_registra_locked((int)d->inode, self->pid))
                tutte = 0;
        } else if (d->type == FD_EVENTFD && (v[i].events & (POLLIN | POLLOUT))) {
            if (!eventfd_attesa_registra_locked((int)d->inode, self->pid))
                tutte = 0;
        } else if (d->type == FD_UNIX_PRESA && (v[i].events & POLLIN)) {
            if (!unixn_attesa_registra_locked((int)d->inode, self->pid))
                tutte = 0;
        } else if (d->type == FD_UNIX) {
            /* ! ALWAYS ON THE INCOMING PIPE, even for POLLOUT alone: that is
             * where the other end closing is heard (its writer goes) */
            if (!pipe_attesa_registra_locked((int)d->inode, 1, self->pid))
                tutte = 0;
            if ((v[i].events & POLLOUT) &&
                !pipe_attesa_registra_locked((int)d->inode2, 0, self->pid))
                tutte = 0;
        }
    }

    return tutte;
}

static void poll_disregistra(Process *self, struct pollfd *v, uint32_t n)
{
    uint32_t i;

    for (i = 0; i < n; i++) {
        FileDescriptor *d;

        if (v[i].fd < 0 || v[i].fd == FD_IPC || v[i].fd >= FD_N(self)) continue;

        d = &FDV(self, v[i].fd);

        if      (d->type == FD_PIPE_R) pipe_attesa_togli_locked((int)d->inode, 1, self->pid);
        else if (d->type == FD_PIPE_W) pipe_attesa_togli_locked((int)d->inode, 0, self->pid);
        else if (d->type == FD_STDIN || d->type == FD_TTY) tty_attesa_togli_locked(self->pid);
        else if (d->type == FD_PTY_M)  pty_attesa_togli_locked((int)d->inode, 1, self->pid);
        else if (d->type == FD_PTY_S)  pty_attesa_togli_locked((int)d->inode, 0, self->pid);
        else if (d->type == FD_INOTIFY) inotify_attesa_togli_locked((int)d->inode, self->pid);
        else if (d->type == FD_EVENTFD) eventfd_attesa_togli_locked((int)d->inode, self->pid);
        else if (d->type == FD_UNIX_PRESA) unixn_attesa_togli_locked((int)d->inode, self->pid);
        else if (d->type == FD_UNIX) {
            pipe_attesa_togli_locked((int)d->inode,  1, self->pid);
            pipe_attesa_togli_locked((int)d->inode2, 0, self->pid);
        }
    }
}

int32_t sys_poll(InterruptFrame *frame)
{
    struct pollfd *u    = (struct pollfd *)FR_A1(frame);
    uint32_t       n    = FR_A2(frame);
    int32_t        ms   = (int32_t)FR_A3(frame);
    Process       *self = proc_get_current();
    struct pollfd  k_corti[POLL_MAX];
    struct pollfd *k = k_corti;
    uint32_t       i;
    uint64_t       scadenza = 0;            /* 0 vuol dire «nessuna scadenza» */
    int32_t        pronti = 0;

    /* ! MORE THAN POLL_MAX SINCE KERNEL 0.282 (no fixed ceilings): a longer
     * list is copied into kmalloc'd memory, up to the program's descriptor
     * limit (each descriptor at most once, plus FD_IPC); beyond that it is
     * EINVAL, as on Linux past RLIMIT_NOFILE. */
    if (n > POLL_MAX) {
        if (self == NULL || self->fdt == NULL || n > self->fdt->limite + 1u)
            return ERR(EINVAL);
        if (!syscall_verify_scrivi(u, n * sizeof(struct pollfd))) return ERR(EFAULT);
        k = (struct pollfd *)kmalloc(n * sizeof(struct pollfd));
        if (k == NULL) return ERR(ENOMEM);
    }
    if (n > 0) {
        if (!syscall_verify_scrivi(u, n * sizeof(struct pollfd))) return ERR(EFAULT);
        for (i = 0; i < n; i++) {
            k[i].fd      = u[i].fd;
            k[i].events  = u[i].events;
            k[i].revents = 0;
        }
    }

    /* ms < 0 e' l'attesa senza fine; ms == 0 e' un'occhiata e via. */
    if (ms > 0) scadenza = tempo_fra((uint64_t)(uint32_t)ms * 1000u);

    for (;;) {
        int      tutte;

        interrupts_disable();

        pronti = 0;
        for (i = 0; i < n; i++) pronti += poll_guarda(self, &k[i]);

        if (pronti > 0 || ms == 0) { interrupts_enable(); break; }
        if (scadenza != 0 && tempo_us() >= scadenza) {
            interrupts_enable();
            pronti = 0;                     /* scaduta: nessuno era pronto */
            break;
        }

        tutte = poll_registra(self, k, n);

        /* ! CHI NON HA TROVATO POSTO SI RICONTROLLA AL TICK DOPO, invece di
         * rubare la sveglia a chi c'era prima. Il posto in attesa e' uno solo
         * per pipe e uno solo per il tty — e' cosi' da sempre, perche' finora
         * ad aspettare era uno solo. Sovrascriverlo farebbe dormire per
         * sempre l'altro, che e' molto peggio di un risveglio ogni 10 ms qui.
         * Il caso e' raro e il ripiego resta corretto: si guarda di nuovo. */
        self->block_until = tutte ? 0 : (g_ticks + 1u ? g_ticks + 1u : 1u);
        self->scade_us    = scadenza;
        sched_block(PROC_BLOCKED);          /* riabilita IF al risveglio */

        /* ! IL POSTO SI LASCIA SUBITO, e prima di rifare il giro. Restare
         * registrati su una pipe che non si sta piu' aspettando vorrebbe dire
         * tenerne occupato lo slot e far ripiegare tutti gli altri. */
        interrupts_disable();
        poll_disregistra(self, k, n);
        self->block_until = 0;
        interrupts_enable();

        /* A caught signal (an alarm, SIGCHLD, SIGINT with a handler): poll
         * returns EINTR so the handler runs now, never restarted (POSIX). */
        if (proc_da_interrompere()) {
            if (k != k_corti) kfree(k);
            return ERR(EINTR);
        }
    }

    /* I revents tornano all'utente FUORI dalla sezione critica, per la stessa
     * ragione per cui l'elenco era stato copiato dentro. */
    for (i = 0; i < n; i++) u[i].revents = k[i].revents;

    if (k != k_corti) kfree(k);
    return pronti;
}

/* SYS_PPOLL (286, 0.373): poll with the signal mask of the wait. A signal
 * the mask lets through that is pending already: EINTR without waiting (the
 * race ppoll exists for - with sigprocmask then poll it would be handled
 * before the wait, and the wait would sleep). */
int32_t sys_ppoll(InterruptFrame *frame)
{
    const uint32_t *m    = (const uint32_t *)FR_A4(frame);
    Process        *self = proc_get_current();
    int32_t         r;

    if (m == NULL) return sys_poll(frame);
    if (self == NULL) return ERR(ESRCH);
    if (!syscall_verify_ptr(m, sizeof(uint32_t))) return ERR(EFAULT);
    r = segnali_maschera_metti(self, *m) ? ERR(EINTR) : sys_poll(frame);
    segnali_maschera_togli(self);
    return r;
}

/* =============================================================================
 * SYS_SHM_APRI (242) / SYS_SHM_CHIUDI (243) — memoria condivisa fra processi
 *
 * Qui c'e' solo il confine: verificare il puntatore dell'utente, copiare il
 * nome dentro il kernel e riportare il risultato. Il lavoro sta in
 * kernel/mm/shm.c, e il progetto in kernel/include/shm.h.
 * ========================================================================== */
int32_t sys_shm_apri(InterruptFrame *frame)
{
    ShmZona *u    = (ShmZona *)FR_A1(frame);
    Process *proc = proc_get_current();
    char     nome[SHM_NOME_LEN];
    uint32_t virt = 0, byte = 0;
    uint32_t i;
    int32_t  rc;

    if (!syscall_verify_scrivi(u, sizeof(ShmZona))) return ERR(EFAULT);

    /* ! IL NOME SI COPIA PRIMA DI USARLO, e la terminazione la mettiamo noi.
     * Lasciarlo nello spazio utente vorrebbe dire che il processo puo'
     * cambiarlo dopo che shm_apri l'ha controllato e prima che lo confronti,
     * e un nome senza terminatore farebbe leggere il kernel oltre la
     * struttura. */
    for (i = 0; i < SHM_NOME_LEN; i++) nome[i] = u->nome[i];
    nome[SHM_NOME_LEN - 1] = '\0';

    rc = shm_apri(proc, nome, u->byte, u->flag, &virt, &byte);
    if (rc != 0) return rc;

    u->virt = virt;
    u->byte = byte;
    return 0;
}

int32_t sys_shm_chiudi(InterruptFrame *frame)
{
    return shm_chiudi(proc_get_current(), FR_A1(frame));
}

/* =============================================================================
 * SYS_MMIO_MAP (241) — i registri di un dispositivo, dentro un processo
 *
 * Il perche' per esteso sta in kernel/include/syscall.h. Qui le tre cose che
 * questo codice DEVE fare e che sono facili da sbagliare:
 *
 *   1. rifiutare la RAM              o e' un buco verso il kernel
 *   2. pagine non cacheabili         o i registri si leggono vecchi
 *   3. rendere l'offset dentro la pagina  o un BAR non allineato punta storto
 * ========================================================================== */
/* ! IL TETTO ERA 1 MB, «piu' di ogni BAR sensato», E NON BASTAVA AL
 * FRAMEBUFFER. Un 800x600 a 32 bit sono 1,83 MB; un 1920x1080 sono 8,3. La
 * frase era vera per i registri di una scheda di rete e falsa per il pezzo di
 * hardware che questa syscall doveva servire per primo — il framebuffer, che
 * e' scritto nel commento di DIREZIONE.md come primo caso d'uso.
 *
 * ! IL TETTO RESTA, ED E' IL PUNTO. Serve a impedire che un driver mappi
 * mezzo spazio di indirizzamento con una richiesta sola: 16 MB coprono un
 * framebuffer 2560x1600 a 32 bit e restano lontani dall'essere «tutto». */
#define MMIO_BYTE_MAX   (16u * 1024u * 1024u)   /* 16 MB: ci sta un framebuffer */

/* The window at `fis`, `chiesti` bytes (with MMIO_CONDIVISA or not); where the
 * process sees it in *virt. For SYS_MMIO_MAP and SYS_MMIO_MAP64. */
static int32_t mmio_finestra(paddr_t fis, uint32_t chiesti, uint32_t *virt)
{
    Process  *proc = proc_get_current();
    paddr_t   base, fine;
    uint32_t  dentro, pagine, vaddr, i, limite_ram;

    uint32_t  cond, byte;
    int32_t   rc;

    cond = (chiesti & MMIO_CONDIVISA) ? 1u : 0u;
    byte = chiesti & ~MMIO_CONDIVISA;
    if (byte == 0) return ERR(EINVAL);
    if (byte > MMIO_BYTE_MAX) return ERR(EINVAL);

    if (!e_un_driver(proc, "mmio_map")) return ERR(EPERM);

    /* ! L'OFFSET DENTRO LA PAGINA VA CONSERVATO. Un BAR non e' per forza
     * allineato a 4096: si mappa la pagina che lo contiene e si RESTITUISCE
     * l'indirizzo esatto. Arrotondare in giu' e tacere darebbe a chi chiama
     * un puntatore che sembra giusto e punta qualche byte prima. */
    dentro = (uint32_t)(fis & (PAGE_SIZE - 1));
    base   = fis - dentro;
    fine   = base + ALIGN_UP(dentro + byte, PAGE_SIZE);
    pagine = (uint32_t)(fine - base) / PAGE_SIZE;

    /* ! IL CONTROLLO CHE VALE PER TUTTI GLI ALTRI: la finestra deve stare
     * SOPRA la RAM. pmm_get_total_pages() conta fino all'indirizzo piu' alto
     * della memoria usabile (lo ricava da E820 in pmm_init), quindi questo e'
     * il primo indirizzo che RAM non e'. */
    limite_ram = pmm_get_total_pages() * PAGE_SIZE;
    /* ! EXCEPT THE LEGACY HOLE, 0xA0000-0xFFFFF (0.327, voce 99): VGA memory
     * and the option ROMs. Below the end of RAM, but never RAM: E820 says
     * reserved and the PMM never hands it out. An IGP has no ROM chip, its
     * video BIOS (with the PLL reference clock) lives ONLY at 0xC0000; the
     * check above made it unreadable and sonda.drv -rom failed. Stupid. */
    if (base >= 0xA0000u && fine <= 0x100000u && fine > base) {
        /* the legacy hole: fine */
    } else if (base < limite_ram) {
        klog(LOG_WARN, "SYSCALL mmio_map: PID %u chiede 0x%08x, che e' RAM "
             "(la RAM finisce a 0x%08x) - rifiutato",
             proc->pid, (uint32_t)fis, limite_ram);
        return ERR(EPERM);
    }
#if defined(__x86_64__)
    /* above 4 GB the same rule, with the end of the RAM that is up there */
    if (base >= 0x100000000ull && base < pmm_alta_fine()) {
        klog(LOG_WARN, "SYSCALL mmio_map: PID %u chiede 0x%x%08x, che e' RAM oltre i "
             "4 GB - rifiutato", proc->pid, (uint32_t)(base >> 32), (uint32_t)base);
        return ERR(EPERM);
    }
#endif
    if (fine < base) return ERR(EINVAL);        /* traboccato */

    if (proc->heap_max == 0) return ERR(ENOMEM);

    /* one card, one driver (0.374): see hw_rivendica. A window granted and
     * then not mapped (no room) stays claimed until the process ends: the
     * driver could not use the card anyway.
     * ! THE BYTES ASKED, NOT THE PAGES (seen on the test PC, 30/11): the
     * EHCI of the MCP73 is 256 bytes at 0xfce7ec00 and the OHCI starts at
     * 0xfce7f000; claiming whole pages gave the OHCI to ehci.drv. */
    rc = hw_rivendica(proc, HW_MMIO, fis,
                      (fis + byte < fis) ? (paddr_t)~(paddr_t)0 : fis + byte,
                      cond);
    if (rc != 0) return rc;

    vaddr = ALIGN_UP(proc->heap_end, PAGE_SIZE);
    if (vaddr < USER_SPACE_BASE) vaddr = USER_SPACE_BASE;
    if (vaddr > proc->heap_max ||
        pagine > (proc->heap_max - vaddr) / PAGE_SIZE) return ERR(ENOMEM);

    for (i = 0; i < pagine; i++) {
        /* ! NON si azzera la pagina fisica, al contrario di dma_alloc:
         * quelli sono REGISTRI. Scriverci zeri vorrebbe dire azzerare il
         * dispositivo prima ancora che il driver lo guardi. */
        if (paging_map_page(proc->page_directory,
                            vaddr + i * PAGE_SIZE,
                            base + (paddr_t)i * PAGE_SIZE,
                            PG_PRESENT | PG_USER | PG_WRITABLE | PG_NOEXEC | PG_FISSA |
                            PG_CACHE_DIS | PG_WRITE_THRU) != 0) {
            uint32_t j;
            for (j = 0; j < i; j++)
                paging_unmap_page(proc->page_directory, vaddr + j * PAGE_SIZE);
            return ERR(ENOMEM);
        }
    }

    proc->heap_end = vaddr + pagine * PAGE_SIZE;
    *virt = vaddr + dentro;

    klog(LOG_INFO, "SYSCALL mmio_map: PID %u, fisico 0x%x%08x -> virt 0x%08x "
         "(%u pagine, non cacheabili)", proc->pid, (uint32_t)((uint64_t)fis >> 32),
         (uint32_t)fis, *virt, pagine);
    return 0;
}

int32_t sys_mmio_map(InterruptFrame *frame)
{
    MmioZona *z = (MmioZona *)FR_A1(frame);
    uint32_t  virt;
    int32_t   rc;

    if (!syscall_verify_scrivi(z, sizeof(MmioZona))) return ERR(EFAULT);
    rc = mmio_finestra(z->fisico, z->byte, &virt);
    if (rc == 0) z->virt = virt;
    return rc;
}

/* SYS_MMIO_MAP64 (326, 0.398): see syscall.h */
static int32_t sys_mmio_map64(InterruptFrame *frame)
{
    MmioZona64 *z = (MmioZona64 *)FR_A1(frame);
    uint32_t    virt;
    int32_t     rc;

    if (!syscall_verify_scrivi(z, sizeof(MmioZona64))) return ERR(EFAULT);
    if ((uint64_t)(paddr_t)z->fisico != z->fisico) return ERR(EINVAL);  /* 32-bit kernel */
    rc = mmio_finestra((paddr_t)z->fisico, z->byte, &virt);
    if (rc == 0) z->virt = virt;
    return rc;
}

/* =============================================================================
 * SYS_BLK_OFFRI (208) / SYS_BLK_ATTENDI (209) / SYS_BLK_RISPOSTA (210)
 * Un disco servito da un processo in ring 3.
 *
 * Qui c'e' SOLO IL CONFINE — verificare i puntatori dell'utente e copiare i
 * settori nella direzione giusta. Il meccanismo, e il perche' di ogni sua
 * parte, stanno in kernel/block/blkr3.c e kernel/include/blkr3.h.
 * ============================================================================= */

static void kcopia_byte(uint8_t *dst, const uint8_t *src, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++) dst[i] = src[i];
}

int32_t sys_blk_offri(InterruptFrame *frame)
{
    BlkOfferta *u    = (BlkOfferta *)FR_A1(frame);
    Process    *self = proc_get_current();
    char        nome[BLKINFO_NOME_MAX];
    uint64_t    settori;
    uint32_t    byte_settore, sola_lettura;

    /* ! SOLO PER I DRIVER, come ioport_bind e mmio_map. Chi offre un disco
     * decide cosa il filesystem ci legge dentro: un programma qualunque
     * potrebbe presentare un finto volume e farci montare quello che gli
     * pare. Passa dallo stesso varco degli altri accessi all'hardware. */
    if (!e_un_driver(self, "blk_offri")) return ERR(EPERM);
    if (!syscall_verify_ptr(u, sizeof(BlkOfferta))) return ERR(EFAULT);

    kstrcpy(nome, u->nome, sizeof(nome));
    settori      = ((uint64_t)u->settori_hi << 32) | (uint64_t)u->settori_lo;
    byte_settore = u->byte_settore;
    sola_lettura = u->sola_lettura;

    return blkr3_offri(self->pid, nome, settori, byte_settore,
                       sola_lettura ? 1 : 0);
}

int32_t sys_blk_attendi(InterruptFrame *frame)
{
    BlkRichiesta *u    = (BlkRichiesta *)FR_A1(frame);
    uint32_t      ms   = FR_A2(frame);
    Process      *self = proc_get_current();
    uint32_t      op = 0, n = 0, quale = 0, max = 0;
    uint64_t      lba = 0;
    void         *dati;
    uint8_t      *sorgente;
    int32_t       rc;

    if (!e_un_driver(self, "blk_attendi")) return ERR(EPERM);
    if (!syscall_verify_scrivi(u, sizeof(BlkRichiesta))) return ERR(EFAULT);

    dati = u->dati;
    max  = u->dati_max;

    /* Il buffer del servente si controlla PRIMA di dormire: scoprire che non
     * e' valido dopo aver preso una richiesta vorrebbe dire lasciarla in mano
     * a nessuno, con il chiamante che aspetta. An area is the kernel's. */
    if (!(max & BLKR3_AREA) && max > 0 && !syscall_verify_scrivi(dati, max)) return ERR(EFAULT);

    rc = blkr3_attendi(self->pid, &op, &lba, &n, &quale, ms);
    if (rc != 0) return rc;

    if (max & BLKR3_AREA) {
        /* (0.393) the device's area: made at its first request, then its
         * sectors are there already - nothing to copy */
        uint32_t av = 0, ab = 0;
        int      via = 0;

        rc = blkr3_area_prepara(self, max & ~BLKR3_AREA,
                                (uint32_t)(uintptr_t)dati);
        if (rc == 0) rc = blkr3_in_corso(self->pid, &via, &av, &ab);
        if (rc != 0) {
            klog(LOG_ERROR, "SYSCALL blk_attendi: PID %u, nessuna area (%d)", self->pid, rc);
            blkr3_risposta(self->pid, -EIO);
            return rc;
        }
        u->dati     = (void *)(uintptr_t)av;
        u->dati_max = BLKR3_AREA | ab;
        dati = u->dati;
        max  = ab;
        if (via) {
            u->op      = op;
            u->lba_lo  = (uint32_t)(lba & 0xFFFFFFFFu);
            u->lba_hi  = (uint32_t)(lba >> 32);
            u->settori = n;
            u->quale   = quale;
            return 0;
        }
        /* this first request came the old way, through d->dati: copied into
         * the area below as into a driver's buffer */
    }
    if (n > BLKR3_SETTORI_MAX) return ERR(EINVAL);   /* voce 50: never past d->dati */

    u->op      = op;
    u->lba_lo  = (uint32_t)(lba & 0xFFFFFFFFu);
    u->lba_hi  = (uint32_t)(lba >> 32);
    u->settori = n;
    u->quale   = quale;

    /* In scrittura i byte da mettere sul disco viaggiano ORA: il servente li
     * trova gia' nel proprio buffer quando questa chiamata rende. */
    if (op == BLKR3_SCRIVI && n > 0) {
        sorgente = (uint8_t *)blkr3_dati(self->pid, NULL);
        if (sorgente == NULL) return ERR(EIO);
        if (n * 512u > max) return ERR(EINVAL);
        kcopia_byte((uint8_t *)dati, sorgente, n * 512u);
    }

    return 0;
}

int32_t sys_blk_risposta(InterruptFrame *frame)
{
    BlkRichiesta *u     = (BlkRichiesta *)FR_A1(frame);
    int32_t       esito = (int32_t)FR_A2(frame);
    Process      *self  = proc_get_current();
    uint8_t      *dest;
    uint32_t      n, max;
    void         *dati;

    if (!e_un_driver(self, "blk_risposta")) return ERR(EPERM);
    if (!syscall_verify_ptr(u, sizeof(BlkRichiesta))) return ERR(EFAULT);

    dati = u->dati;
    max  = u->dati_max;
    /* (0.393) sectors in the area: the caller copies them, nothing here */
    {
        int      via = 0;
        uint32_t av = 0, ab = 0;

        if (blkr3_in_corso(self->pid, &via, &av, &ab) == 0 && via)
            return blkr3_risposta(self->pid, esito);
        if (max & BLKR3_AREA) {
            /* the first request of an area went the old way: from the area */
            if (av == 0 || (uintptr_t)dati != av) return ERR(EINVAL);
            max = ab;
        }
    }
    /* ! THE SERVER'S COUNT IS NOT TRUSTED (analisi voce 50): settori > 8
     * from a buggy driver copied past d->dati (4 KB) into the kernel. */
    n    = blkr3_n_in_corso(self->pid);
    if (n > BLKR3_SETTORI_MAX) return ERR(EINVAL);

    /* In lettura i settori tornano indietro ORA. ! SOLO SE E' ANDATA BENE:
     * copiare il buffer di un servente che ha appena detto «errore» vorrebbe
     * dire consegnare al filesystem dei byte che non sono mai stati letti da
     * nessun disco — e quelli hanno l'aria di dati veri. */
    if (esito == 0 && blkr3_op_in_corso(self->pid) == BLKR3_LEGGI && n > 0) {
        if (max > 0 && !syscall_verify_ptr(dati, max)) return ERR(EFAULT);
        if (n * 512u > max) return ERR(EINVAL);
        dest = (uint8_t *)blkr3_dati(self->pid, NULL);
        if (dest == NULL) return ERR(ENOENT);
        kcopia_byte(dest, (const uint8_t *)dati, n * 512u);
    }

    return blkr3_risposta(self->pid, esito);
}

/* =============================================================================
 * SYS_BLK_SCANSIONA (211) — le partizioni di un dispositivo servito da un
 * processo. Il perche' della separazione da blk_offri sta in blk.h.
 * ============================================================================= */
/* =============================================================================
 * SYS_BLK_ESPELLI (212) — ritira una chiavetta perche' la si vuole togliere
 *
 * Il perche' per esteso sta sopra il numero, in syscall.h. Qui restano i due
 * controlli che fanno la differenza fra un'espulsione e uno strappo.
 * ============================================================================= */
int32_t sys_blk_espelli(InterruptFrame *frame)
{
    const char   *unome = (const char *)FR_A1(frame);
    char          knome[BLKINFO_NOME_MAX];
    const BlkDev *d;
    int           dev, k, n;

    if (!solo_root("blk_espelli")) return ERR(EPERM);
    if (!syscall_verify_str(unome, BLKINFO_NOME_MAX)) return ERR(EFAULT);

    kstrcpy(knome, unome, sizeof(knome));

    dev = blk_trova(knome);
    if (dev < 0) return ERR(ENOENT);
    d = blk_get(dev);
    if (d == NULL) return ERR(ENOENT);

    /* ! SI ESPELLE IL SUPPORTO, NON LA FINESTRA. Chi scrive «eject /USB/HDD0p1»
     * intende togliere la chiavetta, non smettere di vedere la sua prima
     * partizione: una finestra senza il supporto sotto non e' niente. */
    if (d->tipo == BLK_TIPO_PART && d->padre != BLK_PADRE_ATA) {
        dev = (int)d->padre;
        d   = blk_get(dev);
        if (d == NULL) return ERR(ENOENT);
    }

    /* ! SOLO I DISPOSITIVI SERVITI DA UN PROCESSO. Un disco ATA o un floppy non
     * si «espellono»: non c'e' nessun servente da rimandare a guardare le
     * porte, e toglierli dallo strato a blocchi vorrebbe dire soltanto
     * nascondere un disco che c'e'. */
    if (d->tipo != BLK_TIPO_RING3) return ERR(EINVAL);

    /* ! MONTATO VUOL DIRE NO, E LE PARTIZIONI CONTANO. blk_ritira() di un
     * dispositivo in uso non lo libera: lo lascia GUASTO, cioe' esattamente il
     * guaio che questa syscall esiste per evitare. Meglio un -EBUSY che chi
     * chiama sa spiegare («smonta prima») di un dispositivo zombie. */
    if (blk_occupato(dev)) return ERR(EBUSY);

    n = blk_conta();
    for (k = 0; k < n; k++) {
        const BlkDev *p = blk_get(k);

        if (p == NULL || !p->usato) continue;
        if (p->tipo != BLK_TIPO_PART || p->padre != (uint16_t)dev) continue;
        if (blk_occupato(k)) return ERR(EBUSY);
    }

    klog(LOG_INFO, "SYSCALL blk_espelli('%s')", knome);
    return blkr3_espelli(dev);
}

int32_t sys_blk_scansiona(InterruptFrame *frame)
{
    const char *unome = (const char *)FR_A1(frame);
    char        knome[BLKINFO_NOME_MAX];
    int         dev;

    if (!solo_root("blk_scansiona")) return ERR(EPERM);
    if (!syscall_verify_str(unome, BLKINFO_NOME_MAX)) return ERR(EFAULT);

    kstrcpy(knome, unome, sizeof(knome));

    dev = blk_trova(knome);
    if (dev < 0) return ERR(ENOENT);

    klog(LOG_INFO, "SYSCALL blk_scansiona('%s')", knome);
    return blk_scansiona(dev);
}

/* =============================================================================
 * GLI INVOLUCRI *_gruppo — lo spazio degli indirizzi e' del gruppo (0.230)
 *
 * Il perche' sta in kernel/sched/sched.c, sopra proc_spazio_capo. Qui il
 * come: le syscall che spostano heap_end restano come sono, e lavorano sul
 * PCB del filo che chiama; l'involucro, a lucchetto preso, gli copia prima
 * il heap_end del capogruppo e dopo lo riporta indietro. Un filo solo per
 * volta, e sempre col confine vero.
 * ============================================================================= */
static int32_t con_lo_spazio(int32_t (*fai)(InterruptFrame *), InterruptFrame *frame)
{
    Process *io   = proc_get_current();
    Process *capo = proc_spazio_capo(io);
    int32_t  r;

    if (io == NULL || capo == NULL) return fai(frame);

    proc_spazio_prendi(capo);
    io->heap_end = capo->heap_end;
    r = fai(frame);
    capo->heap_end = io->heap_end;
    buchi_sotto(capo, capo->heap_end);      /* (0.395) sbrk may have come down */
    proc_spazio_lascia(capo);
    return r;
}

int32_t sys_mmap_gruppo(InterruptFrame *f)       { return con_lo_spazio(sys_mmap, f); }
int32_t sys_munmap_gruppo(InterruptFrame *f)     { return con_lo_spazio(sys_munmap, f); }

/* is there anything at va? In RAM, promised, in the swap, or to be read from
 * a file: *pte is what the table says */
static int pagina_c_e(Process *proc, Process *capo, vaddr_t va, uintptr_t *pte)
{
    uint32_t k;

    *pte = paging_pte_leggi(proc->page_directory, va);
    if (*pte != 0) return 1;
    if (capo == NULL) return 0;
    for (k = 0; k < capo->n_vma; k++)
        if (va >= capo->vma[k].vstart && va < capo->vma[k].vend) return 1;
    return zona_contiene(capo, (uint32_t)va);
}

static int32_t sys_msync(InterruptFrame *frame)
{
    uint32_t addr   = FR_A1(frame);
    uint32_t length = FR_A2(frame);
    uint32_t come   = FR_A3(frame);
    uint32_t pages  = length / PAGE_SIZE + ((length & (PAGE_SIZE - 1)) != 0);
    Process *proc   = proc_get_current();
    uint32_t i;
    int      r, buco = 0;

    /* (0.409, listabug K7) MS_ASYNC 1, MS_INVALIDATE 2, MS_SYNC 4 */
    if ((addr & (PAGE_SIZE - 1)) || (come & ~7u) || (come & 5u) == 5u) return ERR(EINVAL);

    if (addr < USER_SPACE_BASE || addr >= USER_SPACE_END) return ERR(ENOMEM);
    if (pages > (USER_SPACE_END - addr) / PAGE_SIZE) return ERR(ENOMEM);
    if (pages == 0) return 0;
    for (i = 0; i < pages && !buco; i++) {
        uintptr_t pte;

        buco = !pagina_c_e(proc, proc_spazio_capo(proc), addr + i * PAGE_SIZE, &pte);
    }
    r = zona_riscrivi(proc, addr, pages);       /* what is there, hole or not: as Linux */
    return r < 0 ? ERR(EIO) : buco ? ERR(ENOMEM) : 0;
}

int32_t sys_msync_gruppo(InterruptFrame *f)      { return con_lo_spazio(sys_msync, f); }

static int32_t sys_scarta(InterruptFrame *frame)
{
    uint32_t addr   = FR_A1(frame);
    uint32_t length = FR_A2(frame);
    uint32_t pages  = ALIGN_UP(length, PAGE_SIZE) / PAGE_SIZE;

    if (addr & (PAGE_SIZE - 1)) return ERR(EINVAL);
    if (pages == 0) return 0;
    if (addr < USER_SPACE_BASE || addr >= USER_SPACE_END ||
        pages > (USER_SPACE_END - addr) / PAGE_SIZE) return ERR(EINVAL);
    return paging_scarta(proc_get_current(), addr, pages) == 0 ? 0 : ERR(EINVAL);
}

int32_t sys_scarta_gruppo(InterruptFrame *f)     { return con_lo_spazio(sys_scarta, f); }

static int32_t sys_residenti(InterruptFrame *frame)
{
    uint32_t  addr   = FR_A1(frame);
    uint32_t  length = FR_A2(frame);
    uint8_t  *vec    = (uint8_t *)(uintptr_t)FR_A3(frame);
    uint32_t  pages  = ALIGN_UP(length, PAGE_SIZE) / PAGE_SIZE;
    Process  *proc   = proc_get_current();
    Process  *capo   = proc_spazio_capo(proc);
    uint32_t  i;

    if (addr & (PAGE_SIZE - 1)) return ERR(EINVAL);
    if (pages == 0) return 0;
    if (addr < USER_SPACE_BASE || addr >= USER_SPACE_END ||
        pages > (USER_SPACE_END - addr) / PAGE_SIZE) return ERR(ENOMEM);
    if (!syscall_verify_scrivi(vec, pages)) return ERR(EFAULT);
    for (i = 0; i < pages; i++) {
        uintptr_t pte;

        if (!pagina_c_e(proc, capo, addr + i * PAGE_SIZE, &pte)) return ERR(ENOMEM);
        vec[i] = (pte & PG_PRESENT) ? 1u : 0u;
    }
    return 0;
}

int32_t sys_residenti_gruppo(InterruptFrame *f)  { return con_lo_spazio(sys_residenti, f); }

/* the processor time of a thread or of its process: the ticks it ran (the
 * timer counts them on whoever runs, ticks_total), 10 ms each */
int32_t sys_tempo_cpu(InterruptFrame *frame)
{
    uint32_t  pid    = FR_A1(frame);
    uint32_t  gruppo = FR_A2(frame);
    uint32_t *out    = (uint32_t *)(uintptr_t)FR_A3(frame);
    Process  *p      = pid ? proc_get_by_pid(pid) : proc_get_current();
    uint64_t  t = 0;
    uint32_t  i, capo, hi, lo, r;

    if (!syscall_verify_scrivi(out, 2 * sizeof(uint32_t))) return ERR(EFAULT);
    if (p == NULL) return ERR(ESRCH);
    if (!gruppo) t = p->ticks_total;
    else {
        /* the live threads, the leader, and what the ended ones left on it
         * (a zombie thread is counted there already) */
        capo = p->tgid ? p->tgid : p->pid;
        for (i = 0; i < g_proc_posti; i++) {
            const Process *q = PROC_POSTO(i);

            if (q->state == PROC_UNUSED) continue;
            if (q->pid == capo) t += q->ticks_total + q->ticks_fili_finiti;
            else if (q->tgid == capo && q->state != PROC_ZOMBIE) t += q->ticks_total;
        }
    }
    /* t / 100 in two 32-bit steps (no __udivdi3 here): the remainder of
     * the high half is < 100, so the second quotient fits in 32 bits */
    hi = (uint32_t)(t >> 32); lo = (uint32_t)t;
    r  = hi % 100u;
    __asm__ ("divl %4" : "=a"(lo), "=d"(r) : "0"(lo), "1"(r), "rm"(100u));
    out[0] = hi / 100u ? 0xFFFFFFFFu : lo;          /* past 136 years: the top */
    out[1] = r * 10000000u;
    return 0;
}
int32_t sys_sbrk_gruppo(InterruptFrame *f)       { return con_lo_spazio(sys_sbrk, f); }
int32_t sys_shm_apri_gruppo(InterruptFrame *f)   { return con_lo_spazio(sys_shm_apri, f); }
int32_t sys_shm_chiudi_gruppo(InterruptFrame *f) { return con_lo_spazio(sys_shm_chiudi, f); }
int32_t sys_dma_alloc_gruppo(InterruptFrame *f)  { return con_lo_spazio(sys_dma_alloc, f); }
int32_t sys_fb_map_gruppo(InterruptFrame *f)     { return con_lo_spazio(sys_fb_map, f); }
int32_t sys_mmio_map_gruppo(InterruptFrame *f)   { return con_lo_spazio(sys_mmio_map, f); }
int32_t sys_mmio_map64_gruppo(InterruptFrame *f) { return con_lo_spazio(sys_mmio_map64, f); }

/* SYS_SO_MAPPA (0.351, voce 105): a shared object from the kernel's cache
 * (loader/condivise.c) into the space of the group, above the heap as mmap */
static int32_t sys_so_mappa(InterruptFrame *frame)
{
    int32_t     fd   = (int32_t)FR_A1(frame);
    SoEsito    *dove = (SoEsito *)FR_A2(frame);
    const char *nome = (const char *)FR_A3(frame);
    Process    *proc = proc_get_current();
    SoEsito     e;
    int32_t     rc;

    if (!syscall_verify_scrivi(dove, sizeof(SoEsito))) return ERR(EFAULT);
    if (nome != NULL && !syscall_verify_str(nome, PERCORSO_MAX)) nome = NULL;
    if (fd < 0 || fd >= FD_N(proc) || FDV(proc, fd).type != FD_FILE) return ERR(EBADF);
    rc = so_mappa((int)FDV(proc, fd).inode, nome, proc, 0, &e);
    if (rc == 0) *dove = e;
    return rc;
}

int32_t sys_so_mappa_gruppo(InterruptFrame *f)    { return con_lo_spazio(sys_so_mappa, f); }

/* =============================================================================
 * spawn_dal_kernel — un programma lanciato dal kernel, con i suoi argomenti
 * (@RDBOOT passo 3, 22 ottobre 2026)
 *
 * Serve al compito «sistema» (kernel/kernel_main.c), che all'avvio da disco
 * lancia /rdboot/bin/chkdsk sulla partizione di sistema prima di montarla.
 * E' la parte di sys_spawn che costruisce argc/argv sullo stack del figlio,
 * senza ambiente e senza redirezioni: il figlio scrive sulla console
 * `console`, nasce root (uid del kernel) e figlio del chiamante, che lo deve
 * aspettare e raccogliere. Rende il processo GIA' PRONTO, o NULL.
 * ============================================================================= */
Process *spawn_dal_kernel(const char *path, const char *const *argv,
                          uint32_t argc, uint32_t console)
{
    Process      *p;
    ElfLoadResult res;
    uint32_t      i, usp, argv_uptr, envv_uptr, serve = 64;
    uintptr_t     ptr[9];

    if (argc == 0 || argc > 8) return NULL;
    for (i = 0; i < argc; i++) {
        uint32_t len = 0;
        while (argv[i][len]) len++;
        serve += len + 1 + sizeof(uintptr_t);
    }

    p = proc_create(path, 0, PRIO_NORMAL, 0);
    if (p == NULL) return NULL;
    p->console = console;

    if (elf_load_argv(path, p, &res, serve) != 0) {
        proc_kill(p->pid);
        proc_reap_zombie(p);
        return NULL;
    }

    usp = res.user_stack_top;
    for (i = 0; i < argc; i++) {
        uint32_t len = 0;
        while (argv[i][len]) len++;
        len++;
        usp -= len;
        if (spawn_write_user(p->page_directory, usp, argv[i], len) != 0) goto rotto;
        ptr[i] = usp;
    }
    ptr[argc] = 0;

#define PAROLA  sizeof(uintptr_t)
    usp &= ~(uint32_t)(PAROLA - 1);
    usp -= (argc + 1) * PAROLA;
    argv_uptr = usp;
    for (i = 0; i <= argc; i++)
        if (spawn_write_user(p->page_directory, usp + i * PAROLA, &ptr[i], PAROLA) != 0)
            goto rotto;
    usp -= PAROLA;                       /* envp[] = { NULL } */
    envv_uptr = usp;
    { uintptr_t z = 0;
      if (spawn_write_user(p->page_directory, usp, &z, PAROLA) != 0) goto rotto; }
#if defined(__x86_64__)
    usp &= ~15u;
    usp -= 4 * PAROLA;
    { uintptr_t t[4];
      t[0] = res.aux; t[1] = argc; t[2] = argv_uptr; t[3] = envv_uptr;
      if (spawn_write_user(p->page_directory, usp, t, sizeof(t)) != 0) goto rotto; }
#else
    usp -= 16;
    { uint32_t t[4];
      t[0] = res.aux; t[1] = argc; t[2] = argv_uptr; t[3] = envv_uptr;
      if (spawn_write_user(p->page_directory, usp, t, sizeof(t)) != 0) goto rotto; }
#endif
#undef PAROLA

    proc_set_entry(p, res.entry_point, usp);
    proc_set_ready(p);
    return p;

rotto:
    klog(LOG_ERROR, "SPAWN: '%s' dal kernel: stack non mappato per gli argomenti", path);
    proc_kill(p->pid);
    proc_reap_zombie(p);
    return NULL;
}

/* =============================================================================
 * sys_priorita - POSIX's nice on the scheduler's classes (0.377, voce 143 D8)
 *
 * Gestione risorse asks "Priorita'" on a row, libc's setpriority and nice()
 * end here. The kernel has five classes, not forty steps: nice < 0 is HIGH
 * (the drivers' class), 0 NORMAL, 1..10 LOW, 11..19 IDLE; RT is not given
 * by nice. Rules (the user's D6: drivers and services are root's): root
 * does anything; a user only his own processes, never a driver, and only
 * downwards - as POSIX, where lowering the nice needs the privilege.
 * ============================================================================= */
static int32_t nice_di(uint32_t prio)
{
    switch (prio) {
    case PRIO_IDLE: return 19;
    case PRIO_LOW:  return 10;
    case PRIO_HIGH: return -10;
    case PRIO_RT:   return -20;
    default:        return 0;
    }
}

int32_t sys_priorita(InterruptFrame *frame)
{
    uint32_t  pid  = FR_A1(frame);
    int32_t   nice = (int32_t)FR_A2(frame);
    Process  *self = proc_get_current();
    Process  *p;
    uint32_t  prio;

    if (self == NULL) return ERR(EINVAL);
    p = pid == 0 ? self : proc_get_by_pid(pid);
    if (p == NULL || p->state == PROC_UNUSED || p->state == PROC_ZOMBIE) return ERR(ESRCH);
    if (p->tgid != p->pid) {                            /* a thread: its process */
        Process *capo = proc_get_by_pid(p->tgid);

        if (capo != NULL) p = capo;
    }
    if (nice == PRIORITA_SOLO_LEGGI) return nice_di(p->priority) + 20;
    if (nice < -20 || nice > 19) return ERR(EINVAL);
    if (p->pid <= 1) return ERR(EPERM);                 /* init stays as it is */

    if (nice < 0)        prio = PRIO_HIGH;
    else if (nice == 0)  prio = PRIO_NORMAL;
    else if (nice <= 10) prio = PRIO_LOW;
    else                 prio = PRIO_IDLE;

    if (self->uid != 0) {
        if (self->uid != p->uid || p->is_driver) return ERR(EPERM);
        if (prio > p->priority) return ERR(EACCES);    /* more priority: root's */
    }
    proc_priorita_gruppo(p, prio);
    klog(LOG_INFO, "SYSCALL priorita(%u, %d) da PID %u: classe %u", p->pid, nice, self->pid, prio);
    return nice_di(prio) + 20;
}

/* =============================================================================
 * SYS_LOGO (293, kernel 0.378, voce 150) - the boot logo, see vga.c and
 * kernel/include/syscall.h
 * ========================================================================== */
int32_t sys_logo(InterruptFrame *frame)
{
    uint32_t  op = (uint32_t)FR_A1(frame);
    Process  *self = proc_get_current();

    if (op == LOGO_STATO) return (int32_t)vga_logo_stato();
    if (self != NULL && self->uid != 0) return ERR(EPERM);
    if (op == LOGO_AVANZA) { vga_logo_avanza((uint32_t)FR_A2(frame)); return 0; }
    if (op == LOGO_FINE)   { vga_logo_fine(1); return 0; }
    return ERR(EINVAL);
}

/* =============================================================================
 * SYS_TRACCIA (295, 0.382) - see kernel/include/syscall.h. The lines are
 * written by syscall_handler (kernel/syscall/syscall.c), on the way out.
 * ============================================================================= */
int32_t sys_traccia(InterruptFrame *frame)
{
    Process *p = proc_get_current();
    uint32_t l = FR_A1(frame);
    int32_t  prima;

    if (p == NULL) return ERR(ESRCH);
    if (l > 2) return ERR(EINVAL);
    prima = p->traccia;
    p->traccia = (uint8_t)l;
    return prima;
}

/* =============================================================================
 * SYS_COLLEGAMENTO (296, 0.382) - see kernel/include/syscall.h. The paths
 * are made absolute here as everywhere (resolve_path); following the links
 * is the VFS's (segui_nl in kernel/fs/vfs.c).
 * ============================================================================= */
int32_t sys_collegamento(InterruptFrame *frame)
{
    uint32_t    op = FR_A1(frame);
    const char *p1 = (const char *)FR_A2(frame);
    char        a1[PERCORSO_MAX], a2[PERCORSO_MAX];
    int32_t     r;

    switch (op) {
    case COLL_READLINK: {
        char    *buf = (char *)FR_A3(frame);
        uint32_t n   = FR_A4(frame);
        char     t[PERCORSO_MAX];
        uint32_t k;

        if (n == 0) return ERR(EINVAL);
        if (!syscall_verify_scrivi(buf, n)) return ERR(EFAULT);
        if ((r = risolvi_utente(p1, a1, sizeof(a1))) != 0) return r;
        r = vfs_readlink(a1, t, sizeof(t));
        if (r < 0) return r;
        if ((uint32_t)r > n) r = (int32_t)n;          /* POSIX: cut, no NUL */
        for (k = 0; k < (uint32_t)r; k++) buf[k] = t[k];
        return r;
    }
    case COLL_SYMLINK: {
        const char *p2 = (const char *)FR_A3(frame);

        /* the target is TEXT, kept as written: relative stays relative */
        if ((r = stringa_da_utente(a1, p1, sizeof(a1))) < 0) return r;
        if ((r = risolvi_utente(p2, a2, sizeof(a2))) != 0) return r;
        return vfs_symlink(a1, a2);
    }
    case COLL_LINK: {
        const char *p2 = (const char *)FR_A3(frame);

        if ((r = risolvi_utente(p1, a1, sizeof(a1))) != 0) return r;
        if ((r = risolvi_utente(p2, a2, sizeof(a2))) != 0) return r;
        return vfs_link(a1, a2);
    }
    case COLL_LSTAT: {
        Stat   *st = (Stat *)FR_A3(frame);
        VfsStat vs;

        if (!syscall_verify_scrivi(st, sizeof(Stat))) return ERR(EFAULT);
        if ((r = risolvi_utente(p1, a1, sizeof(a1))) != 0) return r;
        /* the devices and the ptys have no links: stat says it all */
        if (dev_speciale(a1) >= 0 || dev_pty_nome(a1) != -2) return stat_assoluto(a1, st);
        r = vfs_lstat_utente(a1, &vs);
        if (r != 0) return r;
        stat_da_vfs(&vs, st);
        return 0;
    }
    default:
        return ERR(EINVAL);
    }
}
