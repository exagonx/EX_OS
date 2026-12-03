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
#include "idt.h"
#include "syscall.h"
#include "extaskbar_abi.h"
#include "sched.h"
#include "condivise.h"   /* SYS_SO_MAPPA (0.351) */
#include "vfs.h"   /* vfs_sync: chi esce interrotto riversa come chi esce da se' */

static SyscallFn syscall_table[SYSCALL_COUNT];

int syscall_verify_ptr(const void *ptr, uint32_t size)
{
    uintptr_t addr = (uintptr_t)ptr;
    if (ptr == NULL)                  return 0;
    /* ! BELOW 64 MB IS THE KERNEL (analisi_kernel voce 4): identity-mapped
     * in every directory, and the old "< 0x1000" let write(1, 0x100000, n)
     * dump the kernel and read() overwrite it. Nothing of a program lives
     * there: executables from USER_SPACE_BASE, libraries from DL_LIBS_BASE. */
    if (addr < USER_SPACE_BASE)       return 0;
    if (addr >= USER_SPACE_END)       return 0;
    if (addr + size < addr)           return 0;
    if (addr + size > USER_SPACE_END) return 0;
    return 1;
}

int syscall_verify_str(const char *str, uint32_t max_len)
{
    uint32_t i;
    if (!syscall_verify_ptr(str, 1)) return 0;
    for (i = 0; i < max_len; i++) {
        if ((uintptr_t)(str + i) >= USER_SPACE_END) return 0;
        if (str[i] == '\0') return 1;
    }
    return 0;
}

void syscall_handler(InterruptFrame *frame)
{
    uint32_t num   = FR_RET(frame);
    uint32_t punto = num & SYS_PUNTO;      /* a cancellation point (0.349) */
    int32_t  ret;

    num &= ~SYS_PUNTO;
    /* ! OFF IN THE FRAME TOO: handlers read the number there (ipc_recv_tmo
     * picks the wait a signal cuts by it), and with the bit on they took
     * the one nothing cuts */
    FR_NUM(frame) = num;
    if (proc_get_current() != NULL) proc_get_current()->sc_ultima = num;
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
        ret = syscall_table[num](frame);
        if (proc_get_current() != NULL) proc_get_current()->in_punto = 0;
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
    /* voce 6: a thread whose group is ending finishes in bkl_esci, a few
     * instructions from here; not as a fault, and with no signal. */
    if (proc_get_current() != NULL && proc_get_current()->da_finire) return;

    if (proc_interrotto()) {
        Process *p = proc_get_current();

        klog(LOG_INFO, "SYSCALL: PID %u interrotto, esce", p ? p->pid : 0);
        vfs_sync();
        proc_esci_fatale(130);  /* 128 + 2, come Unix riporta un Ctrl+C */
    }

    /* Signals sent to this thread (kill, raise, pthread_kill) come out here,
     * on the way back to ring 3, where the registers to save are all in the
     * frame. Only from ring 3: a syscall made by the kernel itself has no
     * user stack to put a frame on. See kernel/sched/segnali.c. */
    {
        Process *p = proc_get_current();

        if (p != NULL && (frame->cs & 3) == 3 &&
            (p->seg_pendenti & ~p->seg_bloccati) != 0) {
            if (ret == ERR(EINTR)) {
                segnali_riavvia(frame, num);  /* SA_RESTART */
                /* restarted: still a cancellation point the second time */
                if (FR_NUM(frame) == num) FR_NUM(frame) = num | punto;
            }
            segnali_consegna(frame);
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
    syscall_table[SYS_CONSOLE_CTRLC]  = sys_console_ctrlc;
    syscall_table[SYS_CONSOLE_PRONTO] = sys_console_pronto;

    for (i = 0; i < SYSCALL_COUNT; i++) if (syscall_table[i]) count++;
    klog(LOG_INFO, "SYSCALL: %u syscall registrate (int 0x80)", count);
}
