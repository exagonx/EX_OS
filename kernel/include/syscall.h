/* =============================================================================
 * kernel/include/syscall.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * ============================================================================= */

#ifndef SYSCALL_H
#define SYSCALL_H

#include "kernel.h"
#include "idt.h"

/* =============================================================================
 * Numeri di syscall (stile Linux x86)
 * ============================================================================= */
#define SYS_EXIT        1
#define SYS_SPAWN       2      /* crea processo figlio autonomo (vedi sys_spawn) */
#define SYS_READ        3
#define SYS_WRITE       4
#define SYS_OPEN        5
#define SYS_CLOSE       6
#define SYS_WAITPID     7
#define SYS_PREAD       8      /* fd, buf, n, pos: at a position, the file's stays */
#define SYS_PWRITE      9
#define SYS_GETPID      20
#define SYS_GETPPID     64

/* =============================================================================
 * L'IDENTITA' — getuid/setuid, numeri di Linux
 *
 * ! setuid SI PUO' CHIAMARE SOLO DA root, E IN UNA DIREZIONE SOLA: si scende,
 * non si sale. Un processo che potesse alzarsi da solo renderebbe i permessi
 * una decorazione — e non c'e' il bit setuid sui file, quindi non esiste
 * nemmeno il caso legittimo in cui servirebbe risalire.
 *
 * ! ED E' COSI' CHE login CAMBIA UTENTE SENZA setuid SUI FILE. init resta
 * root, avvia login che resta root, login chiede le credenziali e poi scende
 * con setuid() prima di lanciare la shell: da quel momento non puo' piu'
 * tornare su. Il privilegio si spende, non si presta.
 * ============================================================================= */
#define SYS_GETUID      24      /* rende l'uid del processo */
/* SYS_PROC_UID (kernel 0.250): the uid of ANOTHER process, ebx = pid; -ESRCH
 * if there is none. A service learns from it who sent a message (IPC does
 * not say), e.g. wifid, which lets only root change the system's network. */
#define SYS_PROC_UID    25
/* SYS_EXTASKBAR (kernel 0.255) = 26: the status bar and the output of the
 * background services - lib/include/extaskbar_abi.h. */
#define SYS_CHOWN      182      /* ebx = percorso, ecx = uid, edx = gid */
#define SYS_CHMOD       15      /* ebx = percorso, ecx = modo */
#define SYS_SETUID      23      /* ebx = uid, ecx = gid. Solo da root */
#define SYS_MMAP        90
#define SYS_MUNMAP      91
#define SYS_IOCTL       54
#define SYS_EXEC        11
#define SYS_SCHED_YIELD 158
#define SYS_SLEEP       162
#define SYS_SBRK        45
#define SYS_GETCWD      183
#define SYS_CHDIR       12
/* 106 and 108 were stat and fstat with the old 14-byte Stat; since 0.339
 * they answer ENOSYS (sys_stat_vecchia), so a program still linked to the
 * old libc fails instead of getting 56 bytes written into 14. */
#define SYS_STAT_VECCHIA   106
#define SYS_FSTAT_VECCHIA  108
#define SYS_STAT        268    /* ebx = percorso, ecx = Stat* (0.339) */
#define SYS_FSTAT       269    /* ebx = fd, ecx = Stat* (0.339, vedi sys_fstat) */
#define SYS_FTRUNCATE   109    /* ftruncate: misura di un file aperto (0.233) */
#define SYS_LSEEK       19
#define SYS_READDIR     141    /* elenca una directory (vedi sys_readdir) */
#define SYS_GETENV      184    /* legge una variabile [env] di /boot/kernel.cfg */
#define SYS_MKDIR        39    /* crea una directory */
#define SYS_RMDIR        40    /* cancella una directory vuota */
#define SYS_UNLINK       10    /* cancella un file */
#define SYS_VERSION     185    /* copia g_os_version (identità del sistema) */
#define SYS_UPTIME      186    /* millisecondi dall'avvio (vedi sys_uptime) */
#define SYS_MEMINFO     187    /* stato della memoria per fascia (vedi MemInfo) */
#define SYS_CPU_INFO    181    /* i processori trovati all'avvio (vedi SmpInfo in smp.h) */
#define SYS_GUARDIA      259   /* ebx = seconds to the reset, 0 = off (root) */
#define SYS_SYNC         260   /* every volume to the disk (vfs_sync) */
#define SYS_CPUFREQ      261   /* ebx = CPUFREQ_OP_*, see cpufreq.h (kernel 0.311) */
/* SYS_ATTIVITA (262, kernel 0.312, voce 78 b): when somebody last used the
 * machine. ebx = ATTIVITA_TOCCA: "a key, a click, a movement now" - the input
 * drivers (kbd.drv, the USB and serial mice) call it at every event; anyone
 * may, since the worst it can do is keep the screen on. ebx = ATTIVITA_DA:
 * milliseconds since the last touch (since boot if none), at most 0x7FFFFFFF.
 * /dev/dpms.drv reads it to switch the screen off and back on. */
#define SYS_ATTIVITA     262
#define ATTIVITA_TOCCA   0
#define ATTIVITA_DA      1
/* SYS_FORK (263, kernel 0.313, voce 33): a copy of the calling process,
 * copy-on-write. No arguments; the pid of the child to the parent, 0 to the
 * child, -errno. See sys_fork in syscall_impl.c. */
#define SYS_FORK         263
/* SYS_ALLARME (264, kernel 0.317): alarm and setitimer(ITIMER_REAL).
 * ebx = ms to the first SIGALRM (0 = off), ecx = interval ms (0 = once),
 * edx = uint32_t[2] or 0 for what was left and the old interval. */
#define SYS_ALLARME      264
/* SYS_CPU_AFFINITA (265, kernel 0.319, voce 92): where threads may run, and
 * processors reserved to a process. ebx = operation:
 *   AFF_LEGGI    ecx = pid (0 = me), edx = uint32_t*, esi = words: the set,
 *                returns the words a full set needs
 *   AFF_SCRIVI   same arguments: sets it (own processes, or root); -EINVAL
 *                if no usable processor would be left
 *   AFF_RISERVA  ecx = pid, edx = processor: only that process runs there,
 *                and its threads go there (root; never processor 0)
 *   AFF_LIBERA   edx = processor: back to everybody (root)
 *   AFF_RISERVE  edx = uint32_t*, esi = how many: the owner of each working
 *                processor (tgid, 0 = nobody); returns how many work
 *   AFF_QUI      returns the processor the caller runs on (sched_getcpu)
 * Processor numbers are the kernel's (0 = boot, see hwinfo). */
#define SYS_CPU_AFFINITA 265
#define AFF_LEGGI        0
#define AFF_SCRIVI       1
#define AFF_RISERVA      2
#define AFF_LIBERA       3
#define AFF_RISERVE      4
#define AFF_QUI          5
/* SYS_IRQ_FRONTI (266, kernel 0.323, voce 98): every edge of a line with the
 * instant it came, for drivers that measure TIME between edges (the
 * datasette on the parallel port, prototype boards). The stub notes the
 * finest clock before the kernel's lock, a ring keeps the instants, the
 * owner is notified once until it reads, and the line is NOT masked between
 * edges (see isr.c). Only for the SOLE owner of a line (irq_bind first).
 *   IRQF_SPEGNI   ecx = irq: back to normal notifications
 *   IRQF_ACCENDI  ecx = irq, edx = instants the ring holds (>= 2)
 *                 -EBUSY if somebody else owns the line too
 *   IRQF_LEGGI    ecx = irq, edx = uint64_t*, esi = max: the oldest instants,
 *                 returns how many; the next edge notifies again
 *   IRQF_STATO    ecx = irq, edx = IrqFrontiStato*: the clock for anybody,
 *                 the ring's numbers for its owner
 * The instants are in ticks of IrqFrontiStato.hz: the TSC, or the PIT's
 * 1193182 Hz on a processor without RDTSC. */
#define SYS_IRQ_FRONTI   266
#define IRQF_SPEGNI      0
#define IRQF_ACCENDI     1
#define IRQF_LEGGI       2
#define IRQF_STATO       3
/* SYS_IOPORT_DIRETTO (267, kernel 0.324, voce 98): the ports a driver has
 * with ioport_bind, open to `in` and `out` straight from ring 3 while it
 * runs (the TSS's I/O bitmap, see gdt.h), with no system call and no
 * kernel lock: for loops timed to the microsecond (the datasette, a wave on
 * the parallel port's pins). ebx = 1 on, 0 off. Every window, the ones
 * asked later too. Only for a driver (*.drv run by root) with at least one
 * window. A port outside the windows still ends in a protection fault. */
#define SYS_IOPORT_DIRETTO 267
typedef struct {
    uint32_t hz;            /* ticks of the clock per second */
    uint32_t cap;           /* instants the ring holds */
    uint32_t in_coda;       /* waiting to be read */
    uint32_t persi;         /* edges that found the ring full */
    uint32_t fronti;        /* edges since IRQF_ACCENDI */
    uint32_t tsc;           /* 1 = the clock is the TSC, which RDTSC reads in
                             * ring 3 too; 0 = the PIT (only through here) */
    uint32_t spuri;         /* edges that came as a "spurious" IRQ 7 or 15:
                             * the line went down before it was taken */
    uint32_t riservato;
    uint64_t adesso;        /* the clock now, to compare with the instants */
} IrqFrontiStato;
#define SYS_AHCI_PASSA   85    /* i dischi all'AHCI per questa sessione (solo root): vedi ata.c */
#define SYS_SMP_LAVORA   87    /* i processori parcheggiati cominciano a lavorare (solo root): smp.c */
#define SYS_KLOG         86    /* il registro dei messaggi del kernel: ebx = buf, ecx = byte,
                                * edx = 0 l'avvio, 1 gli ultimi. Rende i byte copiati. */
#define SYS_PROCINFO    188    /* elenca i processi e i loro stack (vedi ProcInfo) */
#define SYS_DISKINFO    189    /* disco fisico + tabella partizioni (vedi DiskInfo) */
#define SYS_BLKINFO     190    /* elenca i dispositivi a blocchi (vedi BlkInfo) */
#define SYS_MOUNT       191    /* monta un dispositivo su un punto */
#define SYS_UMOUNT      192    /* smonta un punto di montaggio */
#define SYS_MOUNTINFO   193    /* elenca i montaggi attivi (vedi MountInfo) */
#define SYS_BOOTINSTALL 194    /* installa MBR + settore di avvio (vedi bootinst.h) */
#define SYS_PARTWRITE   195    /* riscrive la tabella delle partizioni (vedi PartTabella) */
#define SYS_BLKREAD     196    /* legge settori da una partizione NON montata */
#define SYS_BLKWRITE    197    /* scrive settori in una partizione NON montata */

/* =============================================================================
 * SYS_FDPROVA — la prova passo passo del drive floppy
 *
 * ebx = FdPasso*, ecx = quanti ce ne stanno. Rende quanti passi ha registrato,
 * oppure -EPERM se non la chiede root, -EFAULT se il buffer non e' suo.
 * Con ebx == 0 la prova si fa lo stesso e non registra niente.
 *
 * ! IL KERNEL RENDE DATI, NON RIGHE DI TESTO. Le frasi le compone
 * /bin/fdprova, e non e' pignoleria: le stesse misure devono poter finire in
 * un file di log, a schermo in forma ridotta quando il file non si scrive, e
 * un giorno magari altrove. Un kernel che rende testo gia' impaginato
 * costringe chiunque a disfarlo.
 *
 * ! MA LA CRONACA RESTA A CARICO DEL KERNEL, e va detto perche' sembra una
 * contraddizione: mentre la prova gira, ogni passo si annuncia con kprintf
 * PRIMA di eseguire il movimento. Meta' della prova la fa l'orecchio di chi
 * sta davanti alla macchina, e «adesso la testina va a cilindro 40» letto
 * dopo, in un riassunto, non prova piu' niente. Il testo che esce durante la
 * prova serve all'uomo; questi dati servono al file.
 * ============================================================================= */
#define SYS_FDPROVA     198    /* ebx = FdPasso*, ecx = quanti; prova il floppy */

/* Che cosa e' stato provato in questo passo. */
#define FD_MSR          1   /* a = MSR letto                                  */
#define FD_RESET_IRQ    2   /* il reset ha prodotto l'IRQ6?                   */
#define FD_SENSE        3   /* a = unita', b = ST0                            */
#define FD_MOTORE_ON    4   /* il motore e' stato acceso                      */
#define FD_RECAL        5   /* a = ST0, b = PCN                               */
#define FD_SEEK         6   /* a = cilindro chiesto, b = cilindro riferito    */
#define FD_LETTURA      7   /* a = LBA, b = 1 se la firma 0x55AA c'era        */
#define FD_RIPETUTA     8   /* a = LBA, b = quante fallite su dieci           */
#define FD_MOTORE_OFF   9   /* il motore e' stato spento                      */
#define FD_RIACCESO    10   /* fermo e poi riletto: b = 1 se i dati tornano   */

/* =============================================================================
 * SYS_KBPROVA — la prova passo passo della tastiera
 *
 * ebx = FdPasso*, ecx = quanti. Stesso contratto di SYS_FDPROVA: il kernel
 * rende misure, le frasi le compone /bin/kbprova, e la cronaca a schermo la
 * scrive il kernel mentre la prova gira — perche' il passo 8 chiede
 * all'utente di premere dei tasti, e un invito letto DOPO non serve a niente.
 *
 * ! CHIEDE CHE NESSUNO ABBIA L'IRQ1. Legge il buffer dell'8042 a tappeto:
 * se /dev/kbd.drv e' caricato, i codici se li prende lui e la prova ne
 * vedrebbe la meta'. Con l'IRQ1 rivendicato la prova lo dice e si ferma.
 * ============================================================================= */
#define SYS_KBPROVA     199    /* ebx = FdPasso*, ecx = quanti; prova la tastiera */

#define KB_OCCUPATO     20   /* c'e' gia' un driver sull'IRQ1: non si prova   */
#define KB_STATO        21   /* a = registro di stato dell'8042               */
#define KB_SELFTEST     22   /* a = risposta a 0xAA (attesa 0x55)             */
#define KB_PORTA        23   /* a = risposta a 0xAB (attesa 0x00)             */
#define KB_CONFIG       24   /* a = byte di configurazione                    */
#define KB_RESET        25   /* a = ACK, b = autodiagnosi della tastiera      */
#define KB_SCANSIONE    26   /* a = risposta a 0xF4 (attesa 0xFA)             */
#define KB_PIC          27   /* a = maschera del PIC                          */
#define KB_TASTI        28   /* a = codici ricevuti, b = interrupt ricevuti   */
#define KB_SORGENTE     29   /* a = TTY_INPUT_*, b = PID del servizio 'kbd'   */

/* edx della SYS_KBPROVA: 0 = prova completa, 1 = solo lo stato.
 * ! LO STATO SI PUO' CHIEDERE CON kbd.drv CARICATO, la prova no: la prova
 * parla con l'8042 e due lettori si rubano i byte, lo stato guarda soltanto
 * delle variabili del kernel e la maschera del PIC. */
#define KBP_COMPLETA    0
#define KBP_STATO       1

/* ! DEVE RESTARE IDENTICA a FdPasso in lib/include/libc.h. La riempie il
 * kernel scrivendo nella memoria del processo: due definizioni che divergono
 * danno numeri letti dal campo sbagliato, cioe' una diagnostica che mente. */
typedef struct {
    unsigned int passo;     /* il numero stampato a schermo */
    unsigned int codice;    /* FD_* : che cosa e' stato provato */
    int          esito;     /* 0 = a posto, <0 = problema */
    unsigned int a, b;      /* due numeri, il significato lo da' `codice` */
} FdPasso;
#define SYS_TRUNCATE     92    /* cambia la dimensione di un file (vedi sys_truncate) */
#define SYS_REBOOT       88    /* spegne, riavvia o ferma il sistema */
#define SYS_DUP          41    /* un secondo descrittore sullo stesso file */
#define SYS_DUP2         63    /* come dup, ma su un numero scelto dal chiamante */
#define SYS_FCNTL        55    /* interroga/modifica un descrittore (vedi sys_fcntl) */
#define SYS_PIPE         42    /* due descrittori collegati (vedi kernel/ipc/pipe.c) */
#define SYS_RENAME       38    /* rinomina SENZA spostare i dati (vedi vfs_rename) */

/* Numero totale syscall supportate */
/* ! VA ALZATO A OGNI SYSCALL NUOVA, e dimenticarlo NON da' un errore: la
 * scrittura fuori dall'array corrompe cio' che gli sta dietro, e il guasto
 * si vede altrove. Il 13 agosto 2026 l'ha preso -Warray-bounds aggiungendo
 * SYS_MMIO_MAP=241 con la tabella ancora a 241 voci (0..240). */
/* ! DEVE COPRIRE LA SYSCALL PIU' ALTA + 1, E SBAGLIARLO NON DA' UN ERRORE DI
 * COMPILAZIONE. Aggiungendo SYS_VIDEO_INFO (246) senza toccare questo numero
 * succedevano DUE cose insieme: la syscall veniva rifiutata come inesistente,
 * e la riga che la registra scriveva un elemento OLTRE LA FINE dell'array —
 * cioe' sopra qualunque cosa il compilatore avesse messo dopo. Il sintomo era
 * «video_info non risponde», che non somiglia per niente a una scrittura fuori
 * limite. Chi aggiunge una syscall aggiorna anche questo. */
#define SYSCALL_COUNT   343     /* the highest is SYS_DORMI = 342 */

/* =============================================================================
 * Codici errno
 * ============================================================================= */
#define EOK         0
#define EPERM       1
#define ENOENT      2
#define EINTR       4
#define EIO         5
#define ENXIO       6       /* a FIFO opened for writing with O_NONBLOCK and no reader (0.388) */
#define EBADF       9
#define ENOMEM      12
#define EACCES      13
#define EFAULT      14
#define EBUSY       16
#define EEXIST      17
#define EINVAL      22
#define EMFILE      24
#define ENOSPC      28
#define EPIPE       32
#define ENOTSOCK    88      /* not a socket (0.358, unix pairs) */
#define EAFNOSUPPORT 97      /* SYS_PRESA: a family ip.drv does not speak (D42 step 3) */
#define EOPNOTSUPP  95
#define ETOOMANYREFS 109        /* SCM_RIGHTS past the limit (0.367, UNIX001) */
#define EADDRINUSE  98      /* unix sockets with a name (0.382) */
#define EISCONN     106
#define ENOTCONN    107
#define ECONNREFUSED 111
#define ENOSYS      38
#define ESRCH       3       /* processo destinatario non esiste */
#define ENOTDIR     20      /* atteso una directory, trovato altro */
#define ENOTEMPTY   39      /* directory non vuota (rmdir) */
#define EISDIR      21      /* atteso un file, trovata una directory */
#define EROFS       30      /* filesystem montato in sola lettura */
#define ENODEV      19      /* dispositivo assente */
#define EFBIG       27      /* file troppo grande per l'operazione */
#define EOVERFLOW   75      /* il risultato non sta nel tipo chiesto */
#define ESPIPE      29      /* qui: file frammentato, non mappabile a un intervallo */
#define ENOTTY      25      /* ioctl su un descrittore che non è un terminale */
#define ETIMEDOUT   110     /* attesa scaduta senza che l'evento arrivasse */
#define ECHILD      10      /* waitpid: nessun figlio corrispondente */
#define ENOMEDIUM   123     /* il lettore c'e', il disco dentro no */
#define EAGAIN      11      /* riprova: qui, nessun processo a cui bloccarsi */
#define ENFILE      23      /* limite di SISTEMA (non del processo) raggiunto */
#define E2BIG        7      /* troppi argomenti, o riga di comando troppo lunga */
#define ENODATA     61      /* no such attribute (xattr, 0.388) */
#define ERANGE      34      /* the buffer is too small, or a name too long */
/* Il file c'e' ma non e' un programma eseguibile: ELF malformato, di un'altra
 * architettura, o troncato. Distinguerlo da ENOENT e' cio' che permette a chi
 * cerca un comando nel PATH di fermarsi e dire la verita' invece di proseguire
 * e concludere «non trovato». Valore allineato a lib/include/libc.h:1371. */
