/* =============================================================================
 * kernel/syscall/syscall.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * ============================================================================= */

#include "kernel.h"
#include "filemap.h"     /* fm_periodica (0.388) */
#include "idt.h"
#include "syscall.h"
#include "utente.h"
#include "extaskbar_abi.h"
#include "sched.h"
#include "sessioni.h"
#include "seccomp.h"
#include "condivise.h"   /* SYS_SO_MAPPA (0.351) */
#include "vga.h"   /* vga_solo_seriale: SYS_TRACCIA's lines */
#include "vfs.h"   /* vfs_sync: chi esce interrotto riversa come chi esce da se' */

static SyscallFn syscall_table[SYSCALL_COUNT];

/* SMAP (193.4): calls that never use a program's pointer directly, only
 * through utente.c or not at all. They run with the program's memory shut.
 * ! READ THE WHOLE CALL BEFORE ADDING ONE: a miss is a panic. */
static const uint8_t g_chiuse[SYSCALL_COUNT] = {
    [SYS_EXIT] = 1, [SYS_CLOSE] = 1, [SYS_DUP] = 1, [SYS_DUP2] = 1,
    [SYS_GETPID] = 1, [SYS_GETPPID] = 1, [SYS_SCHED_YIELD] = 1,
    [SYS_SLEEP] = 1, [SYS_UPTIME] = 1, [SYS_SYNC] = 1, [SYS_SEG_MANDA] = 1,
    [SYS_PRIORITA] = 1, [SYS_TRACCIA] = 1, [SYS_PRESA] = 1, [SYS_TCB] = 1,
    [SYS_ATTIVITA] = 1, [SYS_EVENTFD] = 1, [SYS_INOTIFY_CREA] = 1,
    [SYS_LOGO] = 1, [SYS_GETUID] = 1, [SYS_SETUID] = 1, [SYS_FCHMOD] = 1,
    [SYS_FCHOWN] = 1, [SYS_FSYNC] = 1, [SYS_FTRUNCATE] = 1, [SYS_LSEEK] = 1,
    [SYS_FTRUNCATE64] = 1, [SYS_SETPGID] = 1, [SYS_GETPGID] = 1,
    [SYS_SETSID] = 1, [SYS_GETSID] = 1,
    [SYS_UMASK] = 1, [SYS_SETGROUPS] = 1, [SYS_GETGROUPS] = 1, [SYS_FLOCK] = 1,
};

int syscall_verify_zona(const void *ptr, uintptr_t size)
{
    return utente_intervallo((uintptr_t)ptr, size);
}

/* ! THE PAGES TOO, NOT ONLY THE RANGE (0.401, voce 179 A): a pointer into a
 * hole passed the check, and the program died inside the kernel. */
int syscall_verify_ptr(const void *ptr, uintptr_t size)
{
    return utente_intervallo((uintptr_t)ptr, size) && utente_fin_dove(ptr, size, 0) == size;
}

int syscall_verify_scrivi(void *ptr, uintptr_t size)
{
    return utente_intervallo((uintptr_t)ptr, size) && utente_fin_dove(ptr, size, 1) == size;
}

int syscall_verify_str(const char *str, uint32_t max_len)
{
    return stringa_da_utente(NULL, str, max_len) >= 0;
}

/* ---- SYS_TRACCIA's lines (0.382): the serial line only, no console ---- */
static void tr_s(const char *s) { while (*s) vga_solo_seriale(*s++); }

static void tr_num(uint32_t v, int esa)
{
    char     b[12];
    int      i = 0;
    uint32_t base = esa ? 16u : 10u;

    if (esa) tr_s("0x");
    do { b[i++] = "0123456789abcdef"[v % base]; v /= base; } while (v && i < 11);
    while (i) vga_solo_seriale(b[--i]);
}

/* the calls whose first argument is a path */
static int tr_percorso(uint32_t num)
{
    return num == SYS_OPEN || num == SYS_STAT || num == SYS_CHDIR || num == SYS_EXEC ||
           num == SYS_READDIR || num == SYS_MKDIR || num == SYS_RMDIR || num == SYS_UNLINK ||
           num == SYS_RENAME || num == SYS_TRUNCATE || num == SYS_TRUNCATE64 || num == SYS_CHMOD || num == SYS_STATFS;
}