#define ENOEXEC      8
/* Ci si aspetterebbe la propria risposta: vedi kernel/include/blkr3.h. Valore
 * allineato a lib/include/libc.h. */
#define EDEADLK     35
#define ENAMETOOLONG 36     /* a path past VFS_PATH_MAX, a link target too long (0.382) */
#define ELOOP       40      /* more than 40 symbolic links in one path, O_NOFOLLOW on a link (0.382) */
#define EXDEV       18      /* a hard link across two volumes (0.382) */
#define EMLINK      31      /* a file with too many hard links (0.382) */

/* Syscall IPC — comunicazione kernel-mediata tra task ring3 */
/* =============================================================================
 * SYS_IRQ_UNBIND (219) — restituire una linea rivendicata per sbaglio
 *
 * ebx = irq. Rende 0, -EINVAL se l'IRQ non esiste, -EPERM se la linea e'
 * di un altro processo.
 *
 * ! IL SUO UNICO CASO E' UNA SONDA, ed e' meglio dirlo qui che lasciarlo
 * capire: serve a chi rivendica delle linee PER SCOPRIRE su quale e'
 * cablata una scheda che non lo dichiara — una Sound Blaster anteriore
 * alla 16 — e deve poter restituire le altre tre. Il ragionamento per
 * esteso sta su irq_unbind_uno() in kernel/arch/x86/isr.c.
 *
 * ! NON E' UN «CHIUDI» DA CHIAMARE PER PULIZIA PRIMA DI USCIRE. Alla morte
 * del processo ci pensa gia' irq_unbind_process, che le rilascia tutte;
 * un driver vivo che restituisce la linea del proprio hardware sta solo
 * spegnendo il proprio hardware senza dirlo.
 * ============================================================================= */
#define SYS_IRQ_UNBIND   219   /* ebx = irq; restituisce una linea rivendicata */

#define SYS_IPC_SEND     220
#define SYS_IPC_RECV     221
#define SYS_IPC_REGISTER 222
#define SYS_IPC_LOOKUP   223

/* Syscall hardware kernel-mediato — driver ring3 */
#define SYS_IRQ_BIND      224   /* rivendica un IRQ hardware, notifiche via IPC */
#define SYS_IOPORT_BIND   225   /* richiede un range di porte I/O in whitelist */
#define SYS_IOPORT_IN     226   /* legge un byte da una porta nel proprio range */
#define SYS_IOPORT_OUT    227   /* scrive un byte su una porta nel proprio range */

/* Numero SEPARATO invece di un quarto argomento su SYS_IPC_RECV: quella
 * passa tre registri, e leggerne un quarto significherebbe interpretare
 * come scadenza il contenuto di ESI lasciato lì da chi ha usato il
 * wrapper a tre argomenti. Un numero nuovo non ha ambiguità. */
#define SYS_IPC_RECV_TMO  228   /* ipc_recv con scadenza (vedi ipc_recv_timeout) */

#define SYS_TIME           13   /* data e ora dall'orologio CMOS (vedi RtcTime) */

/* =============================================================================
 * SYS_TIME_SET (213) -- Rimette l'orologio CMOS
 *
 * ebx = const RtcTime*
 *
 * ! E' DI root, come mount: l'ora di sistema non e' un'impostazione
 * personale. Un utente qualunque che la spostasse cambierebbe la data di
 * ogni file scritto da chiunque altro, e con essa il giudizio di
 * `netupdate -check` su che cosa e' piu' recente.
 *
 * ! ED E' UN NUMERO NUOVO, non un secondo modo di SYS_TIME. Una syscall che
 * LEGGE o SCRIVE secondo il valore di un altro registro e' una syscall che
 * un giorno scrive perche' in ecx c'era rimasto un uno.
 *
 * Ritorna 0, -EFAULT se il puntatore non e' valido, -EPERM se chi chiama
 * non e' root, -EINVAL se la data non esiste (il 31 di febbraio), -ENODEV
 * se l'orologio non risponde.
 * ============================================================================= */
#define SYS_TIME_SET      213   /* ebx = const RtcTime* */

/* =============================================================================
 * SYS_FUSO (270), SYS_FUSO_SET (271) -- the time zone (kernel 0.340)
 *
 * The CMOS clock (SYS_TIME, SYS_TIME_SET) keeps LOCAL time; Unix seconds -
 * time(), file times - are UTC. The zone is the difference: minutes east of
 * UTC, plus the European summer time rule or none. Loaded at boot from
 * /boot/fuso.cfg (rtc_fuso_carica), changed by `date -fuso:`.
 *
 *   SYS_FUSO      ebx = int32_t[2] out: minutes, summer (1 = European rule)
 *   SYS_FUSO_SET  ebx = minutes (-840..840), ecx = summer 0/1; root only
 * ============================================================================= */
#define SYS_FUSO          270   /* ebx = int32_t[2] */
#define SYS_FUSO_SET      271   /* ebx = minutes east of UTC, ecx = 0/1 */

/* =============================================================================
 * SYS_IPC_RECV_SEG / _R (kernel 0.346, voce 37): ipc_recv with a timeout, as
 * SYS_IPC_RECV_TMO, that a caught signal also cuts short: -EINTR with the
 * mailbox still empty (a message already there is delivered first). Only for
 * the libc's waits on a socket (poll, epoll_wait), which then withdraw the
 * request from ip.drv (IP_MSG_RITIRA). _SEG is never restarted, as poll is
 * not; _SEG_R starts again after a handler with SA_RESTART (segnali_riavvia).
 * Same arguments as SYS_IPC_RECV_TMO.
 * ============================================================================= */
#define SYS_IPC_RECV_SEG   272
#define SYS_IPC_RECV_SEG_R 273

/* (0.351, voce 105) a shared object from the cache of kernel/loader/
 * condivise.c: ebx = fd open for reading, ecx = SoEsito * (base, inizio,
 * misura, entry), edx = its path, for the log only. 0 or -errno. */
#define SYS_SO_MAPPA       274

/* (0.356, voce 111) ipc_recv with WHO sent it: ebx = IpcChi * (sender_pid,
 * tipo, len, uid, gid: five uint32_t, 20 bytes), ecx = buf, edx = buf_len,
 * esi = timeout ms (0 = none). The uid and gid were stamped by the kernel when
 * the message was sent: a driver decides on them without asking anything
 * else, so no PID reused in between can stand in for the sender. */
#define SYS_IPC_RECV_CHI   275

/* (0.358, voce 115) socketpair(AF_UNIX, SOCK_STREAM): ebx = int32_t[2], ecx =
 * O_NONBLOCK | O_CLOEXEC (the same bits as SOCK_NONBLOCK and SOCK_CLOEXEC).
 * Two connected ends (FD_UNIX, sched.h): what one writes the other reads,
 * both ways. 0 or -errno (EMFILE, ENOMEM). The libc checks the domain and
 * the type: the kernel makes only this. */
#define SYS_SOCKETPAIR     276

/* (0.358, voce 115) send and recv on an end of a unix pair: ebx = fd, ecx =
 * UnixMsg *. The bytes as write/read, but UNIX_NONBLOCCA asks this call not to
 * wait even on a blocking descriptor (MSG_DONTWAIT: Gecko's IPC sends and
 * receives so). `fds`/`nfds` are the descriptors that travel with the bytes
 * (SCM_RIGHTS); `presi` says how many arrived. Returns the bytes, or -errno:
 * ENOTSOCK on a descriptor that is not FD_UNIX. The same layout on 32 and 64
 * bit: the pointers are 64-bit numbers. */
#define SYS_UNIX_MANDA     277
#define SYS_UNIX_RICEVI    278
#define UNIX_NONBLOCCA     0x1      /* MSG_DONTWAIT */
#define UNIX_CLOEXEC       0x2      /* MSG_CMSG_CLOEXEC: what arrives has it */
#define UNIX_GUARDA        0x4      /* MSG_PEEK (0.409): all of it stays there */
#define UNIX_TRONCATI      0x100    /* RICEVI: more arrived than fds had room
                                     * for, the rest closed (MSG_CTRUNC) */
#define UNIX_PRESE         0x200    /* RICEVI: among fds there are sockets of
                                     * ip.drv, for the libc to make (0.397) */
#define UNIX_FDS_MAX       253      /* SCM_MAX_FD of Linux */

/* (0.358, voce 115) a descriptor of memory, empty (FD_SHM, shmfd.h): ebx =
 * O_CLOEXEC or 0. The size comes with ftruncate, the memory with mmap(fd)
 * MAP_SHARED, in this process or in any that has received the descriptor.
 * fstat says st_size and STAT_ATTR_SHM in st_attr, which tells the libc that
 * mmap of it goes to the kernel (a file it maps by copying). Returns the fd,
 * or -errno. */
#define SYS_SHMFD_CREA     279
/* (0.359, voce 111 step 4b) WHO MAY WRITE TO MY MAILBOX: ebx = IPC_FILTRO_*.
 * The kernel refuses the others at ipc_send with -EPERM, whatever the type,
 * so no driver has to answer each protocol's refusal by itself:
 *   IPC_FILTRO_CONSOLE  root and the users logged in at a physical console
 *                       (keyboard, mouse, audio, screen: the user's choice of
 *                       23/11/2026, as logind does on Linux);
 *   IPC_FILTRO_MIO      root and my own uid (wserver: the desktop is of who
 *                       started it).
 * The mailbox owner sets it for itself, nobody else; exec puts it back to 0. */
#define SYS_IPC_FILTRO     280
#define IPC_FILTRO_APERTO  0
#define IPC_FILTRO_CONSOLE 1
#define IPC_FILTRO_MIO     2
/* (0.359) who sits at a console: ebx = 0 asks (ecx = console, returns its uid
 * or -1 if nobody logged in there), 1 sets the caller's console to uid ecx,
 * 2 empties it. Setting and emptying are root's: login does it after the
 * password, and empties it when the shell is gone. On a pty login does not
 * call it: a session from the network does not sit at the machine. */
#define SYS_CONSOLE_UTENTE 281
/* (0.367) fchown(fd, uid, gid) and fchmod(fd, mode): for now the ends of a
 * pty (login gives the terminal to the user); -EOPNOTSUPP on anything else. */
#define SYS_FCHOWN         282
#define SYS_FCHMOD         283
/* (0.372, voce 131) statfs: ebx = path (NULL: use ecx = fd), edx = VfsSpazio*
 * (kernel/include/vfs.h). The room of the volume, for statvfs/fstatvfs.
 * (0.373) esi = VFS_SPAZIO_TIPO: the struct with its last field, tipo
 * (f_type); anything else gets it without, as 0.372 did.
 * (0.395, D57) esi = VFS_SPAZIO_LINUX: edx is Linux's struct statfs (64
 * bit) or struct statfs64 (32 bit) instead. */
#define SYS_STATFS         284
/* (0.373) the dates of a file: ebx = path (NULL: use ecx = fd), edx =
 * VfsTempi* (kernel/include/vfs.h). utimensat, futimens, utimes, utime. */
#define SYS_TEMPI          285
/* (0.373) ppoll: SYS_POLL's three arguments, esi = the signal mask for the
 * wait (uint32_t*), set and put back as sigsuspend does; NULL = poll. */
#define SYS_PPOLL          286
/* (0.373) SYS_ATTESA_DORMI and _SVEGLIA between processes: the word must be
 * on a page shared between processes (a named zone, MAP_SHARED, or one a
 * fork shares); the key is its physical address. Else -EINVAL. sem_open,
 * sem_init with pshared. */
#define SYS_ATTESA_DORMI_COMUNE   287   /* ebx = indirizzo, ecx = valore, edx = ms */
#define SYS_ATTESA_SVEGLIA_COMUNE 288   /* ebx = indirizzo, ecx = quanti (0 = tutti) */
/* (0.373) inotify, see kernel/include/inotify.h. CREA: ebx = IN_NONBLOCK
 * (O_NONBLOCK) | IN_CLOEXEC (O_CLOEXEC) -> the descriptor. GUARDA: ebx =
 * fd, ecx = path, edx = mask -> the wd (ENOENT, ENOTDIR with IN_ONLYDIR,
 * EACCES without read permission). TOGLI: ebx = fd, ecx = wd. read() gives
 * struct inotify_event, FIONREAD the bytes waiting, poll POLLIN. */
#define SYS_INOTIFY_CREA   289
#define SYS_INOTIFY_GUARDA 290
#define SYS_INOTIFY_TOGLI  291
/* (0.377, voce 143 D8) THE PRIORITY OF A PROCESS, as POSIX's nice:
 * ebx = pid (0 = the caller), ecx = the new nice (-20 .. 19), or
 * PRIORITA_SOLO_LEGGI to only read. Returns the nice in force + 20 (0 .. 40;
 * an error is negative). nice < 0 is PRIO_HIGH, 0 NORMAL, 1..10 LOW, 11..19
 * IDLE; reading, HIGH says -10, LOW 10, IDLE 19, RT -20. Every thread of the
 * process. Lowering the nice (more priority) and a driver: root only; a
 * user only his own processes. */
#define SYS_PRIORITA       292
#define PRIORITA_SOLO_LEGGI 0x7FFFFFFF
/* (0.378, voce 150) THE BOOT LOGO: ebx = LOGO_STATO -> bit 0 logo = 1 in
 * kernel.cfg (the graphical login is wanted), bit 1 the logo is on the
 * screen, bit 2 the screen is in graphics; LOGO_AVANZA, ecx = per thousand
 * -> the bar moves forward (never back); LOGO_FINE -> the logo goes and the
 * text of the visible console is drawn. AVANZA and FINE: root only (login,
 * the shell of avvio.sh, kbd.drv at Esc). */
#define SYS_LOGO           293
#define LOGO_STATO         0
#define LOGO_AVANZA        1
#define LOGO_FINE          2
/* (0.382) UNIX SOCKETS WITH A NAME (kernel/include/unixnome.h): ebx = what,
 *   UNIXP_CREA      ecx = O_NONBLOCK|O_CLOEXEC -> a new FD_UNIX_PRESA
 *   UNIXP_LEGA      ecx = fd, edx = name, esi = its length (sun_path, no
 *                   terminator needed; a leading 0 = abstract) -> bind
 *   UNIXP_ASCOLTA   ecx = fd, edx = backlog -> listen
 *   UNIXP_ACCETTA   ecx = fd, edx = O_NONBLOCK|O_CLOEXEC for the new one
 *                   -> the new FD_UNIX end (accept4)
 *   UNIXP_CONNETTI  ecx = fd, edx = name, esi = length -> the descriptor
 *                   becomes an FD_UNIX end connected to the listener
 *   UNIXP_NOME      ecx = fd, edx = buffer, esi = room -> bytes of the name
 *                   given to bind (getsockname; 0 = unnamed)
 *   UNIXP_SPEGNI    ecx = fd (FD_UNIX), edx = SHUT_RD 0 / WR 1 / RDWR 2
 *   UNIXP_ASCOLTA_E ecx = fd -> 1 if it is a listening socket (SO_ACCEPTCONN)
 *   UNIXP_PARI      ecx = fd -> 0 if connected (getpeername: unnamed peer)
 * -ENOTSOCK on a descriptor that is not one of these: the libc then tries
 * its own sockets (ip.drv). */
#define SYS_UNIX_PRESA     294
/* SYS_TRACCIA (0.382, voce 144: why LibreOffice "could not load" a file):
 * ebx = 0 off, 1 = every syscall of this process that fails, 2 = every one,
 * written on the serial line only ("TRACCIA pid nome num(a1,a2,a3) -> r",
 * with the path for the calls that take one). Children (fork, spawn) and
 * threads made after inherit it; exec keeps it. Anyone, for himself.
 * Returns the previous level. /bin/traccia uses it. */
#define SYS_TRACCIA        295
/* SYS_COLLEGAMENTO (0.382, voce 144, the user's choice: real links): ebx = op
 *   COLL_READLINK  ecx = path, edx = buf, esi = size -> length (no NUL)
 *   COLL_SYMLINK   ecx = target (any text), edx = path of the new link
 *   COLL_LINK      ecx = existing file, edx = new name (same volume)
 *   COLL_LSTAT     ecx = path, edx = Stat* - the link itself
 * Every other call that takes a path follows the links in it; O_NOFOLLOW
 * (0x20000) on open answers ELOOP on a link. Links live on ext2/ext4 only:
 * symlink and link elsewhere are EPERM. */
#define SYS_COLLEGAMENTO   296
/* SYS_EVENTFD (0.386, voce 160): ebx = initial count, ecx = flags
 * (EFD_SEMAPHORE 1, O_NONBLOCK, O_CLOEXEC). Returns an FD_EVENTFD
 * descriptor: kernel/include/eventfd.h. */
#define SYS_EVENTFD        297
/* SYS_MSYNC (0.388, D20a): ebx = address, ecx = length, edx = flags. The
 * dirty pages of the MAP_SHARED writable mappings in the range go back to
 * their files (mm/filemap.c); 0, or -EIO. A range with no such mapping is
 * 0: the libc's own copies (older kernels) it writes back itself. */
#define SYS_MSYNC          298
/* SYS_TEMPO_CPU (0.388, D29): ebx = pid of a thread (0 = the caller),
 * ecx = 0 that thread / 1 its whole process, edx = uint32_t[2] for the
 * processor time, seconds and nanoseconds (the ticks it ran, 10 ms each:
 * divided here, a driver's libc has no 64-bit division). 0, or -ESRCH.
 * clock_gettime's CLOCK_PROCESS/THREAD_CPUTIME_ID and the clocks of
 * clock_getcpuclockid and pthread_getcpuclockid read it. */
#define SYS_TEMPO_CPU      299
/* SYS_SCARTA (0.388, D29): madvise MADV_DONTNEED / MADV_FREE. ebx = address
 * (page aligned), ecx = length. The pages give their frames back
 * (paging_scarta): private anonymous ones read zeros at the next touch, the
 * program's file and file zones come back from the file. 0 or -EINVAL. */
#define SYS_SCARTA         300
/* SYS_RESIDENTI (0.388, D29): mincore. ebx = address (page aligned), ecx =
 * length, edx = one byte per page: 1 in RAM, 0 not (a promise, on the swap,
 * still in its file). -ENOMEM if a page is not mapped at all, -EINVAL if
 * the address is not aligned. HotSpot's NMT asks it. */
#define SYS_RESIDENTI      301
/* SYS_MKNOD (0.388, D29): ebx = path, ecx = type | permissions (the
 * kernel takes the umask away, SYS_UMASK). S_IFIFO: a named pipe, opened as one (pipe.c);
 * S_IFSOCK: a socket's name; S_IFREG or 0: an empty file. EX-OS has no
 * device nodes (devices are names, not inodes): S_IFCHR, S_IFBLK -EPERM.
 * FIFO and socket on ext2/ext4 only, -EPERM elsewhere, as vfs_mknod. */
#define SYS_MKNOD          302
/* SYS_XATTR (0.388, D29): ebx = an XattrChiesta (syscall_impl.c: op 0 get,
 * 1 set, 2 list, 3 remove; fd or path, follow the last link or not, flags,
 * name, buffer, size) - the twelve calls of <sys/xattr.h>. Values up to
 * 64 KB; ext2/3/4 only, -EOPNOTSUPP elsewhere; rules in vfs_xattr. */
#define SYS_XATTR          303
typedef struct {
    uint32_t op;                /* 0 get, 1 set, 2 list, 3 remove */
    int32_t  fd;                /* -1: by path */
    uint32_t segui;             /* 0: the l* calls, the link itself */
    uint32_t flags;             /* XATTR_CREATE 1, XATTR_REPLACE 2 */
    uint64_t percorso, nome, buf, dim;
} XattrChiesta;
/* SYS_UMASK (0.388): ebx = the new mask (0777 kept), returns the old one -
 * the program's, on its group leader. SYS_OPEN's edx and SYS_MKDIR's ecx
 * carry the mode tagged with EXOS_MODO_DATO: without the tag (a libc before 0.388
 * passed 0, or nothing) the mode is 0666 for a file and 0777 for a folder,
 * and the umask is taken away from either. */
#define SYS_UMASK          304
#define EXOS_MODO_DATO     0xE0D00000u  /* in the high 16 bits: an old mkdir left */
#define EXOS_MODO_TAG      0xFFFF0000u  /* a stack address there (0xBFFF....) */
/* SYS_SEG_CODA (0.388, D29): kill and sigqueue with their siginfo. ebx =
 * pid (a thread's or a process's), ecx = signal (0 = only check), edx =
 * SegCoda *. codice: SI_USER (kill), SI_QUEUE (sigqueue), SI_TKILL; other
 * codes -EINVAL. The receiver's siginfo gets si_pid, si_uid, si_value. */
#define SYS_SEG_CODA       305
/* SYS_SEG_ATTENDI_INFO (0.388): sigwaitinfo. ebx = uint32_t set, ecx = ms
 * (0xFFFFFFFF = for ever), edx = SegInfo * or 0. Returns the signal. */
#define SYS_SEG_ATTENDI_INFO 306
/* SYS_TIMER (0.388): the POSIX timers, on the group leader. ebx = TIMER_*,
 * ecx = the timer id, edx = TimerChiesta *. Times are relative: the libc
 * turns TIMER_ABSTIME into a distance on the timer's own clock. */
#define SYS_TIMER          307
#define TIMER_CREA         0
#define TIMER_IMPOSTA      1
#define TIMER_LEGGI        2
#define TIMER_SUPERI       3        /* timer_getoverrun */
#define TIMER_CANCELLA     4
/* SYS_ATTENDI_UNIX (0.388, D44): SYS_WAITPID's arguments, the status as
 * Unix encodes it (code << 8, or the signal number). */
#define SYS_ATTENDI_UNIX   308
/* SYS_SECCOMP (D42): seccomp(op, flags, args) as Linux's, plus prctl's
 * no_new_privs and PR_GET_SECCOMP as ops 100-102. kernel/syscall/seccomp.c */
#define SYS_SECCOMP        309
/* SYS_PRESA (D42 step 3, D45's second half): ebx = domain, ecx = type, edx =
 * protocol - Linux's socket() as a seccomp filter sees it, made by the libc
 * before it creates an inet or netlink socket (those are messages to ip.drv,
 * which no filter could judge). It creates nothing: 0, or the filter's
 * answer. Passed, the process may talk that family to ip.drv (sc_rete); a
 * filtered process that never passed gets EPERM from ip.drv's door. */
#define SYS_PRESA          311
#define PRESA_RETE_INET    0x1      /* AF_INET, AF_INET6 passed */
#define PRESA_RETE_NETLINK 0x2      /* AF_NETLINK passed */
/* SYS_IOPERM (310, 0.389, voce 173): Linux's ioperm(from, num, on) for root
 * (CAP_SYS_RAWIO): ebx = from, ecx = num, edx = 1 open / 0 close. The ports
 * go into the TSS's I/O bitmap while the thread runs, claimed from nobody
 * (a driver's card stays its own); iopl(3) is (0, 65536, 1), as Linux
 * emulates it since 5.5 - ports only, no CLI/STI. Kept across exec, copied
 * to fork's child and new threads. EPERM for others, EINVAL past 65536. */
#define SYS_IOPERM         310
int32_t sys_ioperm(InterruptFrame *frame);
#define TIMER_ATTENDI      5        /* SIGEV_ATTESA: sleep until it fires; returns how many times */
#define SIGEV_ATTESA_    0x100      /* the libc's SIGEV_THREAD: no signal, a thread in TIMER_ATTENDI */
#define SI_USER_     0
#define SI_QUEUE_    (-1)
#define SI_TIMER_    (-2)
#define SI_TKILL_    (-6)
#define SI_KERNEL_   0x80
#define CLD_EXITED_  1
#define CLD_KILLED_  2
#define SIGEV_SIGNAL_    0
#define SIGEV_NONE_      1
#define SIGEV_THREAD_ID_ 4
/* ! lib/libc.c has copies (the same names): keep identical */
typedef struct {
    int32_t  codice;
    uint32_t vuoto;
    uint64_t valore;        /* sigval: sival_int or sival_ptr */
} SegCoda;
typedef struct {
    int32_t  orologio;      /* CREA: CLOCK_* or a CPU clock id (Linux's encoding); LEGGI: out */
    int32_t  notifica;      /* CREA: SIGEV_SIGNAL, SIGEV_NONE, SIGEV_THREAD_ID */
    int32_t  sig;
    uint32_t tid;           /* SIGEV_THREAD_ID: the thread */
    uint64_t valore;        /* sigev_value */
    int32_t  id;            /* CREA: the new timer */
    int32_t  superi;        /* SUPERI: timer_getoverrun; CREA: 1 = the value is the id */
    int64_t  val_s, val_ns; /* IMPOSTA in, LEGGI out: it_value (0 0 = disarm) */
    int64_t  int_s, int_ns; /*   it_interval */
    int64_t  vec_val_s, vec_val_ns, vec_int_s, vec_int_ns;   /* IMPOSTA: before */
} TimerChiesta;
#define COLL_READLINK   0
#define COLL_SYMLINK    1
#define COLL_LINK       2
#define COLL_LSTAT      3
#define UNIXP_CREA         0
#define UNIXP_LEGA         1
#define UNIXP_ASCOLTA      2
#define UNIXP_ACCETTA      3
#define UNIXP_CONNETTI     4
#define UNIXP_NOME         5
#define UNIXP_SPEGNI       6
#define UNIXP_ASCOLTA_E    7
#define UNIXP_PARI         8   /* ecx = fd -> 0 connected (the peer is unnamed), -ENOTCONN */
#define CONSOLE_NESSUNO    0xFFFFFFFFu
#define STAT_ATTR_SHM      0x80
typedef struct {
    uint64_t buf;
    uint32_t lung;
    uint32_t flags;                 /* UNIX_* */
    uint64_t fds;                   /* int32_t[nfds] */
    uint32_t nfds;
    uint32_t presi;                 /* RICEVI: how many were written to fds */
} UnixMsg;

/* =============================================================================
 * Console virtuali (vedi kernel/arch/x86/vga.c)
 *
 * SYS_CONSOLE_WRITE esiste per UN solo cliente: il driver tastiera, che
 * deve fare l'eco dei tasti sulla console di chi sta digitando e non
 * sulla propria. Ogni altro programma scrive con write(1, ...) e
 * finisce sulla console che gli assegna il kernel, senza poter toccare
 * quelle altrui.
 * ============================================================================= */
#define SYS_CONSOLE_SWITCH 229  /* porta in primo piano la console ebx */
#define SYS_CONSOLE_WRITE  230  /* scrive su una console specifica */
#define SYS_CONSOLE_INFO   231  /* quante sono, qual e' la mia, qual e' visibile */
#define SYS_CONSOLE_SETFG  232  /* dichiara il processo in primo piano (job control) */
/* The text of the GRAPHICS console, for the log window of the desktop
 * (@EXWIN-LOG). ebx = buffer, ecx = its size. Only the console of the
 * graphics, and only to the same user as the process that holds it (or
 * root): another user's desktop log is not theirs to read. A free number,
 * the block 214-218 was never used. */
#define SYS_CONSOLE_TESTO  214
/* The LOG RING of the graphics console (@EXWIN-LOG, 27 September 2026):
 * what SYS_CONSOLE_TESTO gives, but the last 32 KB instead of one screen,
 * every line with the time and the pid of who wrote it. ebx = buffer,
 * ecx = size; same rules. See vga_console_registro. */
#define SYS_CONSOLE_REGISTRO 215
/* Who Ctrl+C stops on text console ebx (@TASTI-SISTEMA, 28 September 2026):
 * the pid the shell declared with SYS_PTY_CTL(PTY_CTL_FG) on its console
 * stdin, 0 if nobody (the shell is at its prompt) or if that process is
 * gone. Only root asks: it is the keyboard driver's question. See
 * sched_console_ctrlc in sched.h. */
#define SYS_CONSOLE_CTRLC  216
/* kbd.drv tells the kernel how many bytes a read on text console ebx would
 * find now (ecx), for poll() (kernel 0.279). Root only. */
#define SYS_CONSOLE_PRONTO 170
/* Chi rivendica la console della GRAFICA, e chi chiede quale sia.
 * ebx: 0 = chiedi (rende il numero, -1 se nessuna), 1 = prendi (la mia),
 *      2 = lascia; (0.392, voce 184) 3 = pausa per un cambio di modo (solo
 *      chi la tiene: il suo framebuffer esce dal suo spazio, SYS_VIDEO_CAMBIA
 *      diventa permessa), 4 = riprendi, 5 = il pid di chi la tiene (0 =
 *      nessuno). Vedi sys_console_grafica.
 *
 * ! IL NUMERO NON STA ACCANTO AGLI ALTRI SYS_CONSOLE_*, e non e' una svista:
 * il 233 — che sarebbe stato il prossimo — E' GIA' DI SYS_IOPORT_IN16, tre
 * schermate piu' giu'. Prenderlo ha sovrascritto quella voce nella tabella, e
 * il sintomo non somigliava alla causa: il driver della scheda di rete leggeva
 * la propria firma con in16 e si vedeva tornare «00 00» invece di «57 57»,
 * quindi dichiarava che a quell'indirizzo non c'era nessuna NE2000. Mezzo
 * pomeriggio a cercare un difetto nella rete per una riga scritta qui.
 *
 * ! CHI AGGIUNGE UNA CHIAMATA CONTI I DOPPIONI PRIMA:
 *     grep -oE '#define SYS_[A-Z_0-9]+ +[0-9]+' kernel/include/syscall.h \
 *       | awk '{print $3}' | sort -n | uniq -d
 * Non deve stampare niente. I numeri qui dentro non sono in ordine e non sono
 * contigui: guardare «l'ultimo del gruppo» non basta. */
#define SYS_CONSOLE_GRAFICA 255

/* =============================================================================
 * SYS_FD_RISERVA (256) / SYS_FD_LIMITE (257) - descriptors without a fixed
 * ceiling (kernel 0.281, 27 October 2026)
 *
 * SYS_FD_RISERVA: ebx = kind (FD_SERV_*), ecx = the lowest number wanted
 * (0 = any). Takes the lowest free descriptor number from there up, as a
 * FD_SERVIZIO: the libc's sockets, epoll sets and shm zones get their
 * numbers here, among the files and pipes. close() gives it back. Returns
 * the number, -EMFILE past the program's limit, -EINVAL for a kind it does
 * not know.
 *
 * SYS_FD_LIMITE: ebx = 0 read / 1 set, ecx = FdLimite*. RLIMIT_NOFILE of
 * the program (all its threads): `cur` no descriptor at or above it is
 * given, `max` how far cur may go; a program may lower both and raise cur
 * up to max; only root raises max (up to fdmax of kernel.cfg, see cfg.h).
 * ============================================================================= */
#define SYS_FD_RISERVA      256
#define SYS_FD_LIMITE       257

/* =============================================================================
 * SYS_FSYNC (258) - a file's data on the disk (kernel 0.284)
 *
 * ebx = fd. For a file: the volume it lives on writes out what it keeps
 * (FAT's cache, ext2's reserved blocks and journal) and the disk gets FLUSH
 * CACHE, so what was written survives a power cut. Returns 0, -EBADF for a
 * descriptor not open, -EINVAL for one that is not a file (pipe, pty,
 * socket: POSIX and Linux say the same), -EIO if the disk refuses.
 * ! The whole volume is flushed, not only the file: the disk's cache has no
 * notion of files. More work than asked, never less.
 * ============================================================================= */
#define SYS_FSYNC           258

#define FD_SERV_PRESA       1   /* a socket of ip.drv */
#define FD_SERV_EPOLL       2   /* an epoll set (ip.drv) */
#define FD_SERV_SHM         3   /* a shared memory zone from shm_open */

typedef struct {
    uint32_t cur;
    uint32_t max;
} FdLimite;

/* ebx = 2 read / 3 set (0.409, listabug K9): RLIMIT_FSIZE, in bytes */
typedef struct {
    uint64_t cur, max;
} FsizeLimite;
#define FSIZE_INFINITO  (~(uint64_t)0)

/* =============================================================================
 * Accessi I/O a 16 e 32 bit — servono al bus PCI, non sono un lusso
 *
 * ! IL BYTE NON BASTA, E NON E' UNA QUESTIONE DI COMODITA'.
 *
 * Il meccanismo di configurazione PCI #1 usa due registri: CONFIG_ADDRESS
 * (0xCF8) e CONFIG_DATA (0xCFC). La specifica PCI dice che CONFIG_ADDRESS
 * va scritto con UN accesso a 32 bit: un accesso a byte o a word verso
 * 0xCF8..0xCFB NON viene interpretato dal ponte come ciclo di
 * configurazione, viene passato al bus come normale I/O. Scrivere
 * l'indirizzo in quattro byte separati quindi non "funziona piu' piano":
 * non funziona, e su molti chipset 0xCF9 e' il registro di reset — quattro
 * outb in fila hanno buone probabilita' di riavviare la macchina invece di
 * leggere un dispositivo.
 *
 * Servono anche i 16 bit: la porta dati di una NE2000 si legge a word, e
 * leggerla a byte dimezza il throughput e sfasa il puntatore interno.
 *
 * PERCHE' QUATTRO NUMERI E NON UN ARGOMENTO "AMPIEZZA". Stesso motivo di
 * SYS_IPC_RECV_TMO: SYS_IOPORT_IN oggi legge solo EBX, e chi la chiama
 * lascia in ECX quel che c'era prima. Aggiungere li' l'ampiezza vorrebbe
 * dire che un binario gia' installato, il giorno che gira su un kernel
 * nuovo, esegue una lettura a 32 bit dove ne voleva una a 8. Un numero
 * nuovo non ha ambiguita'.
 *
 * ! IN32 RESTITUISCE IL VALORE FUORI BANDA, LE ALTRE NO. Una lettura di
 * configurazione PCI che vale 0xFFFFFFFF ("nessun dispositivo") e' un
 * risultato legittimo e frequente; come int32_t e' -1, cioe'
 * indistinguibile da un errore. Percio' SYS_IOPORT_IN32 scrive il valore
 * in un puntatore utente e ritorna 0/-errno. IN16 non ha il problema
 * (0..65535 sta tutto nei positivi) e ritorna il valore direttamente.
 * ============================================================================= */
#define SYS_IOPORT_IN16   233   /* legge una word da una porta nel proprio range */
#define SYS_IOPORT_OUT16  234   /* scrive una word su una porta nel proprio range */
#define SYS_IOPORT_IN32   235   /* legge una dword; il valore esce da un puntatore */
#define SYS_IOPORT_OUT32  236   /* scrive una dword su una porta nel proprio range */

/* =============================================================================
 * SYS_IRQ_DONE — «ho servito l'interrupt, riapri la linea»
 *
 * Obbligatoria per ogni driver ring3 che ha chiamato SYS_IRQ_BIND: il
 * dispatcher maschera l'IRQ nel PIC PRIMA di consegnare la notifica, e
 * senza questa chiamata la linea resta chiusa per sempre.
 *
 * Il perché per esteso sta in kernel/arch/x86/isr.c. In breve: un driver
 * ring3 non gira dentro l'interrupt, e su un IRQ a livello — tutti quelli
 * PCI — la scheda tiene la linea alta finché non le si azzera il registro
 * di stato. Senza mascheramento l'interrupt riparte subito dopo l'iret e
 * il processo driver non riceve mai la CPU per andare ad azzerarlo: la
 * tempesta non finisce da sola.
 * ============================================================================= */
#define SYS_IRQ_DONE      237   /* ebx = irq; riapre la linea mascherata */

/* =============================================================================
 * SYS_DMA_ALLOC — memoria che una scheda puo' leggere e scrivere da sola
 *
 * ebx = puntatore a DmaZona: in `byte` quanti ne servono, in uscita
 * `virt` (l'indirizzo con cui la vede il processo) e `fisico` (quello da
 * scrivere nei registri della scheda).
 *
 * -----------------------------------------------------------------------------
 * ! PERCHE' NON BASTA malloc()
 *
 * Un bus master come il PCnet non passa dalla MMU: legge e scrive la RAM
 * agli indirizzi FISICI che gli si sono dati. Un blocco di malloc ha un
 * indirizzo virtuale, e le sue pagine possono stare ovunque e sparse. Dare
 * alla scheda l'indirizzo virtuale significa farle scrivere in un punto a
 * caso della memoria fisica — e il punto a caso, su una macchina piccola,
 * e' spesso il kernel.
 *
 * Servono due cose che malloc non da':
 *   - CONTIGUITA' fisica, perche' un anello di descrittori la scheda lo
 *     percorre sommando, non seguendo tabelle di pagine;
 *   - l'indirizzo FISICO, che il processo da solo non ha modo di sapere.
 *
 * ! SOLO A UN ESEGUIBILE CHE SI CHIAMA *.drv — il flag `is_driver` del PCB,
 * lo stesso varco di ioport_bind e mmio_map (vedi kernel/include/sched.h).
 * Memoria fisicamente contigua e non liberabile e' la risorsa piu' scarsa
 * che ci sia: darla a chiunque la chieda significa che il primo programma
 * distratto la finisce.
 *
 * ! FINO AL 13 AGOSTO 2026 IL CRITERIO ERA «hai gia' una finestra di porte
 * I/O», ed era circolare: le porte le dava ioport_bind, che non controllava
 * niente. Due chiamate e un programma qualunque si prendeva la memoria che
 * non si puo' liberare.
 *
 * ! NON SI PUO' LIBERARE, e la si riprende solo quando il processo muore.
 * Un driver la chiede una volta all'avvio e la tiene per sempre; una
 * dma_free servirebbe a un caso che non esiste, e costerebbe il problema
 * vero — sapere se la scheda ha smesso davvero di scriverci dentro.
 * ============================================================================= */
#define SYS_DMA_ALLOC     239   /* ebx = DmaZona*; memoria per un bus master */
/* in DmaZona.byte: below 16 MB, for the ISA DMA controller (kernel 0.388) */
#define DMA_ISA           0x80000000u

/* =============================================================================
 * SYS_RANDOM — byte imprevedibili
 *
 * ebx = buffer, ecx = quanti byte. Ritorna quanti ne ha scritti, oppure
 * -EAGAIN se il sistema non ne ha ancora raccolti abbastanza.
 *
 * ! NON RIEMPIE MAI CON QUELLO CHE HA. E' la proprieta' che rende questa
 * syscall utilizzabile per una chiave: un generatore che risponde comunque
 * non da' modo a chi chiama di accorgersi che i byte sono deboli, perche'
 * ci sono e sembrano buoni. Qui, se non ce n'e' abbastanza, si torna
 * -EAGAIN e la decisione la prende il programma.
 *
 * ! E NON E' UN GENERATORE. Il kernel raccoglie entropia e la consegna;
 * l'espansione crittografica la fa chi ha un DRBG vero. Il perche' per
 * esteso sta in kernel/arch/x86/entropia.c.
 * ============================================================================= */
#define SYS_RANDOM        240   /* ebx = buf, ecx = len */