static void tr_riga(Process *p, uint32_t num, InterruptFrame *frame, int32_t ret)
{
    tr_s("TRACCIA ");
    tr_num(p->pid, 0);
    tr_s(" ");
    tr_s(p->name);
    tr_s(" ");
    tr_num(num, 0);
    tr_s("(");
    if (tr_percorso(num) && syscall_verify_str((const char *)(uintptr_t)FR_A1(frame), 256)) {
        const char *q = (const char *)(uintptr_t)FR_A1(frame);
        int         i;

        vga_solo_seriale('"');
        for (i = 0; q[i] && i < 200; i++) vga_solo_seriale(q[i] >= 32 && q[i] < 127 ? q[i] : '?');
        vga_solo_seriale('"');
    } else {
        tr_num((uint32_t)FR_A1(frame), 1);
    }
    tr_s(",");
    tr_num((uint32_t)FR_A2(frame), 1);
    tr_s(",");
    tr_num((uint32_t)FR_A3(frame), 1);
    tr_s(") -> ");
    if (ret < 0) { tr_s("-"); tr_num((uint32_t)-ret, 0); }
    else tr_num((uint32_t)ret, 0);
    tr_s("\n");
}

void syscall_handler(InterruptFrame *frame)
{
    uint32_t num   = FR_RET(frame);
    uint32_t punto = num & SYS_PUNTO;      /* a cancellation point (0.349) */
    int32_t  ret;
    uintptr_t ac;

    num &= ~SYS_PUNTO;
    /* ! OFF IN THE FRAME TOO: handlers read the number there (ipc_recv_tmo
     * picks the wait a signal cuts by it), and with the bit on they took
     * the one nothing cuts */
    FR_NUM(frame) = num;
    if (proc_get_current() != NULL) proc_get_current()->sc_ultima = num;
    /* D42: the filters first, before even "not implemented", as Linux */
    if (proc_get_current() != NULL && proc_get_current()->sc_modo) {
        int esito;

        ac = utente_apri();
        esito = seccomp_controlla(frame, num, &ret);
        utente_chiudi(ac);

        if (esito == 0) { FR_RET(frame) = (uint32_t)ret; goto uscita; }
        if (esito < 0) goto uscita;     /* TRAP: the frame holds the Linux view */
    }
    if (num >= SYSCALL_COUNT || syscall_table[num] == NULL) {
        klog(LOG_WARN, "SYSCALL: %u non implementata (PID %u)",
             num, proc_get_current() ? proc_get_current()->pid : 0);
        FR_RET(frame) = (uint32_t)ERR(ENOSYS);
        return;
    }

    klog(LOG_DEBUG, "SYSCALL: %u ebx=0x%x ecx=0x%x edx=0x%x PID=%u",
         num, FR_A1(frame), FR_A2(frame), FR_A3(frame),
         proc_get_current() ? proc_get_current()->pid : 0);

    /* ! A CANCELLATION POINT WITH THE REQUEST ALREADY THERE DOES NOTHING
     * (0.349): POSIX wants it to act even when the call would not wait (a
     * read with data ready), and this is where the libc learns it, with no
     * syscall of its own to ask first. */
    if (punto && proc_get_current() != NULL && proc_get_current()->ferma) {
        ret = ERR(EINTR);
    } else {
        if (punto && proc_get_current() != NULL) proc_get_current()->in_punto = 1;
        ac = g_chiuse[num] ? 0x40000u : utente_apri();
        ret = syscall_table[num](frame);
        utente_chiudi(ac);
        if (proc_get_current() != NULL) proc_get_current()->in_punto = 0;
    }
    {
        Process *p = proc_get_current();

        if (p != NULL && p->traccia && (ret < 0 || p->traccia == 2) && num != SYS_TRACCIA) {
            ac = utente_apri();
            tr_riga(p, num, frame, ret);
            utente_chiudi(ac);
        }
    }
#if defined(__x86_64__)
    /* @EXOS-64: il ritorno da un segnale ha gia' rimesso TUTTI i registri del
     * programma interrotto, RAX compreso e intero (segnali.c): scriverci il
     * «risultato», che e' di 32 bit, ne taglierebbe la meta' alta. */
    if (num != SYS_SEG_RITORNO)
#endif
    FR_RET(frame) = (uint32_t)ret;

    /* =========================================================================
     * ! CHI E' STATO INTERROTTO MUORE QUI, E NON DOVE E' STATO INTERROTTO.
     *
     * SYS_INTERROMPI alza un flag e sveglia: non tocca il processo. Ammazzarlo
     * dov'era — dentro il kernel, con una pagina mappata a meta', un lucchetto
     * preso, un settore in volo — vuol dire lasciare quello stato li' per
     * sempre. Questo e' il punto sicuro: la syscall e' finita, le sue strutture
     * sono a posto, e da qui si torna in ring 3.
     *
     * ! IL PROCESSO INTERROTTO NON DEVE MAI RIENTRARE IN RING 3, e per questo
     * il controllo sta qui e non nell'uscita di una singola syscall: qualunque
     * cosa avesse chiesto — leggere, scrivere, dormire — la risposta e' che non
     * la finisce.
     *
     * ! E UN CICLO CHE NON CHIAMA MAI IL KERNEL NON SI FERMA, ed e' dichiarato.
     * Un programma che gira senza chiedere niente a nessuno non passa mai di
     * qui. Fermarlo vorrebbe dire controllare il flag nel gestore del timer,
     * cioe' terminare un processo da dentro un IRQ — proc_exit() fa vfs_sync(),
     * che aspetta il disco: la strada per farlo esiste ma e' un lavoro suo.
     * ========================================================================= */
uscita:
    /* voce 6: a thread whose group is ending finishes in bkl_esci, a few
     * instructions from here; not as a fault, and with no signal. */
    if (proc_get_current() != NULL && proc_get_current()->da_finire) return;

    fm_periodica();     /* 0.388: the shared mappings' pages, every 30 s */

    if (proc_interrotto()) {
        Process *p = proc_get_current();

        klog(LOG_INFO, "SYSCALL: PID %u interrotto, esce", p ? p->pid : 0);
        vfs_sync();
        /* 128 + the signal for SYS_WAITPID, as a Unix shell says it: 130 = Ctrl+C */
        proc_esci_segnale(128 + (int32_t)p->interrotto, (int)p->interrotto);
    }

    /* Signals sent to this thread (kill, raise, pthread_kill) come out here,
     * on the way back to ring 3, where the registers to save are all in the
     * frame. Only from ring 3: a syscall made by the kernel itself has no
     * user stack to put a frame on. See kernel/sched/segnali.c. */
    {
        Process *p = proc_get_current();

        if (p != NULL && (frame->cs & 3) == 3 &&
            (p->seg_pendenti & ~p->seg_bloccati) != 0) {
            ac = utente_apri();
            if (ret == ERR(EINTR)) {
                segnali_riavvia(frame, num);  /* SA_RESTART */
                /* restarted: still a cancellation point the second time */
                if (FR_NUM(frame) == num) FR_NUM(frame) = num | punto;
            }
            segnali_consegna(frame);
            utente_chiudi(ac);
        }
    }
}