/* =============================================================================
 * SYS_MMIO_MAP — i registri di un dispositivo, dentro un processo
 *
 * ebx = puntatore a MmioZona: in `fisico` e `byte` la finestra che il
 * dispositivo decodifica (viene da un BAR PCI), in uscita `virt`, cioe'
 * l'indirizzo con cui il processo la vede.
 *
 * -----------------------------------------------------------------------------
 * ! PERCHE' SERVE, VISTO CHE C'E' GIA' ioport_bind
 *
 * NE2000 e PCnet hanno i registri nello spazio I/O, e un driver in ring 3 li
 * raggiunge con in/out. Da vent'anni non e' piu' cosi': i registri stanno in
 * MEMORIA, e senza un modo di mapparla un driver in spazio utente non puo'
 * toccarli. Non e' un caso di scuola — e' successo il 13 agosto 2026 con
 * l'Intel e1000, la scheda predefinita di QEMU: driver scritto, completo, e
 * fermo perche' i suoi registri stanno dietro un BAR di memoria.
 *
 * Questa syscall e' quindi cio' che separa EX-OS da OGNI dispositivo
 * moderno, e insieme il primo gradino del server grafico (DIREZIONE.md).
 *
 * -----------------------------------------------------------------------------
 * ! LE PAGINE SONO NON CACHEABILI, E NON E' UN'OTTIMIZZAZIONE AL CONTRARIO
 *
 * Un registro non e' memoria: leggerlo ha effetti, e il suo valore cambia
 * senza che nessuno scriva. Se le pagine restassero cacheabili, le scritture
 * ai registri resterebbero nella cache e le letture renderebbero valori
 * vecchi. Il driver sembrerebbe funzionare e la scheda non riceverebbe mai i
 * comandi — un guasto che somiglia a un valore, non a un errore.
 *
 * Percio' PG_CACHE_DIS e PG_WRITE_THRU, sempre, senza opzione per toglierli.
 *
 * -----------------------------------------------------------------------------
 * ! NON SI PUO' MAPPARE LA RAM, E QUI STA TUTTA LA SICUREZZA
 *
 * Una syscall che mappa un indirizzo fisico QUALUNQUE dentro un processo non
 * e' un servizio: e' un buco attraverso cui chiunque legge e scrive il
 * kernel. Il controllo su chi chiama (`e' un driver?`) non basta — un driver
 * non deve poter leggere il kernel piu' di chiunque altro.
 *
 * La regola e' che la finestra deve stare INTERAMENTE SOPRA LA RAM. Il PMM
 * conosce l'indirizzo piu' alto della memoria usabile, perche' lo ricava
 * dalla mappa E820 all'avvio; le finestre dei dispositivi su un PC stanno
 * sempre molto piu' in alto (la e1000 di QEMU risponde a 0xfebc0000 con 64
 * MB di RAM, cioe' oltre 4 gigabyte piu' su del limite).
 *
 * Non e' una difesa rigorosa contro un driver ostile — quello ha gia' le
 * porte I/O e il bus mastering — ma toglie di mezzo l'errore vero: un
 * indirizzo sbagliato di qualche cifra che invece di non funzionare mappa il
 * kernel dentro un processo utente.
 *
 * -----------------------------------------------------------------------------
 * ! CHI PUO' CHIAMARLA: SOLO UN ESEGUIBILE CHE SI CHIAMA *.drv
 *
 * Il flag `is_driver` del PCB, che mette il caricatore e nessuna syscall
 * concede. Rifiuta con EPERM chiunque altro. Il criterio, il perche' di
 * questo e non di un altro, e cosa NON garantisce: kernel/include/sched.h e
 * percorso_di_driver() in kernel/loader/elf.c.
 *
 * ! FINO AL 13 AGOSTO 2026 IL CRITERIO ERA «hai gia' delle porte I/O?», e
 * non teneva da nessuno dei due lati. Non teneva chiuso, perche' ioport_bind
 * le dava a chiunque le chiedesse; e non teneva aperto, perche' un
 * framebuffer porte I/O non ne ha nessuna — il primo utente vero di questa
 * syscall dopo l'e1000 sarebbe stato respinto.
 *
 * ! NON SI SMAPPA, come per SYS_DMA_ALLOC: la finestra torna al sistema
 * quando il processo muore. Una mmio_unmap servirebbe a un caso che non
 * esiste — un driver la chiede all'avvio e la tiene — e costerebbe il
 * problema vero, cioe' sapere se la scheda ha smesso davvero di usarla.
 * ========================================================================== */
#define SYS_MMIO_MAP      241   /* ebx = MmioZona*; i registri di una scheda */

/* DUPLICATA A MANO in lib/include/libc.h E in lib/libc.c — TRE copie,
 * perche' libc.c non include libc.h. Devono restare identiche. */
typedef struct {
    uint32_t fisico;    /* in:  base della finestra, da un BAR PCI */
    uint32_t byte;      /* in:  quanto e' larga */
    uint32_t virt;      /* out: dove il processo la vede */
} MmioZona;

/* One card, one driver (0.374, hw_rivendica in syscall_impl.c): the high
 * bit of MmioZona.byte and of ioport_bind's count says "shareable". Also in
 * lib/include/libc.h. */
#define MMIO_CONDIVISA   0x80000000u
#define IOPORT_CONDIVISA 0x80000000u
void hw_risorse_rilascia(uint32_t tgid);


/* How much one call may take: no fixed number since kernel 0.287 (voce 41,
 * the user's rule: sizes from the configuration and the hardware). Until
 * 0.286 it was DMA_PAGINE_MAX 64 pages = 256 KB, and the e1000 could not
 * have more than 96 receive descriptors: under 2048 clients it lost 858521
 * frames. Now a call may take up to a sixteenth of the RAM (dma_tetto in
 * syscall_impl.c); the pages must still be physically contiguous, so a
 * request too big for the free memory gets ENOMEM and the driver asks for
 * less. */

typedef struct {
    uint32_t byte;      /* in:  quanti byte servono */
    uint32_t virt;      /* out: indirizzo nel processo */
    uint32_t fisico;    /* out: indirizzo da dare alla scheda */
} DmaZona;

/* =============================================================================
 * SYS_SHM_APRI / SYS_SHM_CHIUDI — le stesse pagine fisiche in due processi
 *
 *     ebx = ShmZona*        apri: nome e byte in ingresso, virt e byte in uscita
 *     ebx = virt            chiudi
 *
 * Gradino 0 punto 2 di DIREZIONE.md. I messaggi IPC sono da 1536 byte: una
 * finestra 640x480x32 sarebbero ~800 messaggi a fotogramma, che non e'
 * lentezza ma architettura sbagliata.
 *
 * Il progetto per esteso — perche' per nome, perche' la zona muore con
 * l'ultimo processo, e perche' il conteggio dei riferimenti sta nel PMM e non
 * qui — sta in kernel/include/shm.h.
 *
 * ! CHI SI ATTACCA NON SCEGLIE LA DIMENSIONE, LA RICEVE. `byte` in ingresso
 * vale solo per chi crea la zona; a tutti gli altri viene reso quanto misura
 * davvero. Due processi con due idee diverse della stessa memoria sono il
 * difetto che questa interfaccia deve rendere impossibile, ed e' per questo
 * che `byte` e' anche un campo di USCITA e non solo d'ingresso.
 * ========================================================================== */
#define SYS_SHM_APRI      242   /* ebx = ShmZona*  */
#define SYS_SHM_CHIUDI    243   /* ebx = virt      */

/* =============================================================================
 * SYS_POLL (244) — aspettare piu' sorgenti insieme
 *
 *     ebx = struct pollfd*   ecx = quanti   edx = scadenza in ms
 *
 * Gradino 0 punto 3 di DIREZIONE.md. Senza, un processo che debba badare a
 * piu' cose puo' solo aspettarne UNA e interrogare le altre a giro: e' attesa
 * attiva, funziona e brucia la CPU. Un server a finestre aspetta tastiera,
 * mouse e N client, e non puo' scegliere quale.
 *
 * La scadenza segue POSIX: <0 aspetta per sempre, 0 guarda e torna subito
 * («e' pronto qualcosa ADESSO?»), >0 e' un limite in millisecondi. Il PIT
 * batte a 100 Hz, quindi sotto i 10 ms non c'e' niente da rappresentare e una
 * scadenza piu' fine viene arrotondata a un tick.
 *
 * Rende quante voci hanno `revents` diverso da zero, 0 se e' scaduta senza
 * che succedesse niente, o un -errno.
 *
 * -----------------------------------------------------------------------------
 * ! LA MAILBOX IPC SI NOMINA CON FD_IPC, E NON DIVENTA UN DESCRITTORE
 *
 * Su questo sistema la meta' degli eventi non passa dai file: i driver, i
 * servizi e le notifiche di IRQ arrivano tutti nella mailbox IPC. Un poll che
 * sapesse guardare solo i descrittori lascerebbe fuori proprio le sorgenti
 * per cui e' stato chiesto.
 *
 * Si nomina con `fd = FD_IPC`, che vale MAX_FD: un numero non negativo — cosi'
 * i valori negativi conservano il significato POSIX di «salta questa voce» —
 * e fuori dall'intervallo dei descrittori veri, quindi non puo' collidere con
 * nessuno. POLLIN vuol dire «c'e' un messaggio da leggere».
 *
 * Farne un descrittore vero sarebbe stato piu' elegante da fuori e sbagliato
 * da dentro: la mailbox non si apre, non si chiude, non si eredita e non si
 * duplica. Un fd che non fa niente di cio' che fanno gli fd e' una bugia
 * comoda per una riga sola di codice.
 *
 * -----------------------------------------------------------------------------
 * ! I FILE NORMALI SONO SEMPRE PRONTI, e non e' una scorciatoia: e' quello che
 * dice POSIX. Una read su un file non blocca mai — al piu' arriva alla fine —
 * quindi rispondere «pronto» e' la verita'. Un poll che aspettasse su un file
 * aspetterebbe per sempre qualcosa che e' gia' successo.
 * ========================================================================== */
#define SYS_POLL          244   /* ebx = pollfd*, ecx = n, edx = ms */

/* =============================================================================
 * SYS_MODO_TESTO (245) — rimette lo schermo, senza BIOS e senza argomenti
 *
 * Gradino 0 punto 4 di DIREZIONE.md: la rete di sicurezza della grafica. Se un
 * server grafico muore con la scheda in modalita' grafica, il sistema e' vivo
 * ma lo schermo resta congelato su cio' che c'era, e un comando digitato alla
 * cieca viene eseguito senza che se ne veda l'effetto. Questa syscall e' cio'
 * che si digita alla cieca.
 *
 * Il lavoro sta in kernel/arch/x86/vga_modo3.c, e li' c'e' anche il limite
 * dichiarato su hardware reale con una VESA attiva.
 *
 * ! NON E' RISERVATA AI DRIVER, ed e' una scelta contro l'istinto. Rimettere
 * il video tocca tutto lo schermo, quindi somiglia a un'operazione da
 * privilegiati; ma serve PROPRIO QUANDO il processo privilegiato e' morto, e
 * una rete di sicurezza che si possa tirare solo dai driver e' una rete che
 * non c'e' nel momento in cui serve. Il danno che puo' fare — rimettere il
 * testo a chi guardava della grafica — e' esattamente cio' per cui esiste.
 *
 * Rende sempre 0: non c'e' un modo di fallire che chi chiama possa gestire, e
 * qualunque risposta diversa da «fatto» sarebbe un'informazione a cui, con lo
 * schermo rotto, nessuno potrebbe reagire.
 * ========================================================================== */
#define SYS_MODO_TESTO    245   /* nessun argomento */

/* =============================================================================
 * SYS_VIDEO_INFO (246) — dov'e' il framebuffer e che forma ha
 *
 * ! SENZA QUESTO, SYS_MMIO_MAP NON BASTA A DISEGNARE. Quella sa mappare una
 * finestra fisica qualunque, ma l'indirizzo del framebuffer lo conosce solo
 * il kernel: gliel'ha dato Stage 2, che e' l'unico che poteva chiederlo al
 * BIOS in modo reale. Un server grafico in ring 3 senza questa informazione
 * dovrebbe INDOVINARE un indirizzo fisico — cioe' fare esattamente cio' che
 * il varco dei driver serve a impedire.
 *
 * ! NON CONCEDE NIENTE, DICE DEI NUMERI. Mappare resta un privilegio da
 * .drv; chi non lo e', con questi numeri non ci fa niente. Per questo non e'
 * riservata ai driver: `hwinfo` ha lo stesso diritto di dire a che
 * risoluzione sta girando lo schermo.
 *
 * ! larghezza == 0 VUOL DIRE MODO TESTO, ed e' il caso normale. Non e' un
 * errore: vuol dire che nessuno ha chiesto la grafica, o che la scheda non
 * offriva la risoluzione richiesta e Stage 2 ha ripiegato sul testo.
 *
 *     VideoInfo v;
 *     if (video_info(&v) == 0 && v.larghezza) {
 *         MmioZona m;
 *         m.fisico = v.fisico;
 *         m.byte   = v.passo * v.altezza;
 *         mmio_map(&m);          // solo da un .drv
 *     }
 * ========================================================================== */
typedef struct {
    uint32_t fisico;        /* indirizzo fisico, 0 = modo testo */
    uint32_t passo;         /* byte per riga di scansione */
    uint32_t larghezza;     /* pixel */
    uint32_t altezza;       /* pixel */
    uint32_t bit;           /* bit per pixel: 16, 24 o 32 */
} VideoInfo;

#define SYS_VIDEO_INFO    246   /* ebx = VideoInfo* */

/* =============================================================================
 * SYS_VIDEO_MODI (27) — the video modes the card offers (17 October 2026)
 *
 * The VBE list Stage 2 read at boot, only the usable ones (linear frame
 * buffer, 16/24/32 bpp), as the card lists them: at most `max` copied into
 * ebx, the number of modes known returned. 0 when Stage 2 did not look (text
 * mode). For svga.drv -lista and the Video panel (@RISOLUZIONI): changing
 * mode still goes through Stage 2 at the next boot.
 * ========================================================================== */
typedef struct {
    uint16_t larghezza;
    uint16_t altezza;
    uint8_t  bit;           /* 16, 24 or 32 */
    uint8_t  riserva;
    uint16_t vbe;           /* the VBE mode number */
} VideoModo;

#define SYS_VIDEO_MODI    27    /* ebx = VideoModo*, ecx = max -> how many */

/* =============================================================================
 * SYS_VIDEO_SCHEDA (29) — which card and which screen (22 October 2026)
 *
 * What Stage 2 read with the BIOS at boot: the names the video BIOS gives of
 * itself and the screen's EDID (the panel's real resolution, which the VBE
 * modes may not have: the NVIDIA laptop lists 1280x720 on a 1366x768 panel).
 * Copies the 304 bytes into ebx; returns 1, or 0 when Stage 2 did not look
 * (text mode, or a Stage 2 older than this) - then ebx is left alone.
 * ========================================================================== */
typedef struct {
    uint32_t magic;
    uint8_t  edid_ok;
    uint8_t  riserva;
    uint16_t vbe_versione;
    uint16_t memoria_64k;
    uint8_t  riserva2[6];
    char     fornitore[48];
    char     prodotto[48];
    char     revisione[16];
    char     oem[48];
    uint8_t  edid[128];
} VideoScheda;

#define SYS_VIDEO_SCHEDA  29    /* ebx = VideoScheda* -> 1, or 0 */

/* =============================================================================
 * SYS_VIDEO_CAMBIA (30) — il framebuffer si e' spostato (23 ottobre 2026)
 *
 * Fino a qui il modo video lo sceglieva solo Stage 2, col BIOS, all'avvio. Un
 * driver della scheda (drivers/nv50: il pannello 1366x768 che il BIOS NVIDIA
 * non offre) accende un modo suo, con un framebuffer suo, e lo dice al kernel
 * con questa: la console si rifa' sulla misura nuova, e video_info / fb_map
 * da li' in poi rendono quello nuovo.
 *
 * ! SOLO root, E SOLO DA UN .drv: dire al kernel di disegnare a un indirizzo
 * fisico e' come mapparlo. L'indirizzo deve stare sopra la RAM, come per
 * mmio_map. -EBUSY se la scrivania tiene la grafica: ha mappato il
 * framebuffer di prima e continuerebbe a disegnarci.
 * ========================================================================== */
typedef struct {
    uint32_t fisico;        /* indirizzo fisico del framebuffer nuovo */
    uint32_t larghezza;     /* pixel */
    uint32_t altezza;
    uint32_t passo;         /* byte per riga */
    uint32_t bit;           /* 16, 24 o 32 */
} VideoCambio;

#define SYS_VIDEO_CAMBIA  30    /* ebx = const VideoCambio* -> 0, or -errno */
/* (0.393, voce 184 step A) fisico == 0: THE CARD IS BACK IN THE BOOT MODE -
 * its driver put back what Stage 2 left (or turned its own mode off, when
 * the boot was in text) and gives the screen back: the console goes to the
 * boot framebuffer, or to text mode 3. The other fields are not read. An
 * older kernel answers EINVAL. */

/* SYS_VIDEO_AVVIO (312, 0.393, voce 184 step A): ebx = VideoInfo*, the mode
 * the machine booted in (Stage 2's, before any driver moved it); fisico 0 =
 * text. What a driver puts back when it stops. */
#define SYS_VIDEO_AVVIO   312

/* SYS_BIOS_BASSA (313, 0.393, voce 184 step D): ebx = buffer of
 * BIOS_BASSA_BYTE -> 0. The first 1536 bytes of memory as Stage 2 left them
 * - the real-mode interrupt vectors and the BIOS data area - copied before
 * the kernel touched anything: what a BIOS emulator (svga.drv, x86emu)
 * needs to run the video BIOS. Root and a .drv only. */
#define SYS_BIOS_BASSA    313
#define BIOS_BASSA_BYTE   0x600u
extern uint8_t g_bios_bassa[BIOS_BASSA_BYTE];

/* SYS_MONOTONO (314, 0.393, voce 182): ebx = unsigned int[2] -> 0, the
 * seconds and nanoseconds since boot: the tick (10 ms) plus what the TSC
 * says passed since it, never 10 ms or more, never going back. CLOCK_
 * MONOTONIC in 10 ms steps made GTK 4's frame clock spin 60000 frames a
 * second with nothing to draw. Without a TSC: the tick, as before. */
#define SYS_MONOTONO      314

/* SYS_TCB (315, 0.393, voce 180 J): -> the bytes of the TCB above the thread
 * pointer (TLS_TCB_SIZE), zeroed but for the self pointer. The libc keeps
 * its per-thread words there when it is at least its TcbExos. */
#define SYS_TCB           315

/* SYS_BLOCCA (316, 0.393, voce 181 step 1): mlock and its family as Linux.
 * ebx = BLOCCA_*, ecx = address (or mlockall's MCL_* flags), edx = length.
 * LOCK makes every page present and keeps it out of the swap (ENOMEM: a
 * page that is not mapped, or past the limit), UNLOCK gives them back,
 * TUTTO = mlockall (MCL_CURRENT 1 populates now, MCL_FUTURE 2, MCL_ONFAULT
 * 4 does not populate), NIENTE = munlockall, LIMITE -> the caller's limit in
 * KB (memlock in kernel.cfg, 8 MB by default; 0xFFFFFFFF root and drivers:
 * none). fork does not copy the locks, exec drops them. */
#define SYS_BLOCCA        316

/* SYS_STATAT (317, 0.395, D57): ebx = dirfd (AT_FDCWD -100), ecx = path,
 * edx = the caller's struct stat, esi = flags (AT_SYMLINK_NOFOLLOW 0x100,
 * AT_NO_AUTOMOUNT 0x800, AT_EMPTY_PATH 0x1000), edi = sizeof that struct:
 * 100 struct stat at 32 bit, 104 struct stat64 at 32 bit, 120 struct stat
 * at 64 bit (lib/include/exos_stat.h). Linux's newfstatat / fstatat64 for
 * seccomp. An older kernel answers ENOSYS: the libc uses SYS_STAT. */