void syscall_init(void)
{
    uint32_t i, count = 0;
    klog(LOG_INFO, "SYSCALL: inizializzazione tabella...");
    for (i = 0; i < SYSCALL_COUNT; i++) syscall_table[i] = NULL;

    syscall_table[SYS_EXIT]        = sys_exit;
    syscall_table[SYS_SPAWN]       = sys_spawn;
    syscall_table[SYS_READ]        = sys_read;
    syscall_table[SYS_WRITE]       = sys_write;
    syscall_table[SYS_OPEN]        = sys_open;
    syscall_table[SYS_CLOSE]       = sys_close;
    syscall_table[SYS_DUP]         = sys_dup;
    syscall_table[SYS_PIPE]        = sys_pipe;
    syscall_table[SYS_RENAME]      = sys_rename;
    syscall_table[SYS_DUP2]        = sys_dup2;
    syscall_table[SYS_FCNTL]       = sys_fcntl;
    syscall_table[SYS_WAITPID]     = sys_waitpid;
    syscall_table[SYS_THREAD_CREA]    = sys_thread_crea;
    syscall_table[SYS_THREAD_ESCI]    = sys_thread_esci;
    syscall_table[SYS_THREAD_ATTENDI] = sys_thread_attendi;
    syscall_table[SYS_ATTESA_DORMI]   = sys_attesa_dormi;
    syscall_table[SYS_ATTESA_SVEGLIA] = sys_attesa_sveglia;
    syscall_table[SYS_THREAD_FERMA]    = sys_thread_ferma;
    syscall_table[SYS_THREAD_FERMARSI] = sys_thread_fermarsi;
    syscall_table[SYS_THREAD_STACCA]   = sys_thread_stacca;
    syscall_table[SYS_THREAD_PILA]     = sys_thread_pila;
    syscall_table[SYS_PROC_GRUPPO]     = sys_proc_gruppo;
    syscall_table[SYS_GETPID]      = sys_getpid;
    syscall_table[SYS_GETPPID]     = sys_getppid;
    syscall_table[SYS_MMAP]        = sys_mmap_gruppo;
    syscall_table[SYS_SO_MAPPA]    = sys_so_mappa_gruppo;
    syscall_table[SYS_MPROTECT]    = sys_mprotect;
    syscall_table[SYS_SEG_AZIONE]   = sys_seg_azione;
    syscall_table[SYS_SEG_MASCHERA] = sys_seg_maschera;
    syscall_table[SYS_SEG_RITORNO]  = sys_seg_ritorno;
    syscall_table[SYS_SEG_PILA]     = sys_seg_pila;
    syscall_table[SYS_SEG_MANDA]    = sys_seg_manda;
    syscall_table[SYS_SEG_ATTENDI]  = sys_seg_attendi;
    syscall_table[SYS_SEG_SOSPENDI] = sys_seg_sospendi;
    syscall_table[SYS_MUNMAP]      = sys_munmap_gruppo;
    syscall_table[SYS_IOCTL]       = sys_ioctl;
    syscall_table[SYS_EXEC]        = sys_exec;
    syscall_table[SYS_SCHED_YIELD] = sys_sched_yield;
    syscall_table[SYS_SLEEP]       = sys_sleep;
    syscall_table[SYS_DORMI]       = sys_dormi;
    syscall_table[SYS_SBRK]        = sys_sbrk_gruppo;
    syscall_table[SYS_GETCWD]      = sys_getcwd;
    syscall_table[SYS_CHDIR]       = sys_chdir;
    syscall_table[SYS_STAT]        = sys_stat;
    syscall_table[SYS_FSTAT]       = sys_fstat;
    syscall_table[SYS_FUSO]        = sys_fuso;
    syscall_table[SYS_FUSO_SET]    = sys_fuso_set;
    syscall_table[SYS_STAT_VECCHIA]  = sys_stat_vecchia;
    syscall_table[SYS_FSTAT_VECCHIA] = sys_stat_vecchia;
    syscall_table[SYS_FTRUNCATE]   = sys_ftruncate;
    syscall_table[SYS_LSEEK]       = sys_lseek;
    syscall_table[SYS_PREAD]       = sys_pread;
    syscall_table[SYS_PWRITE]      = sys_pwrite;
    syscall_table[SYS_LLSEEK]      = sys_llseek;
    syscall_table[SYS_PREAD64]     = sys_pread64;
    syscall_table[SYS_PWRITE64]    = sys_pwrite64;
    syscall_table[SYS_FTRUNCATE64] = sys_ftruncate64;
    syscall_table[SYS_TRUNCATE64]  = sys_truncate64;
    syscall_table[SYS_READDIR]     = sys_readdir;
    syscall_table[SYS_GETENV]      = sys_getenv;
    syscall_table[SYS_MKDIR]       = sys_mkdir;
    syscall_table[SYS_RMDIR]       = sys_rmdir;
    syscall_table[SYS_UNLINK]      = sys_unlink;
    syscall_table[SYS_VERSION]     = sys_version;
    syscall_table[SYS_UPTIME]      = sys_uptime;
    syscall_table[SYS_MEMINFO]     = sys_meminfo;
    syscall_table[SYS_CPU_INFO]    = sys_cpu_info;
    syscall_table[SYS_KLOG]        = sys_klog;
    syscall_table[SYS_AHCI_PASSA]  = sys_ahci_passa;
    syscall_table[SYS_GUARDIA]     = sys_guardia;
    syscall_table[SYS_SYNC]        = sys_sync;
    syscall_table[SYS_CPUFREQ]     = sys_cpufreq;
    syscall_table[SYS_ATTIVITA]    = sys_attivita;
    syscall_table[SYS_FORK]        = sys_fork;
    syscall_table[SYS_ALLARME]     = sys_allarme;
    syscall_table[SYS_CPU_AFFINITA] = sys_cpu_affinita;
    syscall_table[SYS_IRQ_FRONTI]   = sys_irq_fronti;
    syscall_table[SYS_SMP_LAVORA]  = sys_smp_lavora;
    syscall_table[SYS_PROCINFO]    = sys_procinfo;
    syscall_table[SYS_PROC_USO]    = sys_proc_uso;
    syscall_table[SYS_DISKINFO]    = sys_diskinfo;
    syscall_table[SYS_BLKINFO]     = sys_blkinfo;
    syscall_table[SYS_MOUNT]       = sys_mount;
    syscall_table[SYS_UMOUNT]      = sys_umount;
    syscall_table[SYS_MOUNTINFO]   = sys_mountinfo;
    syscall_table[SYS_BOOTINSTALL] = sys_bootinstall;
    syscall_table[SYS_PARTWRITE]   = sys_partwrite;
    syscall_table[SYS_BLKREAD]     = sys_blkread;
    syscall_table[SYS_BLKWRITE]    = sys_blkwrite;
    syscall_table[SYS_TRUNCATE]    = sys_truncate;
    syscall_table[SYS_REBOOT]      = sys_reboot;
    syscall_table[SYS_IPC_SEND]     = sys_ipc_send;
    syscall_table[SYS_BLK_OFFRI]    = sys_blk_offri;
    syscall_table[SYS_BLK_ATTENDI]  = sys_blk_attendi;
    syscall_table[SYS_BLK_RISPOSTA] = sys_blk_risposta;
    syscall_table[SYS_BLK_SCANSIONA] = sys_blk_scansiona;
    syscall_table[SYS_BLK_ESPELLI]  = sys_blk_espelli;
    syscall_table[SYS_IPC_RECV]     = sys_ipc_recv;
    syscall_table[SYS_IPC_REGISTER] = sys_ipc_register;
    syscall_table[SYS_IPC_LOOKUP]   = sys_ipc_lookup;
    syscall_table[SYS_IRQ_BIND]     = sys_irq_bind;
    syscall_table[SYS_IOPORT_BIND]  = sys_ioport_bind;
    syscall_table[SYS_IOPORT_IN]    = sys_ioport_in;
    syscall_table[SYS_IOPORT_OUT]   = sys_ioport_out;
    syscall_table[SYS_IOPORT_IN16]  = sys_ioport_in16;
    syscall_table[SYS_IOPORT_OUT16] = sys_ioport_out16;
    syscall_table[SYS_IOPORT_IN32]  = sys_ioport_in32;
    syscall_table[SYS_IOPORT_OUT32] = sys_ioport_out32;
    syscall_table[SYS_IOPORT_DIRETTO] = sys_ioport_diretto;
    syscall_table[SYS_IRQ_DONE]     = sys_irq_done;
    syscall_table[SYS_IRQ_UNBIND]   = sys_irq_unbind;
    syscall_table[SYS_FDPROVA]      = sys_fdprova;
    syscall_table[SYS_KBPROVA]      = sys_kbprova;
    syscall_table[SYS_DMA_ALLOC]    = sys_dma_alloc_gruppo;
    syscall_table[SYS_MMIO_MAP]     = sys_mmio_map_gruppo;
    syscall_table[SYS_POLL]         = sys_poll;
    syscall_table[SYS_MODO_TESTO]   = sys_modo_testo;
    syscall_table[SYS_VIDEO_INFO]   = sys_video_info;
    syscall_table[SYS_VIDEO_MODI]   = sys_video_modi;
    syscall_table[SYS_VIDEO_SCHEDA] = sys_video_scheda;
    syscall_table[SYS_VIDEO_CAMBIA] = sys_video_cambia;
    syscall_table[SYS_MODULO]       = sys_modulo;
    syscall_table[SYS_LOG]          = sys_log;
    /* SYS_LIB_APRI (248), SYS_LIB_TROVA (238): retired in 0.351 */
    syscall_table[SYS_FB_MAP]       = sys_fb_map_gruppo;
    syscall_table[SYS_INTERROMPI]   = sys_interrompi;
    syscall_table[SYS_PTY_APRI]     = sys_pty_apri;
    syscall_table[SYS_PTY_CTL]      = sys_pty_ctl;
    syscall_table[SYS_STATPERM]     = sys_statperm;
    syscall_table[SYS_SU]           = sys_su;
    syscall_table[SYS_GETUID]       = sys_getuid;
    syscall_table[SYS_PROC_UID]     = sys_proc_uid;
    syscall_table[SYS_EXTASKBAR]    = sys_extaskbar;
    syscall_table[SYS_SETUID]       = sys_setuid;
    syscall_table[SYS_CHOWN]        = sys_chown;
    syscall_table[SYS_CHMOD]        = sys_chmod;
    syscall_table[SYS_SHM_APRI]     = sys_shm_apri_gruppo;
    syscall_table[SYS_SHM_CHIUDI]   = sys_shm_chiudi_gruppo;
    syscall_table[SYS_RANDOM]       = sys_random;
    syscall_table[SYS_IPC_RECV_TMO] = sys_ipc_recv_tmo;
    syscall_table[SYS_IPC_RECV_SEG]   = sys_ipc_recv_seg;   /* voce 37 */
    syscall_table[SYS_IPC_RECV_SEG_R] = sys_ipc_recv_seg;
    syscall_table[SYS_IPC_RECV_CHI]   = sys_ipc_recv_chi;   /* voce 111 */
    syscall_table[SYS_IPC_FILTRO]     = sys_ipc_filtro;     /* voce 111, 4b */
    syscall_table[SYS_CONSOLE_UTENTE] = sys_console_utente; /* voce 111, 4b */
    syscall_table[SYS_FCHOWN]         = sys_fchown;         /* 0.367, PTY001 */
    syscall_table[SYS_FCHMOD]         = sys_fchmod;
    syscall_table[SYS_SOCKETPAIR]     = sys_socketpair;     /* voce 115 */
    syscall_table[SYS_UNIX_MANDA]     = sys_unix_manda;
    syscall_table[SYS_UNIX_RICEVI]    = sys_unix_ricevi;
    syscall_table[SYS_SHMFD_CREA]     = sys_shmfd_crea;
    syscall_table[SYS_TIME]         = sys_time;
    syscall_table[SYS_TIME_SET]     = sys_time_set;
    syscall_table[SYS_CONSOLE_SWITCH] = sys_console_switch;
    syscall_table[SYS_CONSOLE_WRITE]  = sys_console_write;
    syscall_table[SYS_CONSOLE_INFO]   = sys_console_info;
    syscall_table[SYS_CONSOLE_TESTO]  = sys_console_testo;
    syscall_table[SYS_CONSOLE_REGISTRO] = sys_console_registro;
    syscall_table[SYS_CONSOLE_SETFG]  = sys_console_setfg;
    syscall_table[SYS_CONSOLE_GRAFICA] = sys_console_grafica;
    syscall_table[SYS_FD_RISERVA]  = sys_fd_riserva;
    syscall_table[SYS_FD_LIMITE]   = sys_fd_limite;
    syscall_table[SYS_FSYNC]       = sys_fsync;
    syscall_table[SYS_STATFS]      = sys_statfs;
    syscall_table[SYS_TEMPI]       = sys_tempi;
    syscall_table[SYS_PPOLL]       = sys_ppoll;
    syscall_table[SYS_ATTESA_DORMI_COMUNE]   = sys_attesa_dormi_comune;
    syscall_table[SYS_ATTESA_SVEGLIA_COMUNE] = sys_attesa_sveglia_comune;
    syscall_table[SYS_INOTIFY_CREA]   = sys_inotify_crea;
    syscall_table[SYS_INOTIFY_GUARDA] = sys_inotify_guarda;
    syscall_table[SYS_INOTIFY_TOGLI]  = sys_inotify_togli;
    syscall_table[SYS_PRIORITA]       = sys_priorita;
    syscall_table[SYS_LOGO]           = sys_logo;
    syscall_table[SYS_UNIX_PRESA]     = sys_unix_presa;     /* 0.382 */
    syscall_table[SYS_TRACCIA]        = sys_traccia;        /* 0.382 */
    syscall_table[SYS_SECCOMP]        = sys_seccomp;        /* D42 */
    syscall_table[SYS_PRESA]          = sys_presa;          /* D42 step 3 */
    syscall_table[SYS_VIDEO_AVVIO]    = sys_video_avvio;    /* 0.393, voce 184 */
    syscall_table[SYS_BIOS_BASSA]     = sys_bios_bassa;     /* 0.393, voce 184 D */
    syscall_table[SYS_MONOTONO]       = sys_monotono;       /* 0.393, voce 182 */
    syscall_table[SYS_TCB]            = sys_tcb;            /* 0.393, voce 180 J */
    syscall_table[SYS_BLOCCA]         = sys_blocca;         /* 0.393, voce 181 */
    syscall_table[SYS_STATAT]         = sys_statat;         /* 0.395, D57 */
    syscall_table[SYS_GETDENTS64]     = sys_getdents64;     /* 0.395, D57 */
    syscall_table[SYS_CHROOT]         = sys_chroot;         /* 0.397, vsftpd */
    syscall_table[SYS_ACCESS]         = sys_access;         /* 0.397, vsftpd */
    syscall_table[SYS_SETRESUID]      = sys_setresuid;      /* 0.397, POSIX ids */
    syscall_table[SYS_GETRESUID]      = sys_getresuid;
    syscall_table[SYS_SETRESGID]      = sys_setresgid;
    syscall_table[SYS_GETRESGID]      = sys_getresgid;
    syscall_table[SYS_SETGROUPS]      = sys_setgroups;      /* 0.404, supplementary groups */
    syscall_table[SYS_GETGROUPS]      = sys_getgroups;
    syscall_table[SYS_FLOCK]          = sys_flock;          /* 0.409, listabug K3 */
    syscall_table[SYS_VLEGGI]         = sys_vleggi;         /* and L4 */
    syscall_table[SYS_VSCRIVI]        = sys_vscrivi;
    syscall_table[SYS_SETPGID]        = sys_setpgid;        /* L11, sessioni.c */
    syscall_table[SYS_GETPGID]        = sys_getpgid;
    syscall_table[SYS_SETSID]         = sys_setsid;
    syscall_table[SYS_GETSID]         = sys_getsid;
    syscall_table[SYS_MMIO_MAP64]     = sys_mmio_map64_gruppo; /* 0.398 */
    syscall_table[SYS_BIGLIETTO]      = sys_biglietto;      /* 0.397, sockets over SCM_RIGHTS */
    syscall_table[SYS_IOPERM]         = sys_ioperm;         /* 0.389, voce 173 */
    syscall_table[SYS_COLLEGAMENTO]   = sys_collegamento;   /* 0.382 */
    syscall_table[SYS_EVENTFD]        = sys_eventfd;        /* 0.386 */
    syscall_table[SYS_MSYNC]          = sys_msync_gruppo;   /* 0.388 */
    syscall_table[SYS_TEMPO_CPU]      = sys_tempo_cpu;      /* 0.388 */
    syscall_table[SYS_SCARTA]         = sys_scarta_gruppo;  /* 0.388 */
    syscall_table[SYS_RESIDENTI]      = sys_residenti_gruppo; /* 0.388 */
    syscall_table[SYS_MKNOD]          = sys_mknod;            /* 0.388 */
    syscall_table[SYS_XATTR]          = sys_xattr;            /* 0.388 */
    syscall_table[SYS_UMASK]          = sys_umask;            /* 0.388 */
    syscall_table[SYS_SEG_CODA]       = sys_seg_coda;         /* 0.388 */
    syscall_table[SYS_SEG_ATTENDI_INFO] = sys_seg_attendi_info; /* 0.388 */
    syscall_table[SYS_TIMER]          = sys_timer;            /* 0.388 */
    syscall_table[SYS_ATTENDI_UNIX]   = sys_attendi_unix;     /* 0.388, D44 */
    syscall_table[SYS_CONSOLE_CTRLC]  = sys_console_ctrlc;
    syscall_table[SYS_CONSOLE_PRONTO] = sys_console_pronto;

    for (i = 0; i < SYSCALL_COUNT; i++) if (syscall_table[i]) count++;
    klog(LOG_INFO, "SYSCALL: %u syscall registrate (int 0x80)", count);
}