#define SYS_STATAT        317

/* SYS_GETDENTS64 (318, 0.395, D57): ebx = fd of a directory, ecx = buffer,
 * edx = its bytes -> bytes of struct linux_dirent64 written, 0 at the end
 * (EINVAL if not even one fits). The position is in the open description. */
#define SYS_GETDENTS64    318

/* SYS_CHROOT (319, 0.397, vsftpd): ebx = path -> 0, or EPERM (not root),
 * ENOENT, ENOTDIR, EACCES. That directory becomes "/" for this process and
 * its children; the current directory does not move (chdir first, as
 * vsftpd does). */
#define SYS_CHROOT        319

/* SYS_ACCESS (320, 0.397, vsftpd): ebx = path, ecx = mode (R_OK 4, W_OK 2,
 * X_OK 1, F_OK 0) -> 0, or ENOENT, EACCES, EROFS, EINVAL. Checked as the
 * effective user, as EX-OS checks everything (no AT_EACCESS distinction). */
#define SYS_ACCESS        320

/* POSIX's real, effective and saved ids (0.397, vsftpd's seteuid):
 * SYS_SETRESUID ebx = real, ecx = effective, edx = saved, 0xFFFFFFFF leaves
 * one as it is; root (effective 0) sets anything, anyone else only to one
 * of the three it holds, or EPERM. The whole program, as setuid.
 * SYS_GETRESUID ebx, ecx, edx = three uint32_t to fill. The GID pair the
 * same for the groups (the effective uid 0 is the privilege, as on Linux). */
#define SYS_SETRESUID     321
#define SYS_GETRESUID     322
#define SYS_SETRESGID     323
#define SYS_GETRESGID     324

/* Supplementary groups (0.404), as Linux: SYS_SETGROUPS ebx = how many, ecx =
 * uint32_t[]: root only (EPERM), at most 65536 (EINVAL), the whole program.
 * SYS_GETGROUPS ebx = places, ecx = uint32_t[] -> how many; 0 places only
 * asks, too few are EINVAL. fork, spawn, exec and threads keep them. */
#define SYS_SETGROUPS     327
#define SYS_GETGROUPS     328

/* 0.409, listabug K3 and L4: flock(fd, how) of the open file; readv and preadv,
 * writev and pwritev as (fd, pieces, n, position low, high), ~0 ~0 = the
 * file's own position. See syscall_impl.c. */
#define SYS_FLOCK         329
#define SYS_VLEGGI        330
#define SYS_VSCRIVI       331

/* Positions and sizes of 64 bits (0.408, listabug K10). As Linux's calls of
 * each architecture, so that a seccomp policy written there fits:
 *              32 bit                               64 bit
 *   LLSEEK     fd, high, low, int64_t *to, whence   fd, offset, whence, int64_t *to
 *   PREAD64    fd, buf, n, low, high                fd, buf, n, position
 *   PWRITE64   the same                             the same
 *   FTRUNCATE64 fd, low, high                       fd, size
 *   TRUNCATE64 path, low, high                      path, size
 * LLSEEK gives 0 and the new position in *to. The old LSEEK answers
 * EOVERFLOW, and does not move, when the result does not fit in 31 bits: the
 * libc asks that one first, and this one after. */
#define SYS_LLSEEK        333
#define SYS_PREAD64       334
#define SYS_PWRITE64      335
#define SYS_FTRUNCATE64   336
#define SYS_TRUNCATE64    337

/* Process groups and sessions (L11), as Linux: SETPGID ebx = pid (0 = me),
 * ecx = group (0 = that pid); GETPGID and GETSID ebx = pid (0 = me); SETSID
 * nothing, gives the new session. kernel/sched/sessioni.c. */
#define SYS_SETPGID       338
#define SYS_GETPGID       339
#define SYS_SETSID        340
#define SYS_GETSID        341
/* SYS_DORMI (342, 0.409): sleep to the microsecond. ebx = const uint32_t[4]:
 * the seconds (low, high), the ns, 1 = an instant of CLOCK_MONOTONIC instead
 * of a length; ecx = uint32_t[3] or 0: what was left (seconds low, high, ns)
 * when a signal cuts it short -> 0, EINTR, EINVAL, EFAULT. Never early. */
#define SYS_DORMI         342

/* SYS_BIGLIETTO (0.397, vsftpd): a TCP or UDP socket that travels with
 * SCM_RIGHTS. ebx = BIGLIETTO_*: see kernel/include/biglietto.h. */
#define SYS_BIGLIETTO     325

/* SYS_MMIO_MAP64 (0.398, voce 192): SYS_MMIO_MAP for a window above 4 GB. A
 * UEFI firmware puts the 64-bit BARs up there - the xHCI of a modern board,
 * so its keyboard. ebx = MmioZona64, the same rules; EINVAL at 32 bit when the
 * address does not fit. */
#define SYS_MMIO_MAP64    326
typedef struct {
    uint64_t fisico;    /* in  */
    uint32_t byte;      /* in: may carry MMIO_CONDIVISA */
    uint32_t virt;      /* out */
} MmioZona64;
#define BLOCCA_PAGINE     0
#define BLOCCA_SBLOCCA    1
#define BLOCCA_TUTTO      2
#define BLOCCA_NIENTE     3
#define BLOCCA_LIMITE     4

/* =============================================================================
 * SYS_MODULO (28) — kernel modules (kernel 0.263, kernel/loader/modulo.c)
 *
 *   ebx = 0  list:  ecx = char *buf, edx = size; the names of the loaded
 *                   modules, one per line; returns how many.
 *   ebx = 1  load:  ecx = path, edx = 1 to skip version, arch and SHA-256
 *                   (never the ELF checks). Root only. 0, or -EBADMSG (74:
 *                   not built for this kernel, or damaged), -EEXIST (17:
 *                   one with that name is loaded), -ENOEXEC (8: not a
 *                   module, or it refused to start), -ENOENT, -EPERM.
 * ========================================================================== */
#define SYS_MODULO        28

/* =============================================================================
 * SYS_LOG (247) — una riga sul log del kernel, cioe' sulla SERIALE
 *
 * ! SERVE A CHI NON PUO' USARE printf, E NON E' UN DOPPIONE. printf scrive
 * sulla console del processo: se quella console non e' quella a video, quel
 * messaggio non lo legge nessuno — e se il processo e' un server grafico che
 * gira su una console sua, non lo legge nessuno MAI.
 *
 * E' esattamente il caso in cui ci si e' fermati il 14 agosto 2026: il server
 * a finestre avviato sulla console 1 non dipingeva, e i suoi messaggi d'errore
 * finivano proprio sulla console che non si riusciva a guardare. Uno strumento
 * cieco costa piu' del difetto che deve trovare.
 *
 * ! NON E' UN CANALE DI DATI. Una riga per chiamata, tagliata a LOG_MAX, e
 * marcata con il PID di chi l'ha scritta: e' un diario, non un flusso. Chi ha
 * dati da consegnare usa una pipe.
 * ========================================================================== */
#define SYS_LOG           247   /* ebx = const char*, ecx = lunghezza */
#define SYS_LOG_MAX       200

/* ==========================================================================
 * SYS_LIB_APRI (248) and SYS_LIB_TROVA (238): RETIRED in 0.351 (voce 105)
 *
 * They mapped an EX-OS library - an ET_EXEC at its own address between
 * 0x04000000 and 0x08000000 with a table of names (ExLibTesta) - once for
 * the whole system, and said whether a process had it already. The
 * libraries are ELF shared objects now, mapped by SYS_SO_MAPPA (274) from
 * the cache of kernel/loader/condivise.c and loaded by the libc's dlopen;
 * "already loaded" is dlopen(RTLD_NOLOAD). The numbers stay taken: a
 * program from before 0.351 gets ENOSYS, not somebody else's call.
 * ========================================================================== */
#define SYS_LIB_APRI      248   /* retired: ENOSYS */
#define SYS_LIB_TROVA     238   /* retired: ENOSYS */

/* ==========================================================================
 * SYS_FB_MAP (249) — il framebuffer, e SOLO quello
 *
 * Rende l'indirizzo virtuale del framebuffer mappato nel processo, o -errno.
 * Nessun argomento: e' il kernel a sapere dov'e' e quanto e' grande.
 *
 * ! E' UNA CAPACITA' STRETTA AL POSTO DI UNA LARGA. mmio_map() mappa un
 * indirizzo fisico QUALUNQUE ed e' di root; il server grafico non vuole un
 * indirizzo qualunque, vuole IL framebuffer. Chiedere «mappami quello che sai
 * tu» toglie a chi chiama la possibilita' di sbagliare e a chi attacca quella
 * di scegliere — ed e' cosi' che la grafica gira senza privilegi.
 * ========================================================================== */
#define SYS_FB_MAP        249
/* ! From 0.359 only root and the users logged in at a console (see
 * SYS_CONSOLE_UTENTE): -EPERM to the others. */

/* -----------------------------------------------------------------------------
 * SYS_INTERROMPI (250) — «smettila», detto da fuori
 *
 * ebx = pid.  Rende 0, oppure -ESRCH / -EPERM / -EINVAL.
 *
 * Il bersaglio ESCE con codice 130 (128 + 2, come una shell Unix riporta un
 * Ctrl+C). Non e' un segnale: non c'e' gestore, non c'e' maschera, non si puo'
 * ignorare. Vedi il commento esteso su sys_interrompi in syscall_impl.c.
 * --------------------------------------------------------------------------- */
#define SYS_INTERROMPI    250   /* ebx = pid */

/* -----------------------------------------------------------------------------
 * SYS_PTY_APRI (251) / SYS_PTY_CTL (252) — pseudo-terminali
 *
 * pty_apri:  ebx = int fd[2] — fd[0] master, fd[1] slave. Stessa forma di
 *            pipe(), e le stesse regole: chi tiene il master chiude lo slave.
 * pty_ctl:   ebx = fd, ecx = comando (PTY_CTL_*), edx = argomento.
 *
 * Il perche' di tutto sta in kernel/include/pty.h.
 * --------------------------------------------------------------------------- */
#define SYS_PTY_APRI      251   /* ebx = int[2] */
#define SYS_PTY_CTL       252   /* ebx = fd, ecx = cmd, edx = arg */

/* =============================================================================
 * SYS_STATPERM (253) — proprietario e permessi di un file
 *
 * ! E' UNA CHIAMATA IN PIU', NON UN CAMPO IN PIU' A `Stat`, ed e' la stessa
 * regola gia' scritta accanto a spawn_su_console in libc.h: cambiare una
 * struttura che i programmi si passano gia' vuol dire ricostruire tutto cio'
 * che la usa — e `Stat` la usa chiunque apra un file. Un'aggiunta che non
 * rompe niente costa una chiamata; una che rompe tutto costa un pomeriggio a
 * chi non sa perche'.
 *
 * ! I DATI C'ERANO GIA' E NON USCIVANO. `VfsStat` porta `modo`, `uid` e `gid`
 * dal luglio in cui ext2 ha imparato i proprietari, ma `sys_stat` non li
 * copiava: la `Stat` dello spazio utente ha cinque campi e `struct stat`
 * dichiarava «st_uid sempre 0: non ci sono utenti», che era vero prima di
 * /bin/login. Mancava il trasporto, non l'informazione.
 *
 * ! `modo == 0` VUOL DIRE «QUESTO VOLUME NON HA PROPRIETARI» e non «nessun
 * permesso»: su FAT non esistono, e il VFS lo dice cosi' (vedi stat_interno).
 * Chi stampa deve distinguere i due casi, o mostrerebbe `----------` su ogni
 * file di un floppy.
 * ============================================================================= */
#define SYS_STATPERM      253   /* ebx = percorso, ecx = StatPerm*, edx = sizeof */

typedef struct {
    uint16_t modo;      /* permessi POSIX (0644, 0755...), 0 = non ci sono */
    uint16_t uid;
    uint16_t gid;
} StatPerm;

/* =============================================================================
 * SYS_SU (254) — diventare root provando di sapere una password
 *
 * ! E' UNA CAPACITA' STRETTA, NON UNA LARGA, ed e' lo stesso principio con cui
 * `fb_map` ha sostituito `mmio_map`. L'alternativa classica — il bit setuid sui
 * file — renderebbe pericoloso OGNI eseguibile che lo porta, e su un sistema
 * senza NX e senza modo di controllarli tutti sarebbe una porta che non si
 * richiude. Qui c'e' un solo modo di diventare root: sapere una password.
 *
 * ! LA VERIFICA STA NEL KERNEL PERCHE' DEVE STARCI. /boot/ombra e' 0600: un
 * processo di un utente normale non puo' leggerlo, ed e' esattamente il punto.
 * Se controllasse `su` bisognerebbe consegnargli qualcosa di quel file, e
 * allora il file potrebbe anche essere pubblico.
 *
 * ! LA REGOLA E' UNA SOLA: DIMOSTRA DI ESSERE X, E SE X PUO' FARE ROOT LO
 * DIVENTI. X puo' fare root se e' uid 0, oppure se il suo nome sta in
 * /boot/amministratori. Cosi' «entro come root con la sua password» e «sono un
 * amministratore e uso la MIA» sono lo stesso meccanismo con due dati diversi,
 * invece che due strade da tenere d'accordo.
 *
 * ebx = nome, ecx = password. Rende 0, oppure -EPERM.
 * ============================================================================= */
/* =============================================================================
 * I FILI — 201, 202, 203 (4 settembre 2026)
 *
 * Un filo e' un task che condivide lo spazio di indirizzamento con chi lo
 * crea: stessa memoria, stessi descrittori, stack suo. Vedi proc_thread_crea()
 * in kernel/sched/sched.c e thread_crea() nella libc.
 *
 * ! IL tid E' UN pid, e non e' una comodita': lo scheduler non distingue, e
 * quindi non lo distinguono nemmeno kill, il registro dei processi e i log.
 * Chi vuole sapere se due tid sono dello stesso programma guarda il tgid.
 * ============================================================================= */
#define SYS_THREAD_CREA   201   /* ebx = entry, ecx = arg  -> tid o negativo */
#define SYS_THREAD_ESCI   202   /* ebx = codice            -> non ritorna */
#define SYS_THREAD_ATTENDI 203  /* ebx = tid, ecx = int*   -> 0 o negativo */

/* L'attesa che DORME, su cui si costruiscono lucchetti e variabili di
 * condizione: si dorme su un indirizzo finche' qualcuno non sveglia chi
 * aspetta LI'. Il valore atteso serve a chiudere la corsa fra «ho guardato» e
 * «mi sono addormentato»: se nel frattempo e' cambiato, non si dorme affatto. */
#define SYS_ATTESA_DORMI   204  /* ebx = indirizzo, ecx = valore, edx = ms */
#define SYS_ATTESA_SVEGLIA 205  /* ebx = indirizzo, ecx = quanti (0 = tutti) */

/* LA CANCELLAZIONE ORDINATA: si CHIEDE a un filo di fermarsi e lui lo legge
 * dove gli fa comodo. Non uccide e non interrompe niente — un filo ucciso
 * lascerebbe i lucchetti presi e la memoria a meta', e sono quelle di tutti.
 * Il perche' delle due parole che servono (`ferma` e `scuoti`) sta in sched.h. */
#define SYS_THREAD_FERMA    206 /* ebx = tid              -> 0 o negativo */
#define SYS_THREAD_FERMARSI 207 /* niente                 -> 1 se e' stato chiesto */

/* ! A CANCELLATION POINT IS A BIT OF THE SYSCALL NUMBER (0.349, voce 105).
 * pthread_cancel must cut short a thread asleep in read, poll, recv,
 * nanosleep, sem_wait...; it may not cut short the same wait anywhere else
 * (a lock inside the libc, a read with cancellation disabled). Only the libc
 * knows which is which, so it says so in the call itself: SYS_PUNTO in the
 * number, set only when the thread can be cancelled. For that call the
 * thread is `in_punto` (sched.h), a pending `ferma` makes the wait return
 * EINTR (proc_da_interrompere), and SYS_THREAD_FERMA wakes it as a signal
 * would. No extra syscall per read, and the request arriving between the
 * libc's look and the kernel's sleep is caught by the wait loop itself. */
#define SYS_PUNTO           0x40000000u

/* I fili che nessuno aspettera' e dove sta la pila (28 settembre 2026, tappa 1
 * di Exilla: pthread_detach e pthread_getattr_np). Numeri liberi del blocco
 * 214-218. La pila: out[0] = fondo della riserva, out[1] = cima utile (sotto
 * il blocco TLS); tid 0 = chi chiama. */
#define SYS_THREAD_STACCA   217 /* ebx = tid              -> 0 o negativo */
#define SYS_THREAD_PILA     218 /* ebx = tid, ecx = uint32_t[2] -> 0 o negativo */

/* ! A QUALE PROGRAMMA APPARTIENE UN pid (29 settembre 2026, @SOCKET-BSD): il
 * tgid, cioe' il pid del capogruppo. Un servizio che riceve un messaggio vede
 * solo il pid del FILO che l'ha mandato; lo stack IP ci decide di chi e' una
 * connessione, e un socket aperto da un filo deve poterlo usare un altro filo
 * dello stesso programma. Non e' un segreto: il gruppo si vede gia' da ps. */
#define SYS_PROC_GRUPPO     164 /* ebx = pid (0 = me)     -> tgid o -ESRCH */

/* =============================================================================
 * SIGNALS AND mprotect (kernel 0.227) — the design is in kernel/sched/segnali.c
 *
 * mprotect: ebx = addr (page aligned), ecx = length, edx = PROT_*.
 *           0, -EINVAL, -ENOMEM (a page in the range does not exist), -EACCES.
 *           The number is Linux's.
 *
 * seg_azione:   ebx = signal, ecx = const SegAzione * (NULL: only read),
 *               edx = SegAzione * (NULL: not wanted). Catching or ignoring
 *               SIGKILL or SIGSTOP is -EINVAL.
 * seg_maschera: ebx = SIG_BLOCK/SIG_UNBLOCK/SIG_SETMASK, ecx = const uint32_t *
 *               (NULL), edx = uint32_t * (NULL). The calling thread's mask.
 * seg_ritorno:  ebx = SegContesto * that the kernel wrote. Never returns to the
 *               caller: it resumes the interrupted code.
 * seg_pila:     ebx = const SegPila * (NULL), ecx = SegPila * (NULL).
 *               sigaltstack of the calling thread.
 * seg_manda:    ebx = pid of a task (0 = the calling thread), ecx = signal
 *               (0 = only check that it exists and may be signalled).
 * --------------------------------------------------------------------------- */
#define SYS_MPROTECT        125
#define SYS_SEG_AZIONE      165
#define SYS_SEG_MASCHERA    166
/* (0.373) seg_maschera with ebx = SEG_MASCHERA_PENDENTI: the pending signals
 * into edx (sigpending); ecx unused. Older kernels: -EINVAL. */
#define SEG_MASCHERA_PENDENTI 0x100u
#define SYS_SEG_RITORNO     167
#define SYS_SEG_PILA        168
#define SYS_SEG_MANDA       169
/* (0.279, MariaDB) seg_attendi: sigwait/sigtimedwait. ebx = const uint32_t *
 *               set, ecx = milliseconds (0 = only look, 0xFFFFFFFF = for
 *               ever), edx = int32_t * the signal taken. 0, -EAGAIN (time
 *               up), -EINTR, -EINVAL (empty set).
 * seg_sospendi: sigsuspend. ebx = const uint32_t * the mask to wait with.
 *               Always -EINTR, once a signal it lets through has come; its
 *               handler runs with that mask and the old one comes back. */
#define SYS_SEG_ATTENDI     171
#define SYS_SEG_SOSPENDI    172

/* SegAzione.tipo */
#define SEG_PREDEFINITO     0       /* SIG_DFL */
#define SEG_IGNORA          1       /* SIG_IGN */
#define SEG_PRESO           2       /* a handler: the kernel jumps to .ingresso */
#define SEG_TIPO            3       /* the bits of the type in seg_flag[] */

/* sa_flags: Linux values, so that code built for Linux means the same. */
#define SA_SIGINFO          0x00000004u
#define SA_ONSTACK          0x08000000u
#define SA_RESTART          0x10000000u     /* accepted: nothing is interrupted */
#define SA_NODEFER          0x40000000u
#define SA_RESETHAND        0x80000000u

#define SIG_BLOCK           0
#define SIG_UNBLOCK         1
#define SIG_SETMASK         2

#define SS_ONSTACK          1
#define SS_DISABLE          2
#define MINSIGSTKSZ         2048

/* ! DUPLICATED BY HAND in lib/include/libc.h (struct sigaction is the libc's
 * own; this is what the libc tells the kernel). */
typedef struct {
    uint32_t tipo;          /* SEG_PREDEFINITO / SEG_IGNORA / SEG_PRESO */
    uint32_t flag;          /* SA_* */
    uint32_t maschera;      /* sa_mask: blocked while the handler runs */
    uint32_t ingresso;      /* the libc dispatcher (only with SEG_PRESO) */
} SegAzione;

/* stack_t, Linux order. */
typedef struct {
    uintptr_t sp;           /* larghi quanto un puntatore: e' lo stack_t della libc */
    int32_t   flag;
    uintptr_t dim;
} SegPila;

/* siginfo_t: 128 bytes like Linux i386, with the fields where Linux has them
 * (si_addr and si_pid both at offset 12). */
#if defined(__x86_64__)
/* @EXOS-64: tre interi, poi l'unione allineata a otto byte - si_addr (o
 * si_pid e si_uid) sta a 16, come in Linux x86-64. 136 byte: quelli del
 * siginfo_t di lib/include/libc.h compilato a 64 bit. */
typedef struct {
    int32_t  signo;
    int32_t  errno_;
    int32_t  codice;
    int32_t  vuoto;
    uint64_t indirizzo;     /* si_addr, or si_pid (low half) and si_uid */
    uint32_t resto[28];
} SegInfo;
#else
typedef struct {
    int32_t  signo;
    int32_t  errno_;
    int32_t  codice;
    uint32_t indirizzo;     /* si_addr, or si_pid for a signal that was sent */
    uint32_t uid;           /* si_uid */
    uint32_t resto[27];
} SegInfo;
#endif

#if defined(__x86_64__)
/* @EXOS-64. mcontext_t.gregs nell'ordine di Linux x86-64 (REG_R8...REG_CR2):
 * un debugger o una libreria portata che legge gregs[REG_RIP] trova RIP.
 * Gli ultimi due posti dell'elenco di Linux, la maschera di prima e CR2, qui
 * hanno un nome loro (oldmask, cr2) e stanno subito dopo i ventuno registri:
 * in memoria e' lo stesso elenco di ventitre' parole. */
#define SEG_REG_R8     0
#define SEG_REG_R9     1
#define SEG_REG_R10    2
#define SEG_REG_R11    3
#define SEG_REG_R12    4
#define SEG_REG_R13    5
#define SEG_REG_R14    6
#define SEG_REG_R15    7
#define SEG_REG_RDI    8
#define SEG_REG_RSI    9
#define SEG_REG_RBP    10
#define SEG_REG_RBX    11
#define SEG_REG_RDX    12
#define SEG_REG_RAX    13
#define SEG_REG_RCX    14
#define SEG_REG_RSP    15
#define SEG_REG_RIP    16
#define SEG_REG_EFL    17
#define SEG_REG_CSGSFS 18
#define SEG_REG_ERR    19
#define SEG_REG_TRAPNO 20
#define SEG_NREG       21
#define SEG_REG_EAX    SEG_REG_RAX      /* il nome che usa il codice comune */

typedef struct {
    uint64_t flag;                  /* uc_flags */
    uint64_t link;                  /* uc_link, always NULL */
    SegPila  pila;                  /* uc_stack */
    uint64_t gregs[SEG_NREG];       /* uc_mcontext.gregs[0..20] */
    uint64_t oldmask;               /*   gregs[21] */
    uint64_t cr2;                   /*   gregs[22] */
    uint64_t fpregs;                /*   the libc fills it (FXSAVE, 512 bytes) */
    uint64_t riservato[8];
    uint32_t maschera;              /* uc_sigmask */
    uint32_t vuoto;
} SegContesto;
#else
/* mcontext_t.gregs: the index of each register is Linux's REG_* */
#define SEG_REG_GS    0
#define SEG_REG_FS    1
#define SEG_REG_ES    2
#define SEG_REG_DS    3
#define SEG_REG_EDI   4
#define SEG_REG_ESI   5
#define SEG_REG_EBP   6
#define SEG_REG_ESP   7
#define SEG_REG_EBX   8
#define SEG_REG_EDX   9
#define SEG_REG_ECX   10
#define SEG_REG_EAX   11
#define SEG_REG_TRAPNO 12
#define SEG_REG_ERR   13
#define SEG_REG_EIP   14
#define SEG_REG_CS    15
#define SEG_REG_EFL   16
#define SEG_REG_UESP  17
#define SEG_REG_SS    18
#define SEG_NREG      19

/* ucontext_t: Linux i386 up to uc_mcontext; the mask is 4 bytes and not
 * glibc's 128 (sigset_t is 32 bits here). The handler may change gregs:
 * seg_ritorno resumes from what it finds, EIP and the flags included. */
typedef struct {
    uint32_t flag;                  /* uc_flags */
    uint32_t link;                  /* uc_link, always NULL */
    SegPila  pila;                  /* uc_stack */
    uint32_t gregs[SEG_NREG];       /* uc_mcontext */
    uint32_t fpregs;                /*   the libc fills it (it saves the FPU) */
    uint32_t oldmask;
    uint32_t cr2;
    uint32_t maschera;              /* uc_sigmask */
} SegContesto;
#endif

/* What the kernel puts on the user stack, 16-byte aligned, with ESP pointing
 * at `sig` and EIP at the libc dispatcher. */
typedef struct {
    uint32_t    sig;
    uintptr_t   info;               /* &this->si */
    uintptr_t   contesto;           /* &this->uc */
    uint32_t    riservato;
    SegInfo     si;
    SegContesto uc;
} SegTelaio;

/* =============================================================================
 * UN DISCO SERVITO DA UN PROCESSO (208, 209, 210)
 *
 * Il progetto sta in kernel/include/blkr3.h, e va letto prima di toccare
 * queste tre. In breve: un driver in ring 3 dichiara un dispositivo a
 * blocchi, poi resta in un giro «aspetta una richiesta, servila, rispondi».
 * Da fuori quel dispositivo si monta come qualunque altro.
 *
 * ! SONO SOLO PER I DRIVER, come ioport_bind e mmio_map, e per la stessa
 * ragione: chi offre un disco decide cosa il filesystem legge. Un programma
 * qualunque potrebbe offrire un finto /dev con dentro quello che gli pare.
 *
 * SYS_BLK_OFFRI    ebx = BlkOfferta*     -> indice del dispositivo, o -errno
 * SYS_BLK_ATTENDI  ebx = BlkRichiesta*, ecx = ms  -> 0, -ETIMEDOUT, -errno
 * SYS_BLK_RISPOSTA ebx = BlkRichiesta*, ecx = esito (0 o -errno) -> 0 o -errno
 * ============================================================================= */
#define SYS_BLK_OFFRI     208
#define SYS_BLK_ATTENDI   209
#define SYS_BLK_RISPOSTA  210

/* =============================================================================
 * SYS_BLK_SCANSIONA (211) — rileggi la tabella di un dispositivo servito
 *
 * ebx = nome ("usb0"). Rende quante partizioni ha registrato, 0 se il
 * supporto non ha una tabella (il caso normale di una chiavetta), o -errno.
 *
 * ! NON LA CHIAMA IL DRIVER CHE HA OFFERTO IL DISPOSITIVO: leggerebbe se
 * stesso e si aspetterebbe per sempre — vedi blk_scansiona() in blk.h. La
 * chiede chi si accorge che il dispositivo e' comparso.
 *
 * ! E' DI root, non dei driver: non tocca l'hardware, decide quali finestre
 * esistono. Lo stesso permesso di mount.
 * ============================================================================= */
#define SYS_BLK_SCANSIONA 211

/* =============================================================================
 * SYS_BLK_ESPELLI (212) — «questa chiavetta la tolgo»
 *
 * ebx = nome ("usb0", oppure una sua partizione: si risale al supporto).
 * Rende 0, o -errno.
 *
 * ! SENZA QUESTO UNA CHIAVETTA NON SI TOGLIE, SI STRAPPA. Il driver che serve
 * un disco sta fermo dentro blk_attendi() e non guarda piu' le porte: sfilare
 * la chiavetta lascia un /USB/DRIVE0 che risponde errore a ogni accesso, e
 * reinfilarla non produce niente, perche' nessuno sta guardando. Ritirato il
 * dispositivo, l'attesa del driver rende -ENODEV e lui torna al ciclo delle
 * porte, che «vuota per tre secondi» e «riempita» le sa gia' distinguere: la
 * stessa chiavetta, tolta e rimessa, viene ripresa da capo.
 *
 * ! SI RIFIUTA SE E' ANCORA MONTATO (-EBUSY), e per le sue partizioni pure. Il
 * dispositivo che sparisce sotto un montaggio non sparisce: resta li' GUASTO,
 * che e' peggio di prima. Chi espelle smonta prima — lo fa /bin/eject.
 *
 * ! E' DI root, come mount e blk_scansiona: decide quali dispositivi esistono.
 * ============================================================================= */
#define SYS_BLK_ESPELLI   212

#define BLKR3_LEGGI       1
#define BLKR3_SCRIVI      2
#define BLKR3_SVUOTA      3   /* riversa quel che il driver tiene in sospeso */

/* Quanti settori al massimo in una richiesta sola. Il buffer del servente
 * deve essere almeno di tanto: il kernel spezza le richieste piu' lunghe.
 * ! DEVE COMBACIARE con BLKR3_SETTORI_MAX in kernel/include/blkr3.h e con la
 * copia in lib/include/libc.h. */
#define BLKR3_SETTORI_RICHIESTA  8

/* Le due strutture stanno piu' in basso, accanto a BlkInfo: usano
 * BLKINFO_NOME_MAX, che e' definito li'. */

#define SYS_SU            254

/* La mailbox IPC come sorgente. MAX_FD e' il primo numero che un descrittore
 * vero non puo' avere: vedi sched.h. */
#define FD_IPC            128   /* = MAX_FD (sched.h), dal kernel 0.232 */
#define POLL_MAX          16    /* entries copied on the kernel stack; more go to kmalloc (0.282) */

#define POLLIN        0x0001    /* c'e' qualcosa da leggere */
#define POLLOUT       0x0004    /* si puo' scrivere senza bloccare */
#define POLLERR       0x0008    /* errore: solo in uscita */
#define POLLHUP       0x0010    /* l'altro capo se n'e' andato: solo in uscita */
#define POLLNVAL      0x0020    /* descrittore non valido: solo in uscita */

/* DUPLICATA A MANO in lib/include/libc.h E in lib/libc.c — TRE copie,
 * perche' libc.c non include libc.h. Devono restare identiche.
 * I campi sono `int` e `short` come su POSIX. */
struct pollfd {
    int   fd;
    short events;       /* in:  cosa aspetto */
    short revents;      /* out: cosa e' successo */
};

#define SHM_CREA          0x0001    /* creala se non c'e' (senza: solo attacco) */

/* DUPLICATA A MANO in lib/include/libc.h E in lib/libc.c — TRE copie,
 * perche' libc.c non include libc.h. Devono restare identiche. */
typedef struct {
    char     nome[16];  /* in:  come si chiama la zona */
    uint32_t byte;      /* in:  quanto e' grande (solo se la si crea)
                         * out: quanto e' grande DAVVERO */
    uint32_t flag;      /* in:  SHM_CREA, oppure 0 per il solo attacco */
    uint32_t virt;      /* out: dove il processo la vede */
} ShmZona;

/* Opzioni di sys_waitpid (terzo argomento, edx). Un chiamante che
 * passa solo due registri lascia in edx un valore qualunque: tutti i
 * wrapper devono usare la forma a tre argomenti con options=0. */
#define WNOHANG     0x0001  /* non bloccare se nessun figlio e' finito */
/* 0.348 (18/11/2026, Qt's forkfd): say who ended and leave it a zombie, the
 * next wait takes it (waitid's WNOWAIT, Linux's number) */
#define WNOWAIT     0x01000000
/* every option there is (WUNTRACED, WCONTINUED, __WNOTHREAD, __WALL, __WCLONE
 * too: nothing to do for them); any other is EINVAL */
#define WAIT_NOTE   (WNOHANG | 0x2u | 0x8u | WNOWAIT | 0xE0000000u)

/* DUPLICATA A MANO in lib/include/libc.h e lib/libc.c. */
typedef struct {
    uint32_t totale;    /* quante console esistono */
    uint32_t mia;       /* quella del processo chiamante */
    uint32_t visibile;  /* quella attualmente a video */
    uint32_t fg;        /* PID in primo piano sulla console del chiamante */
} ConsoleInfo;

/* Converti errno in valore di ritorno negativo */
#define ERR(e)      (-(int32_t)(e))

/* =============================================================================
 * Flag per sys_open
 * ============================================================================= */
#define O_RDONLY    0x0000
#define O_WRONLY    0x0001
#define O_RDWR      0x0002
#define O_CREAT     0x0040
#define O_EXCL      0x0080   /* with O_CREAT: EEXIST if it is there (0.330, analisi voce 47) */
#define O_NOFOLLOW  0x20000  /* (0.382) ELOOP if the last name is a symbolic link */
#define O_TRUNC     0x0200
#define O_APPEND    0x0400
#define O_NOCTTY    0x0100  /* this terminal does not become mine (L11) */
#define O_NONBLOCK  0x0800
#define O_ASYNC     0x2000   /* SIGIO when ready (0.394, D67): kernel/include/asincrono.h */
/* ! FD_CLOEXEC LIVES HERE, as this bit of `flags` (0.349): every place that
 * makes a descriptor sets `flags` whole, so it cannot stay behind; dup clears
 * it on the copy, F_GETFL hides it, and exec closes what has it. */
#define O_CLOEXEC   0x80000

/* =============================================================================
 * Comandi di sys_fcntl
 *
 * I numeri sono quelli di Linux, come tutto il resto della numerazione.
 *
 * ! FD_CLOEXEC REALLY CLOSES, FROM 0.349. Up to 0.348 F_SETFD was taken
 * and forgotten: spawn() inherits no descriptor, and this comment said no
 * exec ever would. But fork came in 0.313, and fork + exec (posix_spawn,
 * system, every Unix-style CGI) handed the new program the very pipe that
 * should have closed: whoever waited for its end waited for ever. Now it is
 * the O_CLOEXEC bit of `flags`, and sys_exec closes what carries it.
 * ============================================================================= */
/* A file lock as the kernel takes it: libc turns struct flock, whose shape
 * depends on off_t, into this. Offsets are from the start of the file;
 * lung 0 means up to the end, whatever the end becomes. */
typedef struct {
    int32_t tipo;       /* F_RDLCK 0, F_WRLCK 1, F_UNLCK 2 */
    int32_t pid;        /* F_GETLK: who holds it */
    int64_t inizio;
    int64_t lung;
} KFlock;

#define F_DUPFD     0   /* duplica su un numero >= arg */
#define F_GETFD     1   /* FD_CLOEXEC or 0 */
#define F_SETFD     2   /* FD_CLOEXEC on or off: see above */
#define F_GETFL     3   /* i flag passati a open() */
#define F_RDLCK     0
#define F_WRLCK     1
#define F_UNLCK     2
#define ENOLCK      37
#define F_GETLK     5   /* chi tiene il lucchetto: arg = KFlock* */
#define F_SETLK     6   /* prende o lascia, EAGAIN se e' di un altro */
#define F_GETPIPE_SZ 1032
#define F_SETLKW    7   /* come F_SETLK, ma aspetta */
#define F_SETFL     4   /* O_APPEND, O_NONBLOCK and O_ASYNC (0.394) */
#define F_SETOWN    8   /* who gets SIGIO: pid, -pgid (0.394, D67) */
#define F_GETOWN    9
#define F_SETSIG    10  /* the signal instead of SIGIO, with si_fd */
#define F_GETSIG    11
#define F_SETOWN_EX 15  /* {type, pid}: F_GETOWN of a group is negative, */
#define F_GETOWN_EX 16  /* which looks like an errno (0.394) */
/* memfd seals (0.396, kernel/mm/shmfd.c): Linux's numbers */
#define F_ADD_SEALS  1033
#define F_GET_SEALS  1034
#define F_SEAL_SEAL          0x0001u  /* no more seals */
#define F_SEAL_SHRINK        0x0002u  /* ftruncate cannot make it smaller */
#define F_SEAL_GROW          0x0004u  /* nor bigger, nor write past the end */
#define F_SEAL_WRITE         0x0008u  /* no write, no writable mapping */
#define F_SEAL_FUTURE_WRITE  0x0010u  /* no NEW writing; mappings stay */
#define F_SEAL_TUTTI         0x001Fu
#define SHMFD_SIGILLABILE    0x0001u  /* SYS_SHMFD_CREA: memfd's MFD_ALLOW_SEALING */

#define FD_CLOEXEC  1
#define F_DUPFD_CLOEXEC 1030    /* F_DUPFD, and the copy closes at exec */

/* =============================================================================
 * Flag per sys_mmap
 * ============================================================================= */
#define PROT_NONE   0x0
#define PROT_READ   0x1
#define PROT_WRITE  0x2
#define PROT_EXEC   0x4

#define MAP_SHARED      0x01
#define MAP_PRIVATE     0x02
#define MAP_ANONYMOUS   0x20
#define MAP_FIXED       0x10
/* (0.408) MmapParams.offset counts pages, as Linux's mmap2: past 4 GB */
#define MAP_IN_PAGINE   0x40000000

/* =============================================================================
 * Struttura stat (per sys_stat)
 * ============================================================================= */
/* Since 0.339 (SYS_STAT 268, SYS_FSTAT 269) it carries what the volume
 * really knows: mode, owner, links and Unix times. Until 0.338 it had only
 * size, identity, FAT attributes and a FAT date, and the libc made up
 * st_mode, st_uid, st_gid and st_nlink. Same layout and size (56 bytes) on
 * 32 and 64 bit; copied by hand in lib/include/libc.h. */
typedef struct {
    uint64_t    st_size;
    int64_t     st_mtime;       /* Unix seconds; 0 = the volume does not keep it */
    int64_t     st_atime;       /* = st_mtime where the volume has only one */
    int64_t     st_ctime;
    /* Identity: two paths give the SAME number if and only if they are the
     * same object. Why it is built this way: stat_interno(), kernel/fs/vfs.c. */
    uint32_t    st_ident;
    uint32_t    st_nlink;       /* ext2 i_links_count, 1 elsewhere */
    uint32_t    st_mode;        /* POSIX type and permission bits */
    uint32_t    st_uid;
    uint32_t    st_gid;
    uint16_t    st_attr;        /* FAT attributes: 0x10 dir, 0x01 read-only, 0x40 device */
    uint16_t    st_riserva;
} Stat;

/* =============================================================================
 * Struttura voce di directory (per sys_readdir)
 * ============================================================================= */
/* =============================================================================
 * 256 = 255 caratteri + NUL, cioe' il massimo che ext2 ammette.
 *
 * Era 13 ("NOME8.EXT3" + NUL) perche' l'unico filesystem era FAT12, dove
 * un nome piu' lungo NON PUO' esistere. Con ext2 esiste, e una struttura
 * che non lo contiene non "tronca un caso limite": rende irraggiungibili
 * dei file, perche' il nome troncato non apre niente.
 *
 * Il prezzo e' che DirEntry passa da 20 a 264 byte, e chi ne chiede un
 * blocco paga 264 byte a voce. Per questo il tetto per chiamata
 * (READDIR_MAX_BATCH) e' sceso da 64 a 16: e' il numero che moltiplica.
 * ============================================================================= */
#define DIRENT_NAME_MAX 256

/* =============================================================================
 * ! `ident` E' LA STESSA IDENTITA' DI Stat.st_ident, E DEVE ESSERLO.
 *
 * L'ha aggiunta agosto 2026, e prima non c'era: la readdir() della libc
 * scriveva `d_ino = 0` su OGNI voce, perche' non aveva niente da metterci.
 *
 * Zero non e' un valore neutro per un numero di inode. POSIX dice che
 * d_ino e' il numero di serie del file, e il codice di terzi ci conta:
 * GNU make salta le voci con d_ino == 0 (`REAL_DIR_ENTRY(dp)` in dir.c —
 * su Unix quello zero marca una voce CANCELLATA). Il risultato era che
 * make vedeva ogni directory VUOTA. Il sintomo non parlava di directory:
 *
 *     make: *** No targets specified and no makefile found.  Stop.
 *
 * dentro una directory con dentro un `makefile` che `ls` elencava e che
 * `make -f makefile` leggeva senza storie. La differenza fra le due strade
 * e' che quella senza -f passa dalla lettura della directory.
 *
 * ! E' LO STESSO DIFETTO DI st_first_clus, un livello piu' in la'. Quello
 * dava a ogni file la stessa identita' e GCC concludeva che le sue sei
 * directory di include erano una sola; questo la dava a zero e make
 * concludeva che le directory erano vuote. La lezione, due volte: un campo
 * di identita' riempito con una costante non e' "non implementato", e'
 * un'informazione FALSA, e chi la legge non ha modo di accorgersene.
 *
 * ! SI COMPONE CON VFS_IDENT, la stessa macro di stat_interno(): d_ino e
 * st_ino devono combaciare per lo stesso file, o il codice che li confronta
 * — ed e' normale confrontarli — vedrebbe due file dove ce n'e' uno.
 *
 * ! AGGIUNGERLA HA CAMBIATO L'ABI (264 -> 268 byte). E' nell'impronta di
 * tools/abi-bersaglio.c proprio da questa volta: `struct dirent` c'era
 * gia', DirEntry no — e DirEntry e' quella che attraversa la syscall.
 * ============================================================================= */
typedef struct {
    char     name[DIRENT_NAME_MAX];
    uint32_t size;
    uint32_t ident;
    uint8_t  is_dir;
    /* (0.382) in what was padding: 0x80 | the kind, DIRENT_TIPO_LINK for a
     * symbolic link. A libc older than 0.382 never looks; a newer one with
     * an older kernel sees no 0x80 | ... it knows and keeps is_dir. */
    uint8_t  tipo;
} DirEntry;
#define DIRENT_TIPO_FILE 0x81u
#define DIRENT_TIPO_DIR  0x82u
#define DIRENT_TIPO_LINK 0x87u

/* =============================================================================
 * Stato della memoria fisica, per fascia (per sys_meminfo)
 *
 * Tutti i valori sono in KB e si riferiscono alla memoria FISICA, contata
 * interrogando la bitmap del PMM. "usata" si ricava come totale - libera.
 *
 * LE FASCE, e perche' sono queste. Sono le tre dell'architettura PC, non
 * una scelta di questo sistema:
 *
 *   convenzionale  0x00000-0x9FFFF   i primi 640 KB
 *   superiore/UMA  0xA0000-0xFFFFF   384 KB riservati a BIOS, video, ROM
 *   estesa (XMS)   da 0x100000       tutto il resto, dove vive il sistema
 *
 * MEMORIA ESPANSA (EMS): i campi ems_* esistono e valgono SEMPRE ZERO.
 * Non e' una lacuna da colmare — l'espansa e' un meccanismo a banchi
 * commutati (una scheda EMS, o un emulatore tipo EMM386) che affaccia
 * finestre di memoria dentro l'area superiore, ed era il modo di superare
 * il limite di 1 MB del modo reale su 8086/286. Su un 386+ in modo
 * protetto con paginazione quel limite non esiste: tutta la RAM oltre 1 MB
 * e' direttamente indirizzabile come memoria estesa. EX-OS non ha, e non
 * avrebbe motivo di avere, un gestore EMS. I campi restano per rendere la
 * risposta esplicita invece di far sembrare che manchi un dato.
 * ============================================================================= */
typedef struct {
    uint32_t conv_total_kb, conv_free_kb;   /* convenzionale, < 640 KB   */
    uint32_t uma_total_kb,  uma_free_kb;    /* superiore, 640 KB - 1 MB  */
    uint32_t ext_total_kb,  ext_free_kb;    /* estesa, >= 1 MB           */
    uint32_t ems_total_kb,  ems_free_kb;    /* espansa: sempre 0, v. sopra */
    uint32_t total_kb,      free_kb;        /* complessivi               */
    uint32_t page_size;                     /* granularita' del PMM      */
    /* --- from kernel 0.276: the swap area (all 0 without one) --- */
    uint32_t swap_total_kb, swap_used_kb;   /* the area, slots in use    */
    uint32_t swap_out, swap_in;             /* pages out / back, since boot */
} MemInfo;

/* ! THE OLD SIZE IS STILL ACCEPTED: programs built before 0.276 ask with
 * the eleven fields above the swap ones, and get those (sys_meminfo). */
#define MEMINFO_SIZE_V1  (11u * sizeof(uint32_t))

/* =============================================================================
 * Descrizione di un processo e dei suoi stack (per sys_procinfo)
 *
 * Espone gli indirizzi grezzi invece di dimensioni gia' calcolate: sono
 * loro a dire COME lo stack e' stato allocato, che e' la domanda vera.
 * Le dimensioni si ricavano per differenza, e il programma che le mostra
 * puo' scegliere come presentarle.
 *
 *   ustack_top    indirizzo piu' alto dello stack utente (fisso)
 *   ustack_base   pagina piu' bassa ATTUALMENTE mappata. Scende quando lo
 *                 stack cresce su fault: top - base = RAM impegnata ORA
 *   ustack_limit  confine della riserva. top - limit = spazio riservato.
 *                 Vale 0 per i task kernel, che non hanno stack utente
 *   kstack_base/top  stack kernel, allocato per intero alla creazione del
 *                 processo e mai cresciuto: la' KERNEL_STACK_SIZE e' ancora
 *                 una dimensione fissa
 *
 * Un ustack_limit a 0 con ustack_top a 0 identifica un task kernel (idle,
 * init): non e' un dato mancante.
 * ============================================================================= */
#define PROCINFO_NAME_MAX   32   /* deve coincidere con PROCESS_NAME_LEN */
#define PROCINFO_MAX_BATCH  16   /* voci per chiamata: limita lo stack kernel */

typedef struct {
    uint32_t pid;
    uint32_t ppid;
    uint32_t state;          /* ProcState: 1=READY 2=RUNNING 3=BLOCKED
                              * 4=ZOMBIE 5=SLEEPING 6=NASCENTE (creato, non
                              * ancora caricato) */
    uint32_t prio;
    char     name[PROCINFO_NAME_MAX];
    uint32_t ustack_top;
    uint32_t ustack_base;
    uint32_t ustack_limit;
    uint32_t kstack_base;
    uint32_t kstack_top;
} ProcInfo;

/* =============================================================================
 * Chi usa un montaggio (per sys_proc_uso, @RDBOOT passo 4, 22 ottobre 2026)
 *
 * ! UNA STRUTTURA NUOVA E NON ProcInfo ALLUNGATA. ProcInfo la controllano per
 * misura (quarto argomento) programmi gia' compilati - stack, wifid, pm, la
 * shell - e cambiarla li romperebbe tutti al primo aggiornamento del kernel.
 * DUPLICATA A MANO in lib/include/libc.h: deve restare identica.
 *
 * Senza un punto si hanno TUTTI i processi (non i fili: un filo condivide
 * file e cartella col capogruppo e lo ripeterebbe); con un punto, solo quelli
 * che lo usano, e `perche'` dice come:
 *   PROCUSO_PROGRAMMA  l'eseguibile sta li' ed e' tenuto aperto (exe_handle)
 *   PROCUSO_FILE       ha dei file aperti li' (n_file dice quanti)
 *   PROCUSO_CARTELLA   la sua directory corrente e' li'
 * I primi due fanno rispondere EBUSY a umount; il terzo no, ma il processo si
 * ritroverebbe in una directory che non c'e' piu'.
 * punto_prog e' il montaggio del suo eseguibile, "" per chi non ne ha uno su
 * file (task del kernel, driver caricati in RAM).
 * ============================================================================= */
#define SYS_PROC_USO        180  /* ebx = ProcUso*, ecx = max, edx = da quale,
                                  * esi = punto o 0, edi = sizeof(ProcUso)
                                  * -> voci scritte, 0 = finito */
#define PROCUSO_PUNTO_MAX   24   /* = MOUNTINFO_PUNTO_MAX */
#define PROCUSO_PROGRAMMA   1u
#define PROCUSO_FILE        2u
#define PROCUSO_CARTELLA    4u

typedef struct {
    uint32_t pid;
    uint32_t ppid;
    uint32_t state;          /* come ProcInfo */
    uint32_t uid;
    uint32_t perche;         /* PROCUSO_*: solo quando si chiede un punto */
    uint32_t n_file;         /* file aperti: su quel punto, o in tutto */
    char     name[PROCINFO_NAME_MAX];
    char     punto_prog[PROCUSO_PUNTO_MAX];
} ProcUso;


/* =============================================================================
 * Disco fisico e sua tabella delle partizioni (per sys_diskinfo)
 *
 * I 64 bit viaggiano SPEZZATI in due uint32 (_lo/_hi). Non e' eleganza
 * mancata: questa struttura attraversa l'ABI della syscall ed e'
 * duplicata a mano in tre file (qui, lib/include/libc.h, lib/libc.c). Un
 * uint64_t dentro una struct condivisa introdurrebbe un allineamento a 8
 * byte su cui kernel e libc devono concordare esattamente; con due
 * uint32 il problema non esiste. Le stringhe sono dimensionate a
 * multipli di 4 per lo stesso motivo.
 *
 * settori_*  quanto il disco dichiara ORA (IDENTIFY DEVICE)
 * nativi_*   capacita' di fabbrica (READ NATIVE MAX ADDRESS)
 * clippato   1 se nativi > settori: c'e' spazio NASCOSTO, tipicamente una
 *            HPA o un jumper di limitazione. E' il caso in cui un disco
 *            da 64 GB si presenta come da 32.
 * ============================================================================= */
#define DISKINFO_MAX_PART   16

typedef struct {
    uint32_t attiva;        /* 0x80 = avviabile */
    uint32_t tipo;          /* byte di tipo MBR */
    uint32_t logica;        /* 1 = dentro la partizione estesa */
    uint32_t numero;        /* numero alla fdisk: 1-4 primarie, 5+ logiche */
    uint32_t inizio_lo, inizio_hi;
    uint32_t settori_lo, settori_hi;
    /* Filesystem riconosciuto leggendo il BPB della partizione (vedi
     * kernel/block/vol.c). fs_tipo usa i valori VOL_FS_*: 0 sconosciuto,
     * 2/3/4 ext2/ext3/ext4, 12/16/32 la larghezza della FAT, 255 illeggibile. Il tipo NON viene
     * dal byte di tipo MBR, che e' solo un suggerimento: viene dal numero
     * di cluster, che e' l'unico criterio corretto. */
    uint32_t fs_tipo;
    uint32_t fs_incoerente;
    uint32_t fs_sett_per_clu;
    uint32_t fs_n_cluster;
    char     fs_etichetta[12];
} PartInfo;

typedef struct {
    uint32_t presente;
    uint32_t tipo;          /* 0 nessuno, 1 ATA, 2 ATAPI, 3 sconosciuto */
    uint32_t canale;        /* 0 primario, 1 secondario */
    uint32_t unita;         /* 0 master, 1 slave */
    uint32_t lba48;
    uint32_t hpa;
    uint32_t clippato;
    uint32_t settori_lo, settori_hi;
    uint32_t nativi_lo,  nativi_hi;
    char     modello[44];
    char     seriale[24];
    char     firmware[12];
    uint32_t schema;        /* 0 nessuno, 1 MBR, 2 GPT (protettivo) */
    uint32_t problemi;      /* maschera PT_PROB_* di kernel/include/mbr.h */
    uint32_t n_part;
    PartInfo part[DISKINFO_MAX_PART];
} DiskInfo;

/* =============================================================================
 * Un dispositivo a blocchi (per sys_blkinfo)
 *
 * `primo` e `settori` descrivono la FINESTRA: ogni accesso viene tradotto
 * e rifiutato se ne esce. E' cio' che impedisce a un filesystem montato
 * su una partizione di toccarne un'altra o la tabella delle partizioni.
 * ============================================================================= */
#define BLKINFO_NOME_MAX    12

typedef struct {
    char     nome[BLKINFO_NOME_MAX];  /* "fd0", "hd0", "hd0p1", "cd0" */
    /* 1 floppy, 2 disco intero, 3 partizione, 4 lettore CD/DVD.
     * Su un lettore `settori` vale zero finche' il supporto non e' stato
     * sondato o se il vassoio e' vuoto: la lunghezza e' del disco
     * inserito, non del dispositivo. */
    uint32_t tipo;
    uint32_t sola_lettura;
    uint32_t primo_lo, primo_hi;      /* LBA di partenza nel supporto */
    uint32_t settori_lo, settori_hi;  /* lunghezza della finestra */
    /* ! GUASTO NON E' LO STESSO DI ASSENTE, e chi monta deve saperlo. Un
     * dispositivo servito da un processo che e' morto mentre qualcuno lo
     * teneva montato NON sparisce dall'elenco — lo slot resta occupato apposta,
     * o il prossimo dispositivo lo riuserebbe sotto un montaggio ancora
     * aperto. Da fuori era indistinguibile da uno sano, e `automount` non
     * smontava mai una chiavetta il cui driver se n'era andato. */
    uint32_t guasto;
} BlkInfo;

/* --- Un disco servito da un processo: vedi SYS_BLK_OFFRI, piu' in alto --- */

typedef struct {
    char     nome[BLKINFO_NOME_MAX];  /* "usb0": come lo si montera' */
    uint32_t settori_lo, settori_hi;
    uint32_t byte_settore;            /* oggi solo 512 */
    uint32_t sola_lettura;
} BlkOfferta;

typedef struct {
    uint32_t op;            /* out: BLKR3_LEGGI, _SCRIVI o _SVUOTA */
    uint32_t lba_lo;        /* out */
    uint32_t lba_hi;        /* out */
    uint32_t settori;       /* out */
    uint32_t quale;         /* out: quale dei propri dispositivi */
    void    *dati;          /* in:  il buffer del servente */
    uint32_t dati_max;      /* in:  quanto e' grande, in byte */
} BlkRichiesta;

/* (0.393, voce 181 step 2) dati_max | BLKR3_AREA: the driver has no buffer of
 * its own, it wants an AREA of the size asked in the low bits - a shared zone
 * the kernel makes per device and maps into the driver at the device's first
 * request. Each answer gives its address in dati and its size in dati_max
 * (still with the bit). Requests are as big as the area, the sectors come
 * and go there with one copy and no copy in the system calls. */
#define BLKR3_AREA      0x80000000u

/* =============================================================================
 * Un montaggio attivo (per sys_mountinfo)
 * ============================================================================= */
#define MOUNTINFO_PUNTO_MAX 24

/* Flag di sys_mount (edx) */
#define MNT_SOLA_LETTURA    0x0001

typedef struct {
    char     punto[MOUNTINFO_PUNTO_MAX];  /* "/", "/disk" */
    char     dev[BLKINFO_NOME_MAX];       /* "fd0", "hd0p1" */
    uint32_t fs;                          /* 12, 16, 32 */
    uint32_t sola_lettura;
} MountInfo;

/* Esito dell'installazione dell'avvio (per sys_bootinstall) */
typedef struct {
    uint32_t s2_lba, s2_cnt;
    uint32_t k_lba,  k_cnt;     /* primo intervallo, e settori TOTALI */
    uint32_t k_next;            /* in quanti intervalli e' spezzato il kernel */
    uint32_t disco;
    uint32_t voce;
} BootInstallInfo;

/* =============================================================================
 * Tabella delle partizioni PROPOSTA (per sys_partwrite)
 *
 * Si passano sempre tutti e quattro gli SLOT delle primarie, anche quelli
 * liberi (tipo = 0). Una tabella e' un oggetto unico: consegnarla una
 * voce alla volta produrrebbe stati intermedi in cui le partizioni si
 * sovrappongono, e il kernel non avrebbe modo di validare l'insieme.
 *
 * Le partizioni LOGICHE non si toccano da qui: il kernel rifiuta la
 * proposta se sposta o rimuove l'estesa che le contiene (vedi mbr.h).
 *
 * `problemi` e' un campo di USCITA: quando la chiamata rifiuta con
 * -EINVAL ci trovi la maschera PT_PROB_* di kernel/include/mbr.h, cioe'
 * QUALE controllo non e' passato. Un rifiuto senza quel dettaglio
 * lascerebbe l'utente a indovinare cosa c'e' di sbagliato in una tabella
 * che a occhio sembra sensata.
 * ============================================================================= */
#define PARTWRITE_MAX_VOCI  4

typedef struct {
    uint32_t attiva;                    /* 0x00, oppure 0x80 = avviabile */
    uint32_t tipo;                      /* byte di tipo MBR; 0 = slot libero */
    uint32_t inizio_lo,  inizio_hi;     /* LBA assoluto del primo settore */
    uint32_t settori_lo, settori_hi;    /* lunghezza in settori */
} PartVoce;

typedef struct {
    uint32_t problemi;                  /* USCITA: maschera PT_PROB_* */
    PartVoce voce[PARTWRITE_MAX_VOCI];  /* voce[i] = slot i+1 */
} PartTabella;

/* =============================================================================
 * Accesso ai settori grezzi di una partizione (sys_blkread / sys_blkwrite)
 *
 * Serve a /bin/mkfs: un formattatore scrive strutture — BPB, tabelle FAT,
 * directory radice — che nessun filesystem montato sa produrre, perche' il
 * filesystem e' proprio cio' che sta creando.
 *
 * PERCHE' QUI LA CONCLUSIONE E' OPPOSTA A QUELLA DI bootinst.c. Li' la
 * logica sta nel kernel perche' l'installatore scrive FUORI da ogni
 * filesystem, nel settore 0, dove un errore rende irraggiungibile un disco
 * intero. Un formattatore invece scrive solo DENTRO una partizione, cioe'
 * dentro una finestra che il livello a blocchi fa gia' rispettare: non
 * c'e' niente da proteggere che blk_write() non protegga.
 *
 * Le quattro condizioni, e cosa impedisce ognuna:
 *
 *   solo BLK_TIPO_PART   il disco intero e il floppy non sono nominabili.
 *                        E' cio' che rende il settore 0 — la tabella delle
 *                        partizioni — IRRAGGIUNGIBILE da userspace: non
 *                        esiste un dispositivo che lo contenga e sia
 *                        accettato qui.
 *   non in uso           una partizione montata ha una cache write-back
 *                        sopra (vedi fat.c): scriverci sotto significa che
 *                        il primo fat_sync() ripristina i vecchi settori
 *                        sopra i nuovi. In lettura darebbe dati che non
 *                        corrispondono a quelli che il filesystem crede
 *                        di avere.
 *   non in sola lettura  lo stesso vincolo dei montaggi.
 *   n <= BLKIO_MAX_SETT  limita il lavoro per chiamata. Il kernel copia un
 *                        settore per volta con un buffer di 512 byte, non
 *                        n settori insieme: il costo sullo stack kernel non
 *                        cresce col numero richiesto.
 *
 * ebx = nome*  ("hd0p1")   ecx = lba RELATIVO   edx = n settori
 * esi = buf*   (n * 512 byte)
 *
 * Ritorna il numero di settori trasferiti, o un errno negativo.
 * ============================================================================= */
#define BLKIO_MAX_SETT      64      /* 32 KB per chiamata */

/* =============================================================================
 * Struttura parametri mmap (passata come puntatore in EBX)
 * ============================================================================= */
typedef struct {
    uint32_t    addr;
    uint32_t    length;
    uint32_t    prot;
    uint32_t    flags;
    int32_t     fd;
    uint32_t    offset;
} MmapParams;

/* =============================================================================
 * Tipo handler syscall
 * Ogni syscall riceve l'InterruptFrame e ritorna int32_t
 * (valore positivo = successo, negativo = errore)
 * ============================================================================= */
typedef int32_t (*SyscallFn)(InterruptFrame *frame);

/* =============================================================================
 * Interfaccia pubblica
 * ============================================================================= */
void    syscall_init(void);
void    syscall_handler(InterruptFrame *frame);

/* Implementazioni singole syscall (definite in syscall_impl.c) */
int32_t sys_exit(InterruptFrame *f);
int32_t sys_fork(InterruptFrame *f);
int32_t sys_spawn(InterruptFrame *f);
/* A program started by the kernel itself, with arguments (@RDBOOT step 3):
 * ready to run, child of the caller, on `console`. NULL if it does not load.
 * kernel/syscall/syscall_impl.c. */
struct Process;
struct Process *spawn_dal_kernel(const char *path, const char *const *argv,
                                 uint32_t argc, uint32_t console);
int32_t sys_read(InterruptFrame *f);
int32_t sys_write(InterruptFrame *f);
int32_t sys_open(InterruptFrame *f);
int32_t sys_close(InterruptFrame *f);
int32_t sys_dup(InterruptFrame *f);
int32_t sys_pipe(InterruptFrame *f);
int32_t sys_rename(InterruptFrame *f);
int32_t sys_dup2(InterruptFrame *f);
int32_t sys_fcntl(InterruptFrame *f);
int32_t sys_waitpid(InterruptFrame *f);
int32_t sys_thread_crea(InterruptFrame *f);
int32_t sys_thread_esci(InterruptFrame *f);
int32_t sys_thread_attendi(InterruptFrame *f);
int32_t sys_attesa_dormi(InterruptFrame *f);
int32_t sys_attesa_sveglia(InterruptFrame *f);
int32_t sys_thread_ferma(InterruptFrame *f);
int32_t sys_thread_fermarsi(InterruptFrame *f);
int32_t sys_thread_stacca(InterruptFrame *f);
int32_t sys_thread_pila(InterruptFrame *f);
int32_t sys_proc_gruppo(InterruptFrame *f);
int32_t sys_getpid(InterruptFrame *f);
int32_t sys_getppid(InterruptFrame *f);
int32_t sys_mmap(InterruptFrame *f);
int32_t sys_mprotect(InterruptFrame *f);
int32_t sys_seg_azione(InterruptFrame *f);      /* kernel/sched/segnali.c */
int32_t sys_seg_maschera(InterruptFrame *f);
int32_t sys_seg_ritorno(InterruptFrame *f);
int32_t sys_seg_pila(InterruptFrame *f);
int32_t sys_seg_manda(InterruptFrame *f);
int32_t sys_seg_attendi(InterruptFrame *f);
int32_t sys_seg_sospendi(InterruptFrame *f);
/* (0.373) the mask of one wait, for ppoll: see kernel/sched/segnali.c */
struct Process;
int     segnali_maschera_metti(struct Process *self, uint32_t maschera);
void    segnali_maschera_togli(struct Process *self);
/* The two ways in: a fault in ring 3 (1 = the handler will run, 0 = kill as
 * before) and the pending signals on the way out of a syscall. */
int     segnali_fault(InterruptFrame *f, int sig, int32_t codice, uint32_t indirizzo);
void    segnali_consegna(InterruptFrame *f);
/* SIGTERM to every program but drivers and init before the machine goes off,
 * then up to `ms` for them to end; how many did not (sys_reboot, 0.279). */
int     segnali_arresto(uint32_t ms);
void    segnali_figlio_finito(uint32_t ppid);   /* SIGCHLD (0.313), interrupts off */
int32_t sys_munmap(InterruptFrame *f);
int32_t sys_ioctl(InterruptFrame *f);
int32_t sys_exec(InterruptFrame *f);
int32_t sys_sched_yield(InterruptFrame *f);
int32_t sys_sleep(InterruptFrame *f);
int32_t sys_dormi(InterruptFrame *f);
int32_t sys_sbrk(InterruptFrame *f);
int32_t sys_getcwd(InterruptFrame *f);
int32_t sys_chdir(InterruptFrame *f);
int32_t sys_stat(InterruptFrame *f);
int32_t sys_fstat(InterruptFrame *f);
int32_t sys_fuso(InterruptFrame *f);
int32_t sys_fuso_set(InterruptFrame *f);
int32_t sys_stat_vecchia(InterruptFrame *f);
int32_t sys_ftruncate(InterruptFrame *f);
int32_t sys_lseek(InterruptFrame *f);
int32_t sys_pread(InterruptFrame *f);
int32_t sys_llseek(InterruptFrame *f);
int32_t sys_pread64(InterruptFrame *f);
int32_t sys_pwrite64(InterruptFrame *f);
int32_t sys_ftruncate64(InterruptFrame *f);
int32_t sys_truncate64(InterruptFrame *f);
int32_t sys_pwrite(InterruptFrame *f);
int32_t sys_readdir(InterruptFrame *f);
int32_t sys_getenv(InterruptFrame *f);
int32_t sys_mkdir(InterruptFrame *f);
int32_t sys_rmdir(InterruptFrame *f);
int32_t sys_unlink(InterruptFrame *f);
int32_t sys_version(InterruptFrame *f);
int32_t sys_uptime(InterruptFrame *f);
int32_t sys_console_pronto(InterruptFrame *f);
int32_t sys_meminfo(InterruptFrame *f);
int32_t sys_cpu_info(InterruptFrame *f);
int32_t sys_klog(InterruptFrame *f);
int32_t sys_ahci_passa(InterruptFrame *f);
int32_t sys_guardia(InterruptFrame *f);
int32_t sys_cpufreq(InterruptFrame *f);
int32_t sys_cpu_affinita(InterruptFrame *f);
int32_t sys_irq_fronti(InterruptFrame *f);
int32_t sys_attivita(InterruptFrame *f);
int32_t sys_sync(InterruptFrame *f);
int32_t sys_smp_lavora(InterruptFrame *f);
int32_t sys_procinfo(InterruptFrame *f);
int32_t sys_proc_uso(InterruptFrame *f);
int32_t sys_diskinfo(InterruptFrame *f);
int32_t sys_blkinfo(InterruptFrame *f);
int32_t sys_mount(InterruptFrame *f);
int32_t sys_umount(InterruptFrame *f);
int32_t sys_mountinfo(InterruptFrame *f);
int32_t sys_bootinstall(InterruptFrame *f);
int32_t sys_partwrite(InterruptFrame *f);
int32_t sys_blkread(InterruptFrame *f);
int32_t sys_blkwrite(InterruptFrame *f);
int32_t sys_truncate(InterruptFrame *f);
int32_t sys_reboot(InterruptFrame *f);
int32_t sys_ipc_send(InterruptFrame *f);
int32_t sys_blk_offri(InterruptFrame *f);
int32_t sys_blk_attendi(InterruptFrame *f);
int32_t sys_blk_risposta(InterruptFrame *f);
int32_t sys_blk_scansiona(InterruptFrame *f);
int32_t sys_blk_espelli(InterruptFrame *f);
int32_t sys_ipc_recv(InterruptFrame *f);
int32_t sys_ipc_recv_tmo(InterruptFrame *f);
int32_t sys_ipc_recv_seg(InterruptFrame *f);
int32_t sys_ipc_recv_chi(InterruptFrame *f);
int32_t sys_ipc_filtro(InterruptFrame *f);
int32_t sys_console_utente(InterruptFrame *f);
int32_t sys_fchown(InterruptFrame *f);
int32_t sys_fchmod(InterruptFrame *f);
int32_t sys_socketpair(InterruptFrame *f);
int32_t sys_unix_manda(InterruptFrame *f);
int32_t sys_unix_ricevi(InterruptFrame *f);
int32_t sys_shmfd_crea(InterruptFrame *f);
int32_t sys_time(InterruptFrame *f);
int32_t sys_time_set(InterruptFrame *f);
int32_t sys_console_switch(InterruptFrame *f);
int32_t sys_console_write(InterruptFrame *f);
int32_t sys_console_info(InterruptFrame *f);
int32_t sys_console_testo(InterruptFrame *f);
int32_t sys_console_registro(InterruptFrame *f);
int32_t sys_console_setfg(InterruptFrame *f);
int32_t sys_console_grafica(InterruptFrame *f);
int32_t sys_fd_riserva(InterruptFrame *f);
int32_t sys_fd_limite(InterruptFrame *f);
int32_t sys_flock(InterruptFrame *f);       /* 329-331, 0.409 */
int32_t sys_vleggi(InterruptFrame *f);
int32_t sys_vscrivi(InterruptFrame *f);
int32_t sys_fsync(InterruptFrame *f);
int32_t sys_statfs(InterruptFrame *f);     /* voce 131 */
int32_t sys_tempi(InterruptFrame *f);      /* 0.373 */
int32_t sys_ppoll(InterruptFrame *f);      /* 0.373 */
int32_t sys_attesa_dormi_comune(InterruptFrame *f);    /* 0.373 */
int32_t sys_attesa_sveglia_comune(InterruptFrame *f);  /* 0.373 */
int32_t sys_inotify_crea(InterruptFrame *f);           /* 0.373 */
int32_t sys_inotify_guarda(InterruptFrame *f);         /* 0.373 */
int32_t sys_inotify_togli(InterruptFrame *f);          /* 0.373 */
int32_t sys_priorita(InterruptFrame *f);               /* 0.377 */
int32_t sys_logo(InterruptFrame *f);                   /* 0.378 */
int32_t sys_unix_presa(InterruptFrame *f);             /* 0.382 */
int32_t sys_traccia(InterruptFrame *f);                /* 0.382 */
int32_t sys_collegamento(InterruptFrame *f);           /* 0.382 */
int32_t sys_eventfd(InterruptFrame *f);                /* 0.386 */
int32_t sys_console_ctrlc(InterruptFrame *f);
int32_t sys_ipc_register(InterruptFrame *f);
int32_t sys_ipc_lookup(InterruptFrame *f);
int32_t sys_irq_bind(InterruptFrame *f);
int32_t sys_poll(InterruptFrame *f);
int32_t sys_modo_testo(InterruptFrame *f);
int32_t sys_video_info(InterruptFrame *f);
int32_t sys_video_modi(InterruptFrame *f);
int32_t sys_video_scheda(InterruptFrame *f);
int32_t sys_video_cambia(InterruptFrame *f);
int32_t sys_video_avvio(InterruptFrame *f);
int32_t sys_bios_bassa(InterruptFrame *f);
int32_t sys_monotono(InterruptFrame *f);
int32_t sys_tcb(InterruptFrame *f);
int32_t sys_blocca(InterruptFrame *f);
int32_t sys_statat(InterruptFrame *f);       /* 0.395, D57 */
int32_t sys_getdents64(InterruptFrame *f);   /* 0.395, D57 */
int32_t sys_chroot(InterruptFrame *f);       /* 0.397, vsftpd */
int32_t sys_access(InterruptFrame *f);       /* 0.397, vsftpd */
int32_t sys_setresuid(InterruptFrame *f);    /* 0.397, POSIX's three ids */
int32_t sys_getresuid(InterruptFrame *f);
int32_t sys_setresgid(InterruptFrame *f);
int32_t sys_getresgid(InterruptFrame *f);
int32_t sys_setgroups(InterruptFrame *f);
int32_t sys_getgroups(InterruptFrame *f);
int32_t sys_biglietto(InterruptFrame *f);    /* 0.397, sockets over SCM_RIGHTS */
int32_t sys_modulo(InterruptFrame *f);
int32_t sys_log(InterruptFrame *f);
int32_t sys_interrompi(InterruptFrame *f);
int32_t sys_pty_apri(InterruptFrame *f);
int32_t sys_pty_ctl(InterruptFrame *f);
int32_t sys_statperm(InterruptFrame *f);
int32_t sys_su(InterruptFrame *f);
int32_t sys_fb_map(InterruptFrame *f);
int32_t sys_getuid(InterruptFrame *f);
int32_t sys_proc_uid(InterruptFrame *f);
int32_t sys_extaskbar(InterruptFrame *f);
int32_t sys_setuid(InterruptFrame *f);
int32_t sys_chown(InterruptFrame *f);
int32_t sys_chmod(InterruptFrame *f);
int32_t sys_shm_apri(InterruptFrame *f);
int32_t sys_shm_chiudi(InterruptFrame *f);
/* Gli stessi, col lucchetto dello spazio del gruppo (syscall_impl.c, 0.230). */
int32_t sys_mmap_gruppo(InterruptFrame *f);
int32_t sys_munmap_gruppo(InterruptFrame *f);
int32_t sys_msync_gruppo(InterruptFrame *f);                 /* 0.388 */
int32_t sys_tempo_cpu(InterruptFrame *f);                    /* 0.388 */
int32_t sys_scarta_gruppo(InterruptFrame *f);                /* 0.388 */
int32_t sys_residenti_gruppo(InterruptFrame *f);             /* 0.388 */
int32_t sys_mknod(InterruptFrame *f);                        /* 0.388 */
int32_t sys_xattr(InterruptFrame *f);                        /* 0.388 */
int32_t sys_umask(InterruptFrame *f);                        /* 0.388 */
int32_t sys_seg_coda(InterruptFrame *f);                     /* 0.388 */
int32_t sys_seg_attendi_info(InterruptFrame *f);             /* 0.388 */
int32_t sys_timer(InterruptFrame *f);                        /* 0.388 */
int32_t sys_attendi_unix(InterruptFrame *f);                 /* 0.388, D44 */
int32_t sys_sbrk_gruppo(InterruptFrame *f);
int32_t sys_shm_apri_gruppo(InterruptFrame *f);
int32_t sys_shm_chiudi_gruppo(InterruptFrame *f);
int32_t sys_dma_alloc_gruppo(InterruptFrame *f);
int32_t sys_fb_map_gruppo(InterruptFrame *f);
int32_t sys_mmio_map_gruppo(InterruptFrame *f);
int32_t sys_mmio_map64_gruppo(InterruptFrame *f);
int32_t sys_ioport_bind(InterruptFrame *f);
int32_t sys_ioport_in(InterruptFrame *f);
int32_t sys_ioport_out(InterruptFrame *f);
int32_t sys_ioport_in16(InterruptFrame *f);
int32_t sys_ioport_out16(InterruptFrame *f);
int32_t sys_ioport_in32(InterruptFrame *f);
int32_t sys_ioport_out32(InterruptFrame *f);
int32_t sys_ioport_diretto(InterruptFrame *f);   /* 267, 0.324 */
int32_t sys_irq_done(InterruptFrame *f);
int32_t sys_irq_unbind(InterruptFrame *f);
int32_t sys_fdprova(InterruptFrame *f);
int32_t sys_kbprova(InterruptFrame *f);
int32_t sys_dma_alloc(InterruptFrame *f);
int32_t sys_mmio_map(InterruptFrame *f);
int32_t sys_random(InterruptFrame *f);

/* =============================================================================
 * SYS_SPAWN — il blocco EXTRA (ambiente e redirezioni)
 *
 * PERCHE' UN BLOCCO E NON DUE ARGOMENTI IN PIU'. La forma storica della
 * syscall e' spawn(percorso, argc, argv) e ci sono in giro programmi —
 * compresi quelli gia' installati su un disco — che la chiamano con tre
 * registri soli. ESI ed EDI, per loro, contengono spazzatura: leggerli
 * come puntatori significherebbe che un binario vecchio, il giorno che
 * lo si esegue su un kernel nuovo, apre file a caso o non parte.
 *
 * Percio' l'estensione passa da UN puntatore in ESI a una struttura che
 * comincia con una parola magica. Se ESI non e' leggibile o la magia non
 * combacia, il kernel fa finta che non ci sia: la vecchia forma continua
 * a funzionare esattamente come prima, e la probabilita' che spazzatura
 * casuale sia insieme un puntatore valido e la magia giusta e' quella di
 * indovinare 32 bit.
 *
 * ! E LA STESSA PROMESSA VALE FRA UNA FORMA DEL BLOCCO E L'ALTRA, dal 24
 * agosto 2026. La magia non dice «capisco» o «non capisco»: dice QUALE FORMA,
 * e il kernel le conosce tutte quelle che sono state pubblicate. Legge tanti
 * byte quanti ne dichiara quella magia, azzera i campi che in quella forma non
 * esistevano e spegne i bit di `flag` che allora non volevano dire niente.
 *
 * Senza, «magia sconosciuta» vuol dire «blocco ignorato», cioe' un programma
 * che parte SENZA redirezioni e SENZA ambiente, in silenzio — e i programmi
 * gia' costruiti sono quelli del CD degli strumenti, `gcc` compreso, che
 * redirige l'uscita di cc1 su un file temporaneo. L'elenco delle forme sta in
 * lib/include/spawn_abi.h; la prova che continuano a funzionare sta in
 * /bin/libctest, e manda al kernel la forma del 14 agosto.
 *
 * L'AMBIENTE si eredita per copia, come argv: le stringhe finiscono sullo
 * stack del figlio. Non c'e' un ambiente "del sistema" che i processi
 * condividono — quello di /boot/kernel.cfg resta consultabile con
 * SYS_GETENV ed e' il ripiego di getenv() per le chiavi che il padre non
 * ha passato.
 *
 * LE REDIREZIONI sono per PERCORSO e non per descrittore aperto, ed e' una
 * scelta: passare un fd del padre vorrebbe dire due processi sullo stesso
 * handle VFS, cioe' un conteggio di riferimenti che oggi non c'e' e una
 * chiusura che sfila il file da sotto i piedi all'altro. Il figlio apre
 * il proprio. Basta a `gcc`, che redirige l'uscita di cc1 su un file
 * temporaneo; non basta alle pipe, che infatti non ci sono ancora.
 * ============================================================================= */
/* ! LA STRUTTURA STA IN UN FILE SOLO dal 17 agosto 2026. Ne esistevano
 * quattro copie e una e' rimasta indietro: la shell ha perso redirezioni e
 * ambiente per tre giorni, in silenzio. Vedi lib/include/spawn_abi.h, che
 * spiega per esteso com'e' andata. */
#include "spawn_abi.h"

/* Verifica indirizzo utente (evita accessi kernel da ring3) */
/* Every page is touched (kernel/syscall/utente.c): 1 = the kernel can read
 * it all, 0 = -EFAULT. _scrivi: it can write it too - for what a call fills.
 * _zona: only the range, for memory a call maps, frees or keeps for later. */
int     syscall_verify_ptr(const void *ptr, uintptr_t size);
int     syscall_verify_scrivi(void *ptr, uintptr_t size);
int     syscall_verify_zona(const void *ptr, uintptr_t size);
int     syscall_verify_str(const char *str, uint32_t max_len);

#endif /* SYSCALL_H */
