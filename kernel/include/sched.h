/* =============================================================================
 * kernel/include/sched.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * ============================================================================= */

#ifndef SCHED_H
#define SCHED_H

#include "filecache.h"     /* FcChiave */
#include "kernel.h"
#include "paging.h"
#include "fpu.h"    /* FPU_STATE_SIZE: il PCB porta lo stato del coprocessore */
#include "vfs.h"    /* VFS_PATH_MAX: il PCB porta la directory corrente.
                     * Nessun ciclo: vfs.h non include sched.h. */

/* =============================================================================
 * IPC — message passing kernel-mediato
 *
 * Ogni processo ha una mailbox a dimensione fissa nel proprio PCB. Il
 * kernel copia i messaggi da mittente a destinatario durante la syscall
 * SYS_IPC_SEND — nessun driver o programma accede mai alla memoria di
 * un altro processo direttamente. Definita qui (non in ipc.h) per
 * evitare un include circolare con Process, che contiene la mailbox.
 * ============================================================================= */
/* =============================================================================
 * ! 1536 E NON 512: UN FRAME ETHERNET NON SI PUO' SPEZZARE A META'
 *
 * Fino ad agosto 2026 il limite era 512 byte, scelto perché copre un
 * settore FAT12. Un frame Ethernet arriva a 1514 byte (1500 di payload +
 * 14 di intestazione), e un driver di rete deve poterlo consegnare
 * INTERO: quello che entra dal cavo lo decide chi sta dall'altra parte,
 * non noi.
 *
 * L'alternativa era spezzare i frame in quattro messaggi con un numero
 * di sequenza. Sarebbe stato più economico in RAM e molto peggio in
 * tutto il resto: la mailbox è profonda 4, quindi un frame solo la
 * riempirebbe, e basterebbe un secondo mittente che si intromette per
 * lasciare mezzo frame in attesa di un pezzo che non arriva mai. La
 * logica di riassemblaggio finirebbe in ogni client del driver di rete —
 * cioè scritta più volte, e ogni volta in modo un po' diverso.
 *
 * IL COSTO, DETTO PER INTERO: la mailbox sta dentro il PCB, quindi
 * 64 processi x 4 messaggi x 1536 byte = 384 KB di BSS del kernel,
 * contro i 128 di prima. Sono 256 KB in più, azzerati all'avvio e mai
 * scritti su disco (il BSS non sta in kernel.bin).
 *
 * E NON LO PAGA LO SPAZIO UTENTE: sys_ipc_recv copia nella IpcMessage
 * del chiamante SOLO i tre campi di intestazione, mai l'array. La copia
 * userspace della struttura (lib/include/libc.h) è infatti di 12 byte
 * e non ha nessun data[] — vedi il commento lì.
 * ============================================================================= */
#define IPC_MSG_MAX_DATA    1536    /* payload max — copre un frame Ethernet */
/* ! THE MAILBOX GROWS (kernel 0.356, voce 111): the first IPC_CASELLA_INIZIO
 * slots are in the PCB, as before, so a program that only gets answers costs
 * nothing more. When a sender finds it full, ipc_send doubles it with kmalloc,
 * up to `ipccoda` in kernel.cfg or 1/1024 of the RAM per mailbox, and all the
 * grown mailboxes together stay under 1/16 of the RAM: past that the sender
 * waits in line as it always did. The names table grows the same way
 * (kernel/ipc/ipc.c), one name per 4 KB of RAM at most. */
#define IPC_CASELLA_INIZIO  4       /* slots in the PCB */
#define IPC_NAME_LEN        16      /* nome servizio, es. "tty", "floppy" */

typedef struct IpcMessage {
    uint32_t sender_pid;
    /* ! `tipo` e non `type`: la copia di questa struttura in
     * lib/include/libc.h ha dovuto cambiare nome perche' `type` e' una
     * parola che il codice di terzi definisce come macro (openlibm lo fa),
     * e un header pubblico non puo' permetterselo. Le due copie devono
     * restare identiche — e' la convenzione di questo progetto — quindi il
     * nome cambia anche qui, dove non servirebbe. Vedi il commento esteso
     * in libc.h. */
    uint32_t tipo;                  /* significato definito dal servizio */
    uint32_t len;                   /* byte validi in data[] */
    /* ! WHO SENT IT, STAMPED BY THE KERNEL WHEN IT WAS SENT (0.356, voce
     * 111). Before, a driver had only the PID, and asking its uid was a
     * second call: in between the PID could die and be given to someone
     * else. These two are kernel-only: the user's IpcMessage (libc.h) stays
     * the three fields it always was, SYS_IPC_RECV_CHI hands them out in an
     * IpcChi. 0 and 0 for the kernel's IRQ notices. */
    uint32_t sender_uid;
    uint32_t sender_gid;
    uint8_t  data[IPC_MSG_MAX_DATA];
} IpcMessage;

/* =============================================================================
 * Costanti scheduler
 * ============================================================================= */
/* ! 128 DAL 28 SETTEMBRE 2026 (Exilla): un browser vero tiene una trentina di
 * fili, e con 64 posti in tutto un programma solo si sarebbe mangiato mezzo
 * sistema. Costa BSS del kernel (circa 12 KB di PCB per posto) e, solo per chi
 * esiste davvero, 128 KB di stack kernel sotto la soglia bassa di kernel.h. */
/* 192 dal kernel 0.231: ogni filo e' un posto, e un Firefox ne vuole un
 * centinaio. Un posto costa circa 12,7 KB di BSS del kernel. */
/* THE PROCESS TABLE GROWS (kernel 0.282). MAX_PROCESSES is gone: the user's
 * rule (28 October 2026) is that processes, threads and connections are
 * limited only by the hardware and by a server's configuration. The PCBs
 * live in blocks of PROC_BLOCCO allocated by pcb_alloc when every slot is
 * taken; g_proc_blocchi, the directory of the blocks, is sized once by
 * sched_init for g_proc_max and never moves, so PROC_POSTO(i) is valid for
 * every i < g_proc_posti without a lock. A block, once there, stays: a slot
 * is reused, never freed (the scans of the table read it with interrupts on).
 *
 * g_proc_max is the hardware ceiling: every process and thread has a 128 KB
 * kernel stack in the kernel zone below USER_SPACE_BASE (64 MB), so neither
 * the RAM nor that zone can hold more than RAM / KERNEL_STACK_SIZE or
 * USER_SPACE_BASE / KERNEL_STACK_SIZE. `procmax` in kernel.cfg can set a lower
 * one for a server (proc_tetto). */
#define PROC_BLOCCO         8       /* PCBs per block: ~100 KB, 25 pages */
extern struct Process **g_proc_blocchi;
extern uint32_t  g_proc_posti;      /* slots allocated so far */
extern uint32_t  g_proc_max;        /* hardware ceiling, from sched_init */
uint32_t         proc_tetto(void);  /* the ceiling in force: procmax or g_proc_max */
#define PROC_POSTO(i) (&g_proc_blocchi[(uint32_t)(i) / PROC_BLOCCO][(uint32_t)(i) % PROC_BLOCCO])

/* ! HOW MANY SHARED ZONES A PROCESS MAY KEEP OPEN: AS MANY AS IT WANTS
 * (kernel 0.289, voce 42). It was 20 (SHM_PER_PROC), 4 before that, and each
 * time the window server hit it first: it opens a zone PER WINDOW, the
 * desktop and the taskbar included, and with 20 the 17th window of a program
 * was refused (tools/prova_finestre.sh). The table of a process starts at
 * SHM_PROC_INIZIO slots on its first shm_apri and doubles when it is full
 * (kernel/mm/shm.c); the memory of the zones is the only limit. */
#define SHM_PROC_INIZIO     8
/* 32 e non 16 (0.150): un compilatore tiene aperti insieme il sorgente,
 * l'uscita, gli header della catena di inclusione e uno o due file
 * temporanei, e 16 e' un tetto che si tocca senza fare niente di strano.
 * Costa 16 FileDescriptor in piu' per PCB. */
/* 128 e non 32 (kernel 0.232): Firefox con una finestra vera apre caratteri,
 * database e cache insieme, e oltre il 32esimo file le aperture fallivano —
 * «unable to find a usable font». Costa 96 FileDescriptor (20 byte) in piu'
 * per PCB, circa 370 KB su 192 processi. ! FD_IPC (syscall.h, libc.h) vale
 * MAX_FD e si sposta con lui: va ricompilato chi usa poll sulla mailbox. */
/* ! NOT A LIMIT ANY MORE (kernel 0.281, 27 October 2026): the table of a
 * process grows block by block (FdTabella below) up to its limit, which
 * comes from kernel.cfg (fdmax) or from the RAM, and setrlimit moves it.
 * MAX_FD is now the size of ONE block - the first one, which every process
 * has - and the number of FD_IPC, the mailbox as a poll() source: number
 * 128 is never given to a descriptor, so programs built with FD_IPC = 128
 * keep working. */
#define MAX_FD              128     /* descriptors per block of the table */
#define FD_BLOCCO           MAX_FD
#define KERNEL_STACK_SIZE   131072  /* 128KB stack kernel per processo — RAM estesa via PMM */
/* =============================================================================
 * STACK UTENTE A CRESCITA SU FAULT (kernel 0.124)
 *
 * Prima c'era un solo USER_STACK_SIZE = 65536, e elf_load() allocava
 * quei 64 KB per INTERO a ogni processo — driver e programmi minuscoli
 * compresi — azzerandoli byte per byte. Ora si separano due concetti che
 * prima coincidevano:
 *
 *   MAX   spazio di indirizzamento RISERVATO. Non costa RAM: e' solo il
 *         confine oltre il quale lo stack non puo' crescere. Superarlo
 *         termina il processo, che e' cio' che deve succedere a una
 *         ricorsione infinita.
 *   INIT  RAM davvero IMPEGNATA al caricamento. Tutto il resto viene
 *         mappato una pagina alla volta, e solo se il programma la tocca
 *         davvero (vedi page_fault_handler in kernel/mm/paging.c).
 *
 * Il risultato e' che un programma piccolo costa 8 KB invece di 64, e che
 * il tetto puo' essere alzato senza che nessuno lo paghi: e' la ragione
 * per cui MAX e' 256 KB e non 64 come prima.
 *
 * SLACK e' il margine sotto ESP entro cui un fault viene considerato
 * crescita legittima invece che puntatore impazzito: 'pusha' scrive 32
 * byte sotto ESP prima di aggiornarlo, ed e' il caso peggiore fra le
 * istruzioni che toccano memoria sotto il puntatore di stack.
 * ============================================================================= */
/* ! 8 MB DAL 1 OTTOBRE 2026 (0.229, tappa 6 di Exilla), come Linux. Erano
 * 256 KB: bastavano ai programmi di casa, ma Gecko da' a JavaScript 512 KB di
 * pila sul filo principale (XPCJSContext.cpp), e una ricorsione profonda
 * sarebbe uscita dalla riserva — un processo ucciso invece di un
 * «too much recursion». Sono INDIRIZZI: la RAM e' solo quella toccata, e lo
 * heap perde meno di 8 MB dei suoi quasi tre giga. */
#define USER_STACK_MAX      (8u * 1024u * 1024u)  /* riservati (spazio, non RAM) */

/* =============================================================================
 * LA BANDA DEGLI STACK DEI FILI
 *
 * ! SI RISERVA ALL'AVVIO, ANCHE A CHI NON FARA' MAI UN FILO, ed e' la scelta
 * che rende tutto il resto semplice: lo spazio di indirizzamento e' gratis —
 * sono INDIRIZZI, non pagine — mentre spostare il tetto dello heap quando il
 * primo filo nasce vorrebbe dire abbassarlo sotto memoria che lo heap potrebbe
 * gia' avere preso. Meglio mezzo megabyte di indirizzi in meno per tutti che
 * un caso raro che si guasta in silenzio.
 *
 * La banda sta SOTTO il blocco TLS e la riserva dello stack principale, e lo
 * heap si ferma una pagina piu' sotto ancora (vedi elf_load).
 *
 *   heap ... heap_max | GUARDIA | banda dei fili | TLS | riserva stack | 3GB
 * ============================================================================= */
/* ! 64 KB SONO LA RISERVA, NON LA RAM: della piazzola si impegnano subito il
 * blocco TLS e USER_STACK_INIT byte di stack, e il resto arriva su richiesta
 * come per lo stack del processo (vedi proc_thread_crea e pf_cresci_stack). */
/* ! 2 MB E 64 FILI DAL 28 SETTEMBRE 2026 (tappa 1 di Exilla). 64 KB bastavano
 * ai programmi di casa; SpiderMonkey e il codice di Mozilla chiedono pile da
 * megabyte, e un browser ne fa decine. Sono INDIRIZZI: la banda passa da mezzo
 * mega a 126 MB di spazio sotto il TLS, tolti al tetto dello heap che ne ha
 * quasi tre giga. La RAM resta quella che il filo tocca davvero. */
#define FILO_STACK_SIZE     (2u * 1024u * 1024u)   /* riserva per filo */
/* ! 128 DAL 2 OTTOBRE 2026 (kernel 0.231): Firefox con una finestra vera
 * supera i 63 fili (WebRender, i glifi, i pool di Gecko) e si fermava in
 * nsThreadPool. La banda passa a 254 MB di indirizzi. */
/* ! NOT A CEILING SINCE KERNEL 0.282 (28 October 2026, the user's rule: no
 * fixed limit on threads). FILI_PRENOTATI slots are still reserved by
 * elf_load, as before; a thread past them takes the next slot further down,
 * and the heap's ceiling (heap_max) of the whole group moves down with it -
 * if the heap has not grown that far and nothing is mapped there
 * (filo_banda_allarga in sched.c). The real ceiling is the address space
 * left between the heap and the band, and the process table (proc_tetto). */
#define FILI_PRENOTATI      127     /* slots reserved at load, besides the leader */
#define FILI_BANDA          (FILI_PRENOTATI * (FILO_STACK_SIZE + 4096))
#define USER_STACK_INIT     8192    /* 8KB impegnati al caricamento */

/* =============================================================================
 * Blocco TLS — le variabili __thread di un processo
 *
 * TLS_TCB_SIZE: quanto sta SOPRA il thread pointer. L'ABI di i386 chiede
 * che a `tp + 0` ci sia un puntatore a `tp` stesso; il resto del TCB e'
 * roba della libreria dei thread, che qui non c'e'. Otto byte invece di
 * quattro per lasciare il blocco allineato a 8, che e' l'allineamento
 * naturale di un `double` in una variabile thread-local.
 *
 * TLS_MAX: un tetto dichiarato invece di un'allocazione che cresce a
 * sorpresa. 64 KB sono due ordini di grandezza sopra a cio' che usa il
 * codice reale — bfd ne dichiara una manciata di byte — e un binario che
 * ne chiede di piu' quasi certamente ha un program header sbagliato.
 * ============================================================================= */
/* ! 64 BYTES SINCE 0.393 (voce 180 J): after the self pointer the libc's own
 * words - the DTV of __tls_get_addr, the pthread descriptor, errno (lib/
 * libc.c TcbExos) - found from %gs/%fs in one read instead of walking a
 * table per thread. The libc asks SYS_TCB before using them: an older
 * kernel's 8 bytes keep the tables. Above tp: the linker's offsets (below
 * tp) do not move. */
#define TLS_TCB_SIZE        64
#define TLS_MAX             65536
/* How far below the stack pointer a legal first touch may land. ! THE 64-BIT ABI
 * GIVES EVERY LEAF FUNCTION 128 BYTES BELOW RSP (the red zone): with 32 here
 * Firefox died in bn_mul of NSS, at rsp-0x40, on a stack with room to grow. */
#ifdef __x86_64__
#define USER_STACK_SLACK    160     /* red zone + the old 32 */
#else
#define USER_STACK_SLACK    32      /* margine sotto ESP: caso peggiore pusha */
#endif
#define PROCESS_NAME_LEN    32      /* Lunghezza massima nome processo */
/* MAX_ENV_VARS/ENV_VAR_LEN gone in 0.347 (voce 35): the PCB's env table
 * was never filled nor read, 4 KB per process for nothing. The environment
 * travels with spawn/exec (envp) into the libc's environ; [env] of
 * kernel.cfg is read with cfg_getenv. */

/* Priorità scheduler */
#define PRIO_IDLE       0   /* Task idle (solo quando nessun altro è pronto) */
#define PRIO_LOW        1   /* Bassa priorità */
#define PRIO_NORMAL     2   /* Priorità normale (default) */
#define PRIO_HIGH       3   /* Alta priorità (driver critici) */
#define PRIO_RT         4   /* Real-time (non preemptible da task normali) */
#define PRIO_MAX        PRIO_RT

/* Quantum di tempo per priorità (in tick a 100Hz) */
#define QUANTUM_IDLE    1
#define QUANTUM_LOW     2
#define QUANTUM_NORMAL  4
#define QUANTUM_HIGH    8
#define QUANTUM_RT      16

/* =============================================================================
 * Stati di un processo
 * ============================================================================= */
typedef enum {
    PROC_UNUSED     = 0,    /* Slot PCB non utilizzato */
    PROC_READY      = 1,    /* Pronto per l'esecuzione */
    PROC_RUNNING    = 2,    /* In esecuzione correntemente */
    PROC_BLOCKED    = 3,    /* In attesa di un evento (I/O, sleep, ecc.) */
    PROC_ZOMBIE     = 4,    /* Terminato, aspetta wait() del parent */
    PROC_SLEEPING   = 5,    /* In sleep(n), sveglio dopo n tick */
    /* ! NASCENTE NON E' BLOCCATO, ED E' UNA DISTINZIONE CHE COSTA UN DIFETTO
     * A NON FARLA. Fra proc_create() e proc_set_ready() c'e' tutto elf_load,
     * che gira con gli interrupt ABILITATI: in quella finestra il processo ha
     * gia' un PID e un nome, ma non ha ne' entry point ne' stack utente.
     *
     * Finche' quello stato si chiamava BLOCKED, chiunque svegliasse un
     * bloccato PER PID lo faceva partire: ipc_send verso un PID appena
     * riciclato, o la scadenza di un'attesa. Il processo entrava in ring 3
     * con EIP=0 e senza stack, e il fault che ne usciva diceva
     * «page fault a 0x00000000, EIP=0x00000000, stack 0x0..0x0» — un dump che
     * non somiglia a niente, su un binario che non ha mai eseguito una sua
     * istruzione. Si e' visto accendendo la rete all'avvio da CD: pci.drv
     * moriva cosi', e piu' spesso quanto meno il log rallentava la macchina.
     *
     * Un nascente NON e' in nessuna coda e nessuna via di risveglio lo
     * conosce: l'unico modo di farlo partire e' proc_set_ready(), cioe' chi
     * l'ha creato, quando ha finito di caricarlo. */
    PROC_NASCENTE   = 6,    /* Creato, non ancora caricato: solo proc_set_ready() lo avvia */
} ProcState;

/* =============================================================================
 * Contesto CPU salvato durante il context switch
 *
 * Layout sullo stack al momento della chiamata a sched_switch():
 * (salvato da context_switch.asm via pushad + segmenti)
 * ============================================================================= */
typedef struct {
    /* Registri general-purpose (ordine pushad) */
    uint32_t edi;
    uint32_t esi;
    uint32_t ebp;
    uint32_t esp;           /* ESP al momento del context switch */
    uint32_t ebx;
    uint32_t edx;
    uint32_t ecx;
    uint32_t eax;
    /* Registri segmento */
    uint32_t ds;
    uint32_t es;
    uint32_t fs;
    uint32_t gs;
    /* EIP e EFLAGS (recuperati dallo stack interrupt) */
    uint32_t eip;
    uint32_t eflags;
    /* Selettori CS/SS */
    uint32_t cs;
    uint32_t ss;
} CpuContext;

/* =============================================================================
 * File Descriptor
 * ============================================================================= */
typedef enum {
    FD_UNUSED   = 0,
    FD_STDIN    = 1,    /* 0: standard input */
    FD_STDOUT   = 2,    /* 1: standard output */
    FD_STDERR   = 3,    /* 2: standard error */
    FD_FILE     = 4,    /* file FAT12 */
    FD_DRIVER   = 5,    /* device driver */
    /* Le due estremita' di una pipe. ! SONO DUE TIPI E NON UNO CON UN
     * FLAG: la direzione non e' un dettaglio del descrittore, e' cio' che
     * decide se una read blocca o e' un errore. Tenerle distinte fa
     * sbagliare il compilatore invece del programma. `inode` contiene
     * l'handle della pipe (vedi kernel/include/pipe.h). */
    FD_PIPE_R   = 6,    /* estremita' di LETTURA  */
    FD_PIPE_W   = 7,    /* estremita' di SCRITTURA */

    /* Le due estremita' di uno pseudo-terminale. ! ANCHE QUI SONO DUE TIPI E
     * NON UNO, e la ragione e' piu' forte che per le pipe: master e slave non
     * differiscono per la direzione ma per COSA SUCCEDE AI BYTE. Quello che si
     * scrive nel master passa dalla disciplina di linea — eco, Backspace,
     * Ctrl+C; quello che si scrive nello slave e' l'uscita di un programma e
     * non viene toccato. Un tipo solo con un flag renderebbe possibile
     * scambiarli, e lo scambio non darebbe un errore: darebbe una shell che
     * risponde all'eco di se stessa. `inode` porta l'handle del pty. */
    FD_PTY_M    = 8,    /* il capo di chi FA il terminale */
    FD_PTY_S    = 9,    /* il capo che la shell crede un terminale */

    /* /dev/null (16 October 2026): reading gives end of file at once,
     * writing takes everything and keeps nothing. Ported programs open it all
     * the time - Rust's std::process does for every stream it is told to
     * ignore, and output()/status() ignore stdin - and on EX-OS /dev is the
     * drivers' directory on the disk, so open() failed (read-only on a CD).
     * No state, nothing to count: copied to a child as it is. */
    FD_NULL     = 10,

    /* ! A NUMBER THAT BELONGS TO A SERVICE, not to the kernel (0.281, 27
     * October 2026): a socket of ip.drv, an epoll set, a shared memory zone
     * from shm_open. The libc keeps what it is (its own tables, indexed by
     * this number) and talks to the service; the kernel only keeps the
     * number taken, so that files, pipes and sockets share ONE numbering
     * with the lowest free first, as POSIX wants - until 0.280 sockets
     * lived between 1024 and 2047 because the kernel had no room for them.
     * `flags` says which kind (FD_SERV_*, syscall.h). Not inherited by a
     * spawn (its state is in the libc of the process). */
    FD_SERVIZIO = 11,

    /* ! ONE END OF A UNIX SOCKET PAIR (0.358, voce 115): socketpair(AF_UNIX,
     * SOCK_STREAM). Firefox with more processes talks over these, parent to
     * child, and passes descriptors along them. An end is TWO PIPES, one for
     * each direction: `inode` is the pipe it reads, `inode2` the one it
     * writes, and the other end has the same two the other way round. So
     * the waits, the end of data when the other side closes and EPIPE on a
     * write nobody will read are those of the pipes, already proved. A
     * kernel descriptor: inherited, dup'ed and closed like a pipe. */
    FD_UNIX     = 12,

    /* ! MEMORY THAT IS A DESCRIPTOR (0.358, voce 115): shm_open(SHM_ANON)
     * and memfd_create. `inode` is the handle of kernel/mm/shmfd.c. Counted
     * per descriptor like a pipe, so it can go to a child by fork, spawn or
     * SCM_RIGHTS and be mapped there: see kernel/include/shmfd.h. */
    FD_SHM      = 13,

    /* ! AN INOTIFY INSTANCE (0.373, voce 85: Qt's QFileSystemWatcher).
     * `inode` is the handle of kernel/fs/inotify.c, counted per descriptor
     * like FD_SHM: inherited by fork and spawn, dup'ed, passed along. */
    FD_INOTIFY  = 14,

    /* ! A UNIX SOCKET NOT CONNECTED (0.382): socket(AF_UNIX, SOCK_STREAM),
     * then bind and listen, or connect. `inode` is the handle of
     * kernel/ipc/unixnome.c, counted per descriptor like FD_INOTIFY. A
     * connect turns this descriptor into an FD_UNIX end; accept on a
     * listening one gives new FD_UNIX ends. */
    FD_UNIX_PRESA = 15,

    /* ! AN EVENTFD COUNTER (0.386, voce 160: GLib's main loop). `inode` is
     * the handle of kernel/ipc/eventfd.c, counted per descriptor like
     * FD_INOTIFY. */
    FD_EVENTFD  = 16,
    /* ! /dev/tty ON A CONSOLE (0.389, voce 173: FreeBASIC's unix layer
     * opens it at every start): the process's console both ways - read as
     * FD_STDIN, written as FD_STDOUT. On a pty /dev/tty is FD_PTY_S. */
    FD_TTY      = 17,
} FDType;

typedef struct {
    FDType      type;
    uint32_t    flags;
    uint64_t    offset;         /* Posizione corrente nel file */
    uint32_t    inode;          /* Numero cluster FAT12 o ID device */
    uint32_t    inode2;         /* FD_UNIX: the pipe this end writes into */
    void       *driver_data;    /* Dati privati del driver */
    /* ! WHO IS MOVING `offset` NOW (pid, 0 = nobody; 24 October 2026). The
     * table is the group's: every thread of a program reads and moves the
     * same position, and read = «take offset, read (sleeps on the disk), add
     * what was read». Two threads in there together read the same bytes, or
     * one lost the other's step. sys_read, sys_write and sys_lseek hold it
     * for their whole operation (fd_posizione_prendi). */
    volatile uint32_t posizione_di;
} FileDescriptor;

/* =============================================================================
 * FdTabella — the descriptors of a process, as many as it needs (0.281)
 *
 * The user's choice (27 October 2026): connections without fixed limits,
 * only those of a configuration that can be changed - like Linux, where the
 * table of a process grows when it fills (expand_files) and the ceiling is
 * RLIMIT_NOFILE. Until 0.280 it was FileDescriptor fds[128] in the PCB, and
 * a server with a thousand clients kept its sockets in the libc between
 * 1024 and 2047 because the kernel had no room for them.
 *
 * ! THE ENTRIES NEVER MOVE. The table is a directory of blocks of FD_BLOCCO
 * descriptors; growing adds blocks, and when the directory is full a bigger
 * one replaces it. A block stays where it is for the whole life of the
 * process, so a thread asleep in sys_read with a pointer to its descriptor
 * (fd_posizione_prendi) is safe while another thread opens the 10000th
 * file. And the old directory is NOT freed until the process ends: another
 * thread may have read the pointer just before the swap. It costs a few
 * pointers (the directories double, so the old ones together are smaller
 * than the new one).
 *
 * ! LIKE THE OLD fds, A THREAD USES ITS LEADER'S: `fdt` points to the
 * leader's FdTabella, and so does the limit, which is the program's.
 * ============================================================================= */
typedef struct FdIndice {
    struct FdIndice *prima;          /* the directory this one replaced */
    uint32_t         posti;          /* how many block pointers it holds */
    FileDescriptor  *blocco[];       /* posti pointers, NULL past n_blocchi */
} FdIndice;

typedef struct {
    FdIndice  *ind;
    uint32_t   n_blocchi;           /* blocks allocated: FD_BLOCCO each */
    uint32_t   libero_da;           /* no free descriptor below this */
    uint32_t   limite;              /* RLIMIT_NOFILE, soft: no fd >= limite */
    uint32_t   limite_max;          /* RLIMIT_NOFILE, hard */
    uint64_t   fsize, fsize_max;    /* RLIMIT_FSIZE, bytes (0.409); ~0 = none */
} FdTabella;

/* How many descriptor numbers the table has room for now, and one entry.
 * ! FDV DOES NOT CHECK: the index must be below FD_N(p) (every syscall
 * checks it first, and fd_assicura makes room). */
#define FD_N(p)     ((int)((p)->fdt->n_blocchi * FD_BLOCCO))
#define FDV(p, i)   ((p)->fdt->ind->blocco[(uint32_t)(i) / FD_BLOCCO][(uint32_t)(i) % FD_BLOCCO])

/* =============================================================================
 * ProcVma — un segmento dell'eseguibile, mappato su richiesta
 *
 * Quattro segmenti bastano con abbondanza: un ELF prodotto da GCC ne ha
 * due o tre (testo, dati di sola lettura, dati+BSS). Se un giorno ne
 * arrivasse uno con piu' PT_LOAD di cosi', elf_load carica in RAM tutto
 * quanto invece di mappare a meta': meglio lento che sbagliato.
 * ============================================================================= */
#define PROC_MAX_VMA    4

typedef struct {
    uint32_t vstart;    /* prima pagina del segmento (allineata) */
    uint32_t vend;      /* prima pagina DOPO il segmento (esclusa) */
    uint32_t file_off;  /* offset nel file che corrisponde a vstart */
    uint32_t file_fine; /* indirizzo virtuale dove finiscono i byte del
                         * file: da qui a vend e' BSS, cioe' solo zeri e
                         * niente da leggere */
    uint32_t pg_flags;  /* PG_PRESENT | PG_USER | eventuale PG_WRITABLE */
} ProcVma;

/* =============================================================================
 * Le finestre di porte I/O di un driver ring3
 *
 * QUANTE. Otto, e il numero viene da un conto vero, non da un tondo: il
 * driver Sound Blaster ne chiede SEI, e sono tutte necessarie —
 *
 *     0x000-0x00F   controller DMA a 8 bit
 *     0x080-0x08F   registri di pagina del DMA (l'indirizzo alto)
 *     0x0C0-0x0DF   controller DMA a 16 bit
 *     0x210-0x28F   la scheda, dovunque sia fra i sette indirizzi possibili
 *     0x330-0x333   MPU-401, la porta MIDI
 *     0x388-0x389   OPL2/OPL3, la sintesi FM
 *
 * — e nessun altro driver del sistema ne usa piu' di una. Due di scorta
 * bastano per la settima e l'ottava che nessuno ha ancora chiesto.
 * Alzarlo costa 8 byte per finestra in OGNI PCB, cioe' in memoria che i
 * processi che non sono driver — quasi tutti — non useranno mai.
 *
 * ! LE FINESTRE NON SI TOLGONO, come per SYS_DMA_ALLOC e per lo stesso
 * motivo: l'unico caso in cui servirebbe e' un driver che smette di
 * guidare l'hardware restando vivo, e quel driver non esiste. Quando il
 * processo muore muore anche il PCB, e con lui la whitelist.
 * ============================================================================= */
/* ! NO FIXED NUMBER OF WINDOWS (30 November 2026): there were 8, the 9th
 * was ENOSPC - and, worse, it stayed claimed by nobody's use (hw_rivendica
 * ran first; tools/prova_hw_proprieta.sh). Now the list grows (doubling) in
 * sys_ioport_bind and is freed at reap. */
typedef struct {
    uint32_t base;      /* prima porta della finestra */
    uint32_t count;     /* quante porte, a partire da base */
} IoFinestra;

/* =============================================================================
 * Process Control Block (PCB)
 * ============================================================================= */
/* What a pending signal carries (0.388, D29): si_code, the sender (or the
 * timer and its overruns), si_value (or SIGCHLD's status). */
typedef struct {
    int32_t  codice;
    uint32_t pid;           /* SI_TIMER: the timer id */
    uint32_t uid;           /* SI_TIMER: the overruns */
    uint32_t vuoto;         /* si_errno: seccomp's RET_DATA (D42), else 0 */
    uint64_t valore;
} SegDato;
struct SegTimer;

typedef struct Process {
    /* --- Identità --- */
    uint32_t        pid;                    /* Process ID (univoco) */
    uint32_t        ppid;                   /* Parent PID */
    /* (L11) the program's group, session and controlling terminal: valid on
     * the leader of the threads. See sessioni.h. */
    uint32_t        pgid, sid, tty;
    uint32_t        exec_fatta;             /* it called exec: setpgid is EACCES */
    uint32_t        gruppo_ultimo;          /* the group its last SPAWN_F_GRUPPO made */
    char            name[PROCESS_NAME_LEN]; /* Nome processo */

    /* --- Stato --- */
    ProcState       state;                  /* Stato corrente */
    uint32_t        priority;               /* Priorità (PRIO_*) */
    uint32_t        quantum;                /* Tick rimasti nel quantum corrente */
    uint32_t        quantum_total;          /* Quantum iniziale (per reset) */
    int32_t         exit_code;             /* Codice uscita (per wait()) */
    int32_t         stato_unix;            /* D44: the same end as Unix encodes it - code << 8,
                                            * or the signal number - for SYS_ATTENDI_UNIX */

    /* --- Contesto CPU --- */
    CpuContext      ctx;                    /* Stato registri salvato */
    vaddr_t         kernel_esp;             /* ESP kernel (per context switch) */

    /* Stato del coprocessore x87 (agosto 2026).
     *
     * Non sta in CpuContext perche' quello descrive lo stack costruito da
     * pushad/pushfd, che l'assembly di context_switch legge e scrive per
     * posizione: infilarci 108 byte vorrebbe dire rifare quei conti. Qui
     * e' un campo a se', salvato e ripristinato in C da sched_switch_to.
     *
     * Allineato a 16 byte per non dover ripensare a nulla il giorno che
     * FNSAVE lasciasse il posto a FXSAVE, che l'allineamento lo PRETENDE.
     * Vedi kernel/include/fpu.h per il guasto che tutto questo evita. */
    uint8_t         fpu_state[FPU_STATE_SIZE] ALIGNED(16);

    /* --- Stack --- */
    vaddr_t         kernel_stack_base;      /* Indirizzo base stack kernel (0.315: in the window above 4 GB at 64 bit) */
    vaddr_t         kernel_stack_top;       /* Top stack kernel */
    /* base = pagina piu' bassa ATTUALMENTE mappata; scende man mano che
     * lo stack cresce. limit = confine invalicabile della riserva: sotto
     * quello il fault non e' crescita ma esaurimento, e il processo va
     * terminato. Vedi USER_STACK_MAX/INIT sopra. */
    uint32_t        user_stack_base;        /* Indirizzo base stack utente */
    uint32_t        user_stack_top;         /* Top stack utente */
    uint32_t        user_stack_limit;       /* Confine della riserva (0 = nessuno) */
    uint8_t         pila_esegue;            /* PT_GNU_STACK asks for code on the stack, or
                                             * is missing (0.400); of the space's leader */

    /* --- Memoria --- */
    PDE            *page_directory;         /* Page Directory processo */
    uint32_t        heap_start;             /* Inizio heap utente */
    uint32_t        heap_end;               /* Fine heap utente corrente */
    /* =========================================================================
     * heap_max — IL TETTO, e perche' prima non c'era (kernel 0.156)
     *
     * heap_end cresceva finche' il PMM aveva pagine da dare: l'unico
     * limite era la RAM FISICA, non lo spazio di indirizzamento. Su una
     * macchina piccola non si notava — la memoria finiva prima — ma la
     * cosa che stava sopra lo heap non era il vuoto:
     *
     *      heap_start ... heap_end -->        <-- tls_base   riserva stack
     *      0x08xxxxxx                          ~0xBFFB....   0xBFFC0000
     *
     * ! E paging_map_page() SOVRASCRIVE una PTE gia' presente senza dire
     * niente (vedi kernel/mm/paging.c). Uno sbrk che avesse superato
     * tls_base avrebbe rimappato il blocco TLS su pagine nuove azzerate:
     * il thread pointer sarebbe diventato zero e ogni variabile __thread
     * avrebbe cominciato a leggere memoria altrui — in silenzio, senza un
     * fault, senza un log. Piu' sopra c'e' la riserva dello stack, dove il
     * danno sarebbe stato lo stesso al contrario: pagine gia' mappate dove
     * page_fault_handler si aspetta di poterle mappare lui.
     *
     * Ora il confine e' esplicito e sta nel PCB: una pagina di guardia
     * sotto il blocco TLS se c'e', sotto la riserva dello stack se non
     * c'e'. Chi lo supera si prende ENOMEM, che e' un errore che malloc()
     * sa gia' trattare.
     *
     * Vale 0 solo per un processo il cui spazio di indirizzamento non e'
     * stato preparato da elf_load: in quel caso lo heap NON si apre
     * affatto, invece di indovinare un indirizzo. Vedi sys_sbrk.
     * ========================================================================= */
    uint32_t        heap_max;               /* Tetto invalicabile dello heap */

    /* =========================================================================
     * IL THREAD POINTER — dove vivono le variabili __thread
     *
     * Vale 0 per chi non ne ha, che e' quasi tutto: un processo di EX-OS ha
     * un filo solo, quindi una variabile thread-local e' una variabile
     * globale con un nome piu' lungo. Serve al CODICE DI TERZI, che le usa
     * e le fa usare al compilatore senza chiedere il permesso — bfd
     * dichiara `static TLS bfd_error_type bfd_error` e GCC emette
     * `mov %gs:0x0, %ebx`.
     *
     * MODELLO local-exec, VARIANTE II (quella di i386):
     *
     *      indirizzi bassi                          indirizzi alti
     *      +----------------------+-------------------+
     *      |  blocco TLS (memsz)  |  TCB (64 byte)    |
     *      +----------------------+-------------------+
     *      ^ tls_base             ^ tls_tp
     *
     * `tls_tp` e' cio' che finisce nella base del descrittore GDT_TLS_SEL,
     * quindi `%gs:0` legge la prima parola del TCB — che per convenzione
     * contiene tls_tp stesso; dopo, le parole della libc (0.393). Le
     * variabili stanno a offset NEGATIVI da li', risolti da `ld` al momento
     * del link (rilocazioni R_386_TLS_LE): a runtime non c'e' niente da
     * rilocare, ed e' il motivo per cui questo modello costa cosi' poco.
     *
     * ! NON C'E' IL TLS DINAMICO. __tls_get_addr, i modelli general-dynamic
     * e local-dynamic e le variabili __thread dentro una libreria condivisa
     * NON funzionano. Servono a chi carica codice a runtime; qui i binari
     * sono statici, e il giorno che non lo fossero questo e' il punto da
     * cui ripartire.
     * ========================================================================= */
    uint32_t        tls_tp;                 /* Thread pointer (0 = nessun TLS) */
    uint32_t        tls_base;               /* Prima pagina del blocco, per il log */
    /* ! Il blocco NON si libera a mano: sta nella page directory del
     * processo, e paging_destroy_directory() se lo porta via insieme a
     * tutto il resto quando il processo viene riassorbito. */

    /* --- Segmenti caricati SU RICHIESTA dall'eseguibile ---
     *
     * Il caricatore non copia piu' i segmenti in RAM al momento dello
     * spawn: annota qui dove ciascuno vive nel file, e le pagine arrivano
     * una alla volta quando il processo le tocca (page_fault_handler ->
     * pf_carica_da_file). Un programma di cui si esegue un decimo occupa
     * un decimo della memoria, e il tempo di avvio non dipende piu' dalla
     * dimensione del binario ma da quanto ne serve subito.
     *
     * exe_handle e' l'eseguibile tenuto APERTO per tutta la vita del
     * processo: senza, non ci sarebbe da dove leggere le pagine mancanti.
     * Si chiude in proc_reap_zombie e all'inizio di un nuovo elf_load
     * (exec sostituisce l'immagine). Vale -1 per i processi che
     * un'immagine su file non ce l'hanno: idle, init, e i driver, che si
     * caricano tutti in RAM apposta (vedi elf_load_residente). */
    ProcVma         vma[PROC_MAX_VMA];
    uint32_t        n_vma;
    int             exe_handle;
    FcChiave        exe_chiave;         /* its key in filecache.c (0.371)... */
    uint8_t         exe_chiave_ok;      /* ...read at exec: faults skip the VFS */

    /* --- Zones of files mapped without writing (kernel 0.371, voce 120) ---
     * The pages come at the first touch, from filecache.c, like the
     * executable's above: the read-only pages of a .so (condivise.c) and of
     * a file mapped with mmap (omni.ja). Kept by the group's leader, a list
     * that doubles when full; each zone holds its file open. See mm/zone.c. */
    struct ProcZona *zone;
    uint32_t         n_zone, zone_posti, zone_gen;

    /* --- Pages that never go to the swap: mlock, mlockall (0.393, voce 181
     * step 1: a disk driver outside the kernel must never wait for itself to
     * bring one of its pages back). On the leader of the space, as the zones:
     * pairs [from, to) of page addresses, sorted and apart, a list that
     * doubles when full. ! NOT A PTE BIT: the three a 32-bit PTE leaves free
     * are PG_FISSA, PG_COW and PG_CONDIVISA. fork does not copy them (Linux),
     * exec and exit drop them (mm/zone.c, blocchi_via). */
    uint32_t        *blocchi;
    uint32_t         blocchi_n, blocchi_posti;
    uint32_t         blocchi_pagine;        /* pages in them: the users' limit */
    uint8_t          blocca_tutto;          /* mlockall: every page, now and later */

    /* --- Holes of the space (0.395, D64 point 2): pairs [from, to) of page
     * addresses below heap_end that munmap gave back, sorted and apart;
     * mmap without an address takes the first that fits before heap_end
     * grows. On the leader, as the zones: fork copies them, exec and exit
     * drop them (mm/zone.c). Never at or above heap_end (buchi_sotto after
     * every call of the space), so what grows heap_end never meets one. */
    uint32_t        *buchi;
    uint32_t         buchi_n, buchi_posti;

    /* --- File descriptors (0.281: a growing table, see FdTabella) --- */
    FdTabella       fdt_mia;

    /* =========================================================================
     * I FILI — un thread e' un task che CONDIVIDE lo spazio di indirizzamento
     *
     * ! LA DIFFERENZA FRA UN PROCESSO E UN FILO E' UNA SOLA RIGA: la page
     * directory. proc_create() ne alloca una nuova; proc_thread_crea() copia
     * quella di chi chiama. Tutto il resto — il PCB, lo stack kernel, il
     * quanto, lo scheduler — e' identico, ed e' il motivo per cui questa cosa
     * si puo' aggiungere senza toccare lo scheduler: per lui un filo E' un
     * task.
     *
     * ! `tgid` DICE A QUALE GRUPPO SI APPARTIENE, ed e' il pid del primo. Per
     * un processo normale tgid == pid: cosi' il codice che non sa niente di
     * fili continua a funzionare senza un solo `if`.
     *
     * ! I DESCRITTORI SI CONDIVIDONO PER PUNTATORE, e non copiandoli. Due fili
     * che aprono e chiudono file devono vedere la stessa tabella: un file
     * aperto da uno e chiuso dall'altro e' cio' che ci si aspetta. `fdt` punta
     * ai propri `fds` per un processo e a quelli del capogruppo per un filo —
     * e tutto il kernel usa `fdt`, mai `fds` direttamente.
     * ========================================================================= */
    /* ! L'IMMAGINE INIZIALE DEL BLOCCO TLS, per poterlo RIFARE a ogni filo.
     * Non si tiene una copia in memoria: si tengono le tre coordinate dentro
     * l'eseguibile, che resta aperto comunque per il caricamento su richiesta
     * (exe_handle). Rileggere qualche decina di byte da un file gia' aperto
     * costa meno che portarsi dietro una copia per tutta la vita di ogni
     * processo — e la copia sarebbe identica al file. */
    uint32_t        tls_off;        /* scostamento del PT_TLS nell'eseguibile */
    uint32_t        tls_filesz;     /* quanti byte ne sono inizializzati */
    uint32_t        tls_dim;        /* la misura del blocco, gia' allineata */

    uint32_t        tgid;           /* pid del capogruppo (== pid se non e' un filo) */
    FdTabella      *fdt;            /* la tabella VERA: propria o del capogruppo */
    uint32_t        filo_posto;     /* quale piazzola di stack occupa (0 = capogruppo) */
    /* ! UN FILO STACCATO NON LO ASPETTA NESSUNO (pthread_detach, 28 settembre
     * 2026): quando esce il suo PCB va al reaper di init invece di restare
     * zombie finche' muore il gruppo. Prima di questo un server che fa un filo
     * per connessione esauriva il pool dopo 128 connessioni. */
    uint32_t        staccato;

    /* ! DOVE STA ASPETTANDO, per l'attesa che DORME davvero (4 settembre
     * 2026). E' l'indirizzo virtuale su cui il filo si e' addormentato: chi
     * sveglia cerca proprio quel numero. Vale 0 per chi non aspetta niente.
     *
     * ! L'INDIRIZZO E' VIRTUALE E VALE DENTRO IL GRUPPO, non fra processi
     * diversi. Due processi che condividono una pagina la vedono a indirizzi
     * diversi, quindi per farli aspettare sullo stesso posto servirebbe
     * l'indirizzo FISICO — che pero' cambia se la pagina va sul disco, e un
     * risveglio perso e' un programma fermo per sempre. Dentro un gruppo di
     * fili lo spazio di indirizzamento e' lo stesso e la domanda non esiste:
     * e' li' che servono i lucchetti. */
    uint32_t        attesa_dove;
    uint32_t        fili_banda;     /* cima della banda degli stack dei fili */

    /* =========================================================================
     * LA CANCELLAZIONE ORDINATA — due numeri, e fanno due mestieri diversi
     *
     * ! `ferma` E' IL MESSAGGIO, E RESTA. Lo mette chi chiede, lo legge il
     * filo quando gli pare (SYS_THREAD_FERMARSI): nessuno lo toglie, perche'
     * una richiesta di fermarsi letta una volta vale anche la seconda. Non
     * uccide niente e non interrompe niente — dice soltanto «quando ti torna
     * comodo, smetti», ed e' il filo a decidere dove sono i punti comodi.
     *
     * ! `scuoti` E' LA SCROLLATA, E SI CONSUMA. Serve a chiudere l'unica
     * finestra che questa cosa ha: fra il momento in cui il filo guarda
     * `ferma` e quello in cui si addormenta su un'attesa. Se la richiesta
     * arriva li' in mezzo, il filo dorme DOPO aver guardato e non se ne
     * accorge piu' — la stessa corsa del risveglio perso, e la stessa cura:
     * chi chiede, se il filo non sta gia' dormendo, lascia scritto che la
     * PROSSIMA attesa non deve dormire. sys_attesa_dormi la trova a
     * interruzioni spente e torna con EINTR invece di bloccarsi.
     *
     * ! E SI CONSUMA UNA VOLTA SOLA, non e' un «non dormire mai piu'»: un
     * filo che sta uscendo ha ancora del lavoro da fare — lasciare lucchetti,
     * chiudere file — e se ogni attesa tornasse subito per sempre, quel
     * lavoro girerebbe a vuoto invece di dormire. Una scrollata basta: dopo
     * quella il filo ha guardato, e sa. */
    uint32_t        ferma;
    uint32_t        scuoti;
    /* (0.349, voce 105) inside a syscall the libc marked as a cancellation
     * point (SYS_PUNTO, syscall.h): with `ferma` up, its wait ends EINTR. Set
     * and cleared by syscall_handler around the one call. */
    uint32_t        in_punto;

    /* Console virtuale di appartenenza (0..VGA_N_CONSOLE-1).
     *
     * È il terminale del processo: dove finisce ciò che scrive su stdout
     * e da dove arriva ciò che legge da stdin. Si eredita dal padre in
     * sys_spawn, così un programma lanciato dalla shell della console 2
     * resta sulla console 2 — e continua a girare, e a scrivere sul
     * proprio schermo, anche mentre se ne guarda un'altra.
     *
     * Zero è la console di sistema, quella dei messaggi del kernel: è
     * anche il valore giusto per un processo creato prima che esistesse
     * un padre da cui ereditare. */
    uint32_t        console;

    /* =========================================================================
     * L'IDENTITA' DI CHI STA GIRANDO — uid e gid, dal 17 agosto 2026
     *
     * ! SI EREDITANO DAL PADRE, come `console` e `cwd` qui accanto, e per la
     * stessa ragione: un programma lanciato dalla shell di un utente e' quello
     * stesso utente. Senza eredita' ogni processo ripartirebbe da root, e i
     * permessi sarebbero una decorazione.
     *
     * ! uid 0 E' root, E PASSA DAPPERTUTTO. Non e' un caso particolare
     * infilato nei controlli: e' la definizione di root, e sta in UN posto
     * solo — vfs_permesso() in kernel/fs/vfs.c. Sparso nei singoli controlli
     * sarebbe la cosa piu' facile da dimenticare in uno di essi.
     *
     * ! IL PRIMO PROCESSO NASCE root, E DEVE. E' il kernel a crearlo, non c'e'
     * nessuno da cui ereditare, e da li' passa o per `login` — che scende a un
     * utente vero — o direttamente per la shell, quando si avvia da floppy o
     * da CD e l'installazione dev'essere possibile.
     * ========================================================================= */
    uint32_t        uid;
    uint32_t        gid;
    /* POSIX's other two (0.397): uid/gid above are the EFFECTIVE ids, the
     * ones every check reads; ruid/rgid the real, suid/sgid the saved. Back
     * to root only while the real or the saved one is 0: vsftpd goes in the
     * user's folder as the user and comes back (seteuid). When all three are
     * the user's there is no way up, as before. */
    uint32_t        ruid, suid;
    uint32_t        rgid, sgid;
    /* the supplementary groups (0.404), NULL = none: kernel/sched/gruppi.c */
    struct Gruppi  *gruppi;
    /* umask (0.388): the permission bits taken away from what the program
     * creates - open(O_CREAT), mkdir, mknod. The program's, so read and
     * written on the group leader (as the signal actions); inherited by
     * fork and spawn, 022 for the first process. */
    uint32_t        umask;

    /* =========================================================================
     * L'INTERRUZIONE — «smettila», detto da fuori
     *
     * ! NON E' UN SEGNALE POSIX, ED E' DICHIARATO. Non c'e' un gestore in
     * spazio utente, non c'e' una maschera, non si puo' ignorare: chi viene
     * interrotto ESCE, con codice 130 come una shell Unix riporta un Ctrl+C.
     * I segnali veri vogliono il ritorno da trap con lo stack del processo
     * riscritto per farlo saltare in un gestore e poi tornare indietro: e' un
     * sottosistema, e non e' cio' che serve per far funzionare Ctrl+C.
     *
     * ! E NON SI MUORE DOVE SI E', ma al primo posto sicuro. Ammazzare un
     * processo mentre e' dentro il kernel — con una pagina mappata a meta', un
     * lucchetto preso, un settore in volo — vuol dire lasciare quello stato li'
     * per sempre. Il flag si alza, il processo si sveglia, la sua attesa rende
     * -EINTR, e il controllo lo fa syscall_handler PRIMA di tornare in ring 3.
     * ========================================================================= */
    uint32_t        interrotto;         /* the signal it dies of, 0 = none (0.409) */

    /* =========================================================================
     * SIGNALS (kernel 0.227) — see kernel/sched/segnali.c
     *
     * The ACTIONS belong to the program, so they are read from the group
     * leader (the task whose pid is tgid) and written only there: a thread
     * that calls sigaction changes it for all of them, as POSIX says. The
     * MASK, the PENDING set and the ALTERNATE STACK belong to each thread.
     *
     * The handler addresses are not here: the libc keeps them. The kernel
     * knows only whether a signal is caught, with which flags and which
     * extra mask, and the one libc entry point that dispatches them all.
     * A PCB is zeroed at birth, so a new process starts with every signal
     * at SIG_DFL, nothing blocked and nothing pending — as after exec.
     * ========================================================================= */
    uint32_t        seg_ingresso;           /* libc dispatcher, 0 = none (leader) */
    uint32_t        seg_flag[32];           /* SEG_PRESO | SA_* per signal (leader) */
    uint32_t        seg_maschera_az[32];    /* sa_mask per signal (leader) */
    uint32_t        seg_bloccati;           /* this thread's mask */
    uint32_t        seg_pendenti;           /* raised, not delivered yet */
    uint32_t        seg_pila_base;          /* sigaltstack, 0 = none */
    uint32_t        seg_pila_dim;
    uint32_t        seg_attesi;             /* asleep in sigwait for these, 0 = not */
    uint32_t        seg_sospeso;            /* in sigsuspend: seg_salvata comes back */
    uint32_t        seg_salvata;            /*   after the handler (see segnali.c) */
    /* SIGALRM (kernel 0.317): alarm/setitimer(ITIMER_REAL), on the leader.
     * allarme_us = the tempo_us it fires at, 0 = off; allarme_passo = the
     * interval in us, 0 = once. fork does not copy it (POSIX). */
    uint64_t        allarme_us;
    uint64_t        allarme_passo;
    /* (0.388, D29) the siginfo of each pending signal (segna in segnali.c),
     * and the POSIX timers on the leader: a table that grows, freed when
     * the slot is (proc_reap), emptied by exec */
    SegDato           seg_dati[32];
    struct SegTimer  *timer;
    uint32_t          timer_posti;

/* =============================================================================
 * La directory corrente — UNA PER PROCESSO
 *
 * ! ERA UNA SOLA PER TUTTO IL SISTEMA: `static char g_cwd[]` dentro
 * kernel/syscall/syscall_impl.c. Funzionava finche' a usarla era una shell
 * sola, e sotto quella soglia il difetto non si vede — che e' esattamente
 * cio' che lo rendeva pericoloso.
 *
 * Si vede appena due processi lavorano in posti diversi, e sono casi
 * normali, non di laboratorio:
 *
 *   make -C sotto          make entra nella directory e sposta ANCHE la
 *                          shell che l'ha lanciato, e ogni altro processo
 *   ( cd altrove; ... )    un subshell che torna indietro non torna
 *                          indietro per se': muove tutti
 *   make -j2               due compilatori in directory diverse: il
 *                          secondo risolve i propri percorsi relativi
 *                          contro la directory del primo
 *
 * Il terzo e' il peggiore, perche' non da' un errore: da' un file APERTO
 * NEL POSTO SBAGLIATO. E su un sistema con piu' CPU sarebbe una corsa vera.
 *
 * ! SI EREDITA DAL PADRE, come `console` qui sopra e per la stessa ragione:
 * un programma lanciato dalla shell deve partire dalla directory in cui si
 * trovava chi l'ha lanciato, o `gcc prova.c` compilerebbe un altro file.
 *
 * ! NON E' UN CAMBIO DI ABI: il PCB e' memoria del kernel e nessun
 * programma lo vede. Costa PERCORSO_MAX byte per processo — 320 x 64
 * PCB = 20 KB in tutto, dentro un pool che il kernel ha gia'.
 *
 * ! MA I FILI DI UNO STESSO PROGRAMMA NE HANNO UNA SOLA, dal 4 settembre 2026,
 * ed e' lo stesso mestiere che fa `fdt` per i descrittori: `cwdt` punta alla
 * PROPRIA per un processo e a quella del capogruppo per un filo, e tutto il
 * kernel usa `cwdt`, mai `cwd` direttamente. Il motivo e' lo stesso che ha
 * reso la directory una per processo invece che una per sistema, letto
 * all'incontrario: due fili sono UN programma, e un `cd` fatto da uno che gli
 * altri non vedono e' la stessa sorpresa di prima, dentro un processo solo.
 * Una funzione che cambia directory, apre un file relativo e torna indietro
 * fa la cosa giusta o quella sbagliata a seconda di quale filo la esegue.
 *
 * ! E LA COPIA RESTA PER I PROCESSI, che la ereditano dal padre e poi sono
 * fatti loro: e' il puntatore a decidere, non il campo. */
    char            cwd[VFS_PATH_MAX];
    char           *cwdt;           /* la directory VERA: propria o del capogruppo */

    /* chroot (kernel 0.397, vsftpd): the real path that is "/" for this
     * program, "" = the real root. Inherited by fork and spawn, kept by exec;
     * `radicet` shared by the threads as `cwdt`. resolve_path, percorso_at,
     * the symbolic links (vfs.c) and PT_INTERP (elf.c) read it. */
    char            radice[VFS_PATH_MAX];
    char           *radicet;

    /* --- Timing --- */
    uint32_t        ticks_total;            /* Tick CPU totali consumati */
    uint64_t        ticks_fili_finiti;      /* leader: the ticks of its threads that
                                             * ended (0.388, CPU clock of the process) */
    uint32_t        sleep_until;            /* Tick di risveglio (PROC_SLEEPING) */

    /* Scadenza di un'attesa BLOCCANTE con timeout (0 = attesa senza
     * scadenza, il comportamento storico). Diversa da sleep_until, che
     * dice "svegliami e basta": qui il processo aspetta un EVENTO e la
     * scadenza è solo il limite oltre il quale rinuncia. Chi si sveglia
     * per scadenza lo scopre ricontrollando la propria condizione e
     * trovandola ancora falsa — vedi ipc_recv_timeout in kernel/ipc/ipc.c. */
    uint32_t        block_until;
    /* (0.409) the same in microseconds of tempo_us, 0 = none: set just before
     * sched_block, which clears it on the way back. See tempofine.c. */
    uint64_t        scade_us;
    struct Process *fine_succ, *fine_prec;
    uint8_t         fine_in;
    uint32_t        created_tick;           /* Tick alla creazione */

    /* --- Lista scheduler --- */
    struct Process *next;                   /* Prossimo processo nella run queue */
    struct Process *prev;                   /* Precedente nella run queue */

    /* --- IPC: mailbox kernel-mediata --- */
    IpcMessage      ipc_mailbox[IPC_CASELLA_INIZIO];
    IpcMessage     *ipc_casella;            /* grown ring (kmalloc), NULL = ipc_mailbox */
    uint32_t        ipc_posti;              /* its slots, 0 = IPC_CASELLA_INIZIO */
    uint32_t        ipc_head;               /* prossimo slot da leggere */
    uint32_t        ipc_tail;               /* prossimo slot da scrivere */
    uint32_t        ipc_count;              /* messaggi attualmente in coda */
    /* ! THE LINE IN FRONT OF A FULL MAILBOX (kernel 0.280, 26 Oct 2026).
     * Until 0.279 a sender that found the mailbox full slept 5 ms and tried
     * again: whoever retried first won, not whoever had waited longest, and
     * with a dozen MariaDB threads talking to ip.drv some lost for 10 s and
     * got EBUSY. Now the sender stands in the destination's line and the
     * receiver, freeing a slot, promises it to the oldest one (ipc_riservati)
     * and wakes it. See ipc_send in kernel/ipc/ipc.c. */
    struct Process *ipc_fila_testa;         /* who waits for room here, oldest */
    struct Process *ipc_fila_coda;          /* ... and newest */
    uint32_t        ipc_riservati;          /* slots promised to the line */
    struct Process *ipc_fila_su;            /* whose line I stand in, NULL = none */
    struct Process *ipc_fila_prima;
    struct Process *ipc_fila_dopo;
    uint32_t        ipc_fila_concesso;      /* a slot is promised to me */
    uint32_t        ipc_filtro;             /* IPC_FILTRO_*: who may send to me (0.359) */
    uint32_t        ipc_rifiuti;            /* refused sends, logged the first 3 */
    uint32_t        sc_ultima;              /* the last syscall (0x10000 = a page fault), for the
                                             * long holds of the kernel's lock (0.360) */
    /* (D42) seccomp: the filters (newest first, shared with the threads
     * and children that inherited them), the mode (0 none, 1 strict, 2
     * filter), no_new_privs, and the registers a TRAP put the Linux view
     * over (given back at that SIGSYS's sigreturn). kernel/syscall/seccomp.c */
    struct SeccompFiltro *sc_filtro;
    struct SeccompTrap   *sc_trap;
    uint8_t         sc_modo;
    uint8_t         sc_nnp;
    uint8_t         sc_rete;                /* PRESA_RETE_*: socket families a filter let through */
    uint8_t         traccia;                /* SYS_TRACCIA (0.382): 1 = the failed syscalls
                                             * on the serial line, 2 = all; children and
                                             * threads born later inherit it */
    /* I nomi dei servizi non stanno qui ma in una tabella sola del kernel
     * (kernel/ipc/ipc.c, g_nomi): un processo ne puo' tenere piu' d'uno. */

    /* --- I/O porte: whitelist kernel-mediata per driver ring3 ---
     *
     * PIU' FINESTRE, e non una sola. Fino al 1 settembre 2026 il campo era
     * uno solo — base e lunghezza — perche' un controller tipico sta tutto
     * in un intervallo contiguo: tastiera 0x60-0x64, FDC 0x3F0-0x3F7,
     * NE2000 0x300-0x31F.
     *
     * ! IL PRIMO HARDWARE CHE NON CI STA E' L'AUDIO ISA, e non e' un caso
     * particolare: una Sound Blaster suona con il DMA della scheda madre,
     * quindi il suo driver deve toccare QUATTRO isole lontane fra loro —
     * la scheda a 0x220, il controller DMA a 0x00-0x0F, i registri di
     * pagina a 0x80-0x8F, il DMA a 16 bit a 0xC0-0xDF, e la MPU-401 a
     * 0x330. Con una finestra sola l'unico modo di coprirle era chiedere
     * 0x000-0x38F, cioe' consegnare a un driver audio anche il PIC, il
     * timer, il controller di tastiera e il CMOS. Concedere mille porte
     * per usarne quaranta non e' una whitelist: e' il suo contrario.
     *
     * io_finestre_n == 0 significa nessun accesso I/O consentito.
     * ioport_bind AGGIUNGE una finestra: un driver che la chiama una
     * volta sola si comporta esattamente come prima. */
    IoFinestra     *io_finestre;        /* io_finestre_posti of them, kmalloc */
    uint32_t        io_finestre_n;
    uint32_t        io_finestre_posti;
    /* 1 = its windows are open in the TSS's I/O bitmap while it runs: `in`
     * and `out` in ring 3, no system call (SYS_IOPORT_DIRETTO, 0.324; see
     * gdt.h). Off again at every exec (elf_load). */
    uint32_t        io_diretto;
    /* 1 = the windows come from ioperm/iopl (SYS_IOPERM 310, 0.389): root's
     * ports as Linux, claimed from nobody, kept across exec and copied to
     * fork's child and new threads (ioport_eredita); a driver's claimed
     * windows never are. */
    uint32_t        io_ioperm;

    /* --- E' un driver? Il varco verso l'hardware, in un campo solo ---
     *
     * Lo mette il CARICATORE (percorso_di_driver in kernel/loader/elf.c)
     * guardando il nome dell'eseguibile: <qualcosa>.drv. Nessuna syscall lo
     * concede, quindi un programma non puo' dichiararsi driver mentre gira.
     *
     * Ci si appoggiano ioport_bind, dma_alloc e mmio_map.
     *
     * ! PRIMA IL CRITERIO ERA `io_port_count != 0`, e non era un confine:
     * ioport_bind non ha mai controllato niente, quindi qualunque programma
     * diventava «un driver» con una chiamata e un range di porte inventato.
     * E dalla parte opposta escludeva chi driver lo e' davvero: un
     * framebuffer non ha NESSUNA porta I/O, quindi il server grafico non
     * avrebbe potuto mappare i propri registri.
     *
     * ! NON E' UNA BARRIERA, e chi legge questo campo deve saperlo: senza
     * proprietari dei file, un programma puo' copiarsi in «x.drv». E' la
     * definizione di COS'E' un driver, fatta dal kernel su un fatto fissato
     * prima che il programma parta, invece che su cio' che il programma
     * dichiara di se' mentre gira. Il motivo per esteso sta su
     * percorso_di_driver(). */
    uint32_t        is_driver;

    /* --- Zone di memoria condivisa aperte da questo processo ---
     *
     * ! SERVE PERCHE' LA MORTE DEL PROCESSO NON PASSA DAL GESTORE DELLE ZONE.
     * Le PAGINE le rilascia paging_destroy_directory attraverso il PMM, che
     * conta i proprietari e non ha bisogno di sapere altro. Ma il NOME della
     * zona vive finche' un processo la tiene aperta, e per calare quel
     * conteggio bisogna sapere quali zone erano di chi e' appena morto.
     * Senza questo elenco il nome resterebbe occupato per sempre da un
     * processo che non c'e' piu'.
     *
     * `zona` e' l'indice nella tabella PIU' UNO: zero vuol dire slot libero,
     * cosi' un PCB azzerato nasce senza agganci e non serve inizializzare
     * niente in proc_create. */
    struct ShmAggancio {
        uint32_t    zona;                   /* indice+1, 0 = slot libero */
        uint32_t    virt;                   /* dove il processo la vede */
        uint32_t    pagine;
    }              *shm;                    /* kmalloc'd on the first shm_apri */
    uint32_t        shm_posti;              /* slots in shm (0 = none yet) */

    /* =========================================================================
     * spazio_occupato — IL LUCCHETTO DELLO SPAZIO DEGLI INDIRIZZI (0.230)
     *
     * Conta solo quello del CAPOGRUPPO: vedi proc_spazio_prendi in sched.c.
     * In fondo alla struttura apposta, per non spostare nessun campo che
     * qualcuno legga per scostamento.
     * 0 = free, otherwise the pid of who is inside (0xFFFFFFFF: no process).
     * ========================================================================= */
    volatile uint32_t spazio_occupato;

    /* =========================================================================
     * PIU' PROCESSORI (tappa 3 dell'SMP, 0.246). In fondo, come sopra.
     *   cpu         su quale processore sta girando; vale mentre e' RUNNING
     *   cpu_fissa   0 = dove capita; n+1 = solo sul processore n (l'ozio di
     *               ogni processore e' suo e di nessun altro)
     *   nel_kernel  1 = e' un compito del kernel (ring 0): gira solo sul
     *               processore d'avvio
     *   da_finire   qualcuno l'ha ucciso mentre girava su un ALTRO processore:
     *               non lo si puo' smontare da fuori, finisce lui alla prima
     *               uscita dal kernel. 1 = come proc_kill, 2 = come un filo
     *               che muore col suo gruppo
     * ========================================================================= */
    uint8_t  cpu;
    uint8_t  cpu_fissa;
    uint8_t  nel_kernel;
    volatile uint8_t da_finire;

    /* @EXTASKBAR (0.255): started in the background ('&', SPAWN_F_SOTTOFONDO)
     * or a child of such a process. What it writes on its console goes to
     * the collector's ring while there is one (SYS_EXTASKBAR). */
    uint8_t  sottofondo;

    /* (0.386, the user 7/12/2026: the mouse in jerks while a program loads)
     *   spinta  1 = woken after using at most half of its quantum: it
     *           waits for something (the mouse, a key, a message), so it
     *           goes before those of its level that compute, and takes the
     *           processor from them at once. Lost by using a whole quantum.
     *   cambia  1 = something woke here a process that beats this one: look
     *           again on the way back to ring 3 (sched_uscita_ring3). In
     *           the padding before in_raccolta: the layout does not move. */
    uint8_t  spinta;
    uint8_t  cambia;

    /* 1 while proc_reap_zombie is taking this PCB apart (0.288): see the
     * comment at the top of proc_reap_zombie. Taken with a compare-and-swap,
     * given back once the slot is PROC_UNUSED. */
    volatile uint32_t in_raccolta;

    /* 1 while this thread sleeps in waitpid (0.313, fork): the end of a child
     * wakes it even when it is not the thread the child names as parent (a
     * child of fork names the process, see sys_fork). In fondo, as above. */
    volatile uint8_t aspetta_figli;

    /* WHERE IT MAY RUN (0.319, voce 92): a bitmap of processor numbers (the
     * cpu_n() ones), aff_parole words of 32 bits; NULL = anywhere. kmalloc'd,
     * given back when the PCB is (proc_reap_zombie). A new process inherits
     * its creator's, less the processors reserved to someone else; a thread
     * inherits it whole. See sched_puo_qui and sys_cpu_affinita. */
    uint32_t *aff;
    uint32_t  aff_parole;

    /* VOCE 22 (0.334): a thread asleep in SYS_ATTESA_DORMI sits in one list
     * of sched.c's hash on (tgid, attesa_dove); attesa_secchio is the bucket
     * + 1, 0 = in no list. Taken out when woken, when the wait ends some
     * other way, and when the PCB is reaped. In fondo, as above. */
    struct Process *attesa_succ, *attesa_prec;
    uint32_t        attesa_secchio;
    /* (0.373) THE WAIT BETWEEN PROCESSES (sem_open, sem_init pshared): the
     * PHYSICAL address of the word, on a page shared between processes,
     * which never goes to the disk (paging_vittima skips them), so the
     * address cannot change under a sleeper. attesa_dove is then
     * ATTESA_COMUNE (1, no word can sit there). */
    paddr_t         attesa_fis;

    /* The tick it became READY at (0.386): one ready for more than
     * PRONTO_MAX ticks goes before everybody of its level, spinta or not -
     * see sched_pick_next. */
    uint32_t        pronto_dal;

    /* THE SCREEN MAPPED BY fb_map (0.392, voce 184): on the group's leader.
     * fb_va and fb_posti are the virtual pages taken for it (kept: a new
     * fb_map after a mode change maps there again when it fits), fb_mappato
     * whether they map the screen now - a pause of the graphics (SYS_CONSOLE_
     * GRAFICA 3) takes them away, so a desktop that draws while the card
     * changes mode faults instead of writing into the card's memory. */
    uintptr_t       fb_va;
    uint32_t        fb_posti;
    uint32_t        fb_mappato;

} Process;
#define ATTESA_COMUNE 1u

/* The TSS I/O bitmap of this processor for p (syscall_impl.c, 0.324). */
void ioport_mappa_per(const Process *p);
void ioport_eredita(Process *figlio, const Process *padre);   /* 0.389, ioperm */

/* Processor affinity and reservations (0.319, voce 92): sched.c. */
void     sched_aff_eredita(Process *figlio, const Process *da, int intera);
int32_t  sched_aff_leggi(uint32_t pid, uint32_t *dst, uint32_t parole);
int32_t  sched_aff_scrivi(uint32_t pid, const uint32_t *src, uint32_t parole);
int32_t  sched_riserva(uint32_t pid, uint32_t cpu);
int32_t  sched_libera(uint32_t cpu);
uint32_t sched_riserve(uint32_t *dst, uint32_t quanti);
uint32_t sched_cpu_qui(void);
int      sched_puo_su(const Process *p, uint32_t cpu);  /* /proc: may p run there? */

/* =============================================================================
 * Interfaccia scheduler
 * ============================================================================= */

/* Inizializzazione */
void     sched_init(void);
void     sched_start(void);   /* sblocca IRQ0, non ritorna — chiamare a fine boot */
int      sched_fermo(void);   /* 1 after sched_stop (acpi.c: wait on the clock) */
void     sched_stop(void);    /* congela i context switch; g_ticks continua ad avanzare */

/* Piu' processori (tappa 3 dell'SMP, sched.c). */
void     sched_battito_cpu(void);           /* il timer di un processore in piu' */
void     sched_fine_chiesta(void);          /* «da_finire», all'uscita dal kernel */
void     sched_uscita_ring3(void);          /* bkl_esci: da_finire, a kill, a better one (0.386) */
uint32_t sched_cpu_prepara(uint32_t n);     /* l'ozio del processore n: rende la sua pila */
void     sched_cpu_entra(void);             /* il processore n comincia a lavorare */
int      sched_spazio_altrove(const void *pd);
/* Is processor `cpu` running space `pd` now (its current task's directory)?
 * For the TLB shootdown (smp_tlb_spazio, 0.321): asked by the holder of the
 * kernel's lock, so no other processor is switching meanwhile. */
int      sched_spazio_su(uint32_t cpu, const void *pd);
void     sched_sul_primo(void);        /* the caller to processor 0, for good (0.320) */

/* Gestione processi */
Process *proc_create(const char *name, vaddr_t entry_point,
                     uint32_t priority, int is_kernel_task);
void     proc_set_entry(Process *proc, vaddr_t entry_point, vaddr_t user_stack_top);
/* fork (0.313): the child returns from the parent's syscall frame, with 0 */
void     proc_prepara_fork(Process *figlio, const InterruptFrame *f);

/* =============================================================================
 * THE KERNEL STACKS ARE MEASURED (kernel 0.314, voce 33 f)
 *
 * Every kernel stack is born filled with PILA_SEGNO; proc_pila_usata says how
 * many bytes from the top have ever been overwritten, i.e. the deepest the
 * kernel went on that stack (a buffer reserved and never written is not
 * seen: the measure can only be short by what was never touched). When a
 * process ends its depth goes into the maximum of the machine, with its pid
 * and name (proc_pila_massimo). /proc/pile shows that and every live stack.
 * It is the measure asked for before the 128 KB stacks leave the first
 * 64 MB: how big they must be, on the real machine, under load.
 * ============================================================================= */
#define PILA_SEGNO  0x5AC3A55Au

/* THE EXECUTABLE'S HANDLE IS TAKEN, THEN CLOSED (kernel 0.316). Up to 0.315
 * every site did `if (p->exe_handle >= 0) { vfs_close(..); p->exe_handle =
 * -1; }`, and vfs_close can sleep on the VFS lock: meanwhile the zombie sweep
 * (sched.c) found the same handle still there and closed it again. Each
 * double close took one reference from the parent, whose program shares the
 * handle with every forked child: with 4000 children the parent's own
 * reference went, and its next page from the file failed with EBADF
 * (tools/prova-fork --figli=4000). Whoever swaps -1 in owns the close. */
/* (0.317) a wait loop asks this, not proc_interrotto(): true also when a
 * caught signal without SA_RESTART is pending and not blocked, so the call
 * returns EINTR and the handler runs on the way out (POSIX). With SA_RESTART
 * the call is not interrupted and the handler runs after it. proc_interrotto
 * stays "this process must end" (syscall.c ends it there). */
int  proc_da_interrompere(void);
int  segnali_interrompono(const Process *p);
/* a signal raised by the kernel itself (the alarm), interrupts OFF */
void segnali_manda_locked(Process *p, int sig);
void segnali_manda_con_locked(Process *p, int sig, const SegDato *d);   /* 0.394, D67 */
/* the alarms that are due (the tick, interrupts OFF) */
uint64_t segnali_allarmi_guarda(uint64_t ora);     /* the next deadline, 0 = none */
void segnali_cpu_tick(Process *p);          /* 0.388: CPU-clock timers, after ticks_total++ */
void segnali_dopo_exec(Process *p);         /* 0.388: caught -> default, timers gone */
void segnali_timer_libera(Process *p);      /* 0.388: the slot goes */
void segnali_riavvia(InterruptFrame *f, uint32_t num);
/* SYS_ALLARME */
int32_t sys_allarme(InterruptFrame *frame);
#define PROC_EXE_PRENDI(p)  __atomic_exchange_n(&(p)->exe_handle, -1, __ATOMIC_SEQ_CST)
uint32_t proc_pila_usata(const Process *p);
uint32_t proc_pila_massimo(uint32_t *pid, const char **nome);
void     proc_exit(int32_t exit_code);

/* Come proc_exit, ma per un GUASTO: porta via tutto il gruppo anche se a
 * morire e' un filo, e scrive il codice di uscita sul capogruppo — che e' il
 * pid che il padre aspetta. La chiamano i gestori di eccezione e
 * l'interruzione da tastiera; un'uscita volontaria usa proc_exit. */
void     proc_esci_fatale(int32_t exit_code);
void     proc_esci_segnale(int32_t exit_code, int sig);  /* D44: a death by signal */
int      segnali_sigsys(Process *p, const SegDato *d);   /* D42: seccomp's SIGSYS (segnali.c) */
void     proc_set_ready(Process *proc);   /* BLOCKED → READY, aggiunge alla run queue */
/* (0.377, voce 143 D8) every thread of p's group to class prio (PRIO_IDLE ..
 * PRIO_HIGH), moved between the run queues; interrupts off inside */
void     proc_priorita_gruppo(Process *p, uint32_t prio);
void     proc_kill(uint32_t pid);
void     proc_reap_zombie(Process *p); /* Libera risorse zombie, segna UNUSED */

/* --- I fili ---------------------------------------------------------------
 * proc_thread_crea() rende il tid (che e' un pid) o un numero negativo.
 * `entry` e `arg` sono indirizzi utente: la partenza e il suo argomento. */
int      proc_thread_crea(uint32_t entry, uint32_t arg);
/* L'attesa che dorme: rende quanti fili sono stati svegliati. */
int      proc_attesa_sveglia(uint32_t dove, int quanti);
/* Before sched_block, with interrupts off: the thread waits on `dove` and
 * goes into its bucket (voce 22). proc_attesa_togli takes it out; nothing
 * happens if it is in none. */
void     proc_attesa_metti(Process *p, uint32_t dove);
void     proc_attesa_togli(Process *p);
/* (0.373) the same between processes, by physical address: see attesa_fis */
void     proc_attesa_metti_comune(Process *p, paddr_t fis);
int      proc_attesa_sveglia_comune(paddr_t fis, int quanti);
/* Quanti membri VIVI ha il gruppo di `tgid` (zombie esclusi). */
int      proc_gruppo_vivi(uint32_t tgid);
/* Quale filo vivo del gruppo ha `indirizzo` nella riserva del proprio stack,
 * o NULL. La usa page_fault_handler per far crescere la piazzola di un filo
 * quando a faultare e' stato qualcun altro (un puntatore passato in giro, o
 * il kernel dentro una chiamata di sistema). */
Process *proc_filo_dello_stack(uint32_t tgid, uint32_t indirizzo);
/* Termina tutti gli altri membri del gruppo: lo chiama chi esce dal processo. */
void     proc_gruppo_termina(uint32_t tgid, uint32_t risparmia_pid);
void     proc_gruppo_aspetta(uint32_t tgid);  /* voce 6: up to 2 s, returns with cli */
int      proc_spazio_vivi(const void *pd, const Process *tranne);  /* 0.321 */
void     proc_spazio_scorda(const void *pd);                       /* 0.321 */
/* The references of an address space (0.391, D59; sched.c): registered at
 * birth with its existence reference, held by whoever walks a space that is
 * not its own, destroyed by the last to let go after spazio_uccidi. */
int      spazio_registra(PDE *pd);              /* 0, or -1: no memory */
PDE     *spazio_tieni(PDE *pd);                 /* NULL: not registered */
PDE     *spazio_tieni_di(const Process *p);     /* p's, read and held at once */
void     spazio_lascia(PDE *pd);
void     spazio_uccidi(PDE *pd);                /* the existence reference, once */
/* every live space in turn, held (0.396, memfd seals): start *i at 0, each
 * call gives the next one held - spazio_lascia it - or NULL at the end */
PDE     *spazio_tieni_da(uint32_t *i);
/* CHIEDE a un filo del proprio gruppo di fermarsi: 0, oppure -ESRCH.
 * Va chiamata a interruzioni spente, come proc_attesa_sveglia. */
int      proc_filo_ferma(uint32_t tid);
int      proc_filo_stacca(uint32_t tid);

extern Process *g_init_task;  /* task reaper (PID 2), adotta gli orfani */
Process *proc_get_by_pid(uint32_t pid);
Process *proc_get_current(void);
void proc_chiudi_miei_fd(void);
Process *proc_spazio_capo(Process *p);

/* The descriptor table (0.281, see FdTabella). fd_tabella_crea gives a new
 * process its first block and the limits of the system; fd_assicura makes
 * room up to number `fd` (0, or -EMFILE past the limit, -ENOMEM); fd_libero
 * finds the lowest free number from `da` up, growing the table, and never
 * gives FD_IPC; since 0.354 it also TAKES it (FD_SERVIZIO, flags 0) with
 * interrupts off, so two threads never get the same one; fd_rilasciato is called when a descriptor becomes
 * FD_UNUSED, so that fd_libero finds it again. */
int      fd_tabella_crea(FdTabella *t);
void     fd_tabella_libera(FdTabella *t);
int      fd_assicura(Process *p, int fd);
int      fd_libero(Process *p, int da);
void     fd_rilasciato(Process *p, int fd);
uint32_t fd_limite_sistema(void);
void     proc_spazio_prendi(Process *capo);
void     proc_spazio_lascia(Process *capo);

/* Scheduler */
void     sched_tick(void);              /* Chiamato ogni IRQ0 (100Hz) */
void     sched_yield(void);             /* Cede volontariamente la CPU */
void     sched_block(ProcState reason); /* Blocca il processo corrente */
void     sched_unblock(uint32_t pid);   /* Sblocca un processo */

/* 1 se il processo corrente e' stato interrotto: lo chiamano i punti di
 * attesa dopo essersi svegliati, per rendere -EINTR invece di riaddormentarsi.
 * Vedi il campo `interrotto` in Process. */
int      proc_interrotto(void);

/* Alza il flag di interruzione su `pid` e lo sveglia. Senza controlli di
 * permesso: li fa chi la chiama da una syscall. */
int      proc_interrompi(uint32_t pid);
int      proc_interrompi_sig_locked(uint32_t pid, int sig);  /* dies of that signal (0.409) */
int      proc_interrompi_locked(uint32_t pid);  /* per chi ha gia' il cli */

/* =============================================================================
 * Processo in PRIMO PIANO su una console
 *
 * È il job control: su ogni console un solo processo per volta possiede
 * la tastiera, e gli altri — quelli lanciati con '&' — leggono da stdin
 * la fine dell'input invece di rubargli i tasti.
 *
 * Senza questa nozione il driver tastiera farebbe l'unica cosa che sa
 * fare, cioè servire l'ultimo che ha chiesto: un programma in
 * background che legge stdin sostituirebbe la shell come lettore, e la
 * shell resterebbe bloccata per sempre in attesa di una riga che nessuno
 * le consegnerà più. Il prompt sparirebbe e la console con lui.
 *
 * 0 significa "nessuno dichiarato": in quel caso legge chi vuole, che è
 * il comportamento di prima che i job esistessero — necessario perché il
 * sistema funzioni anche prima che una shell abbia detto la sua.
 * ============================================================================= */
/* a pid, or minus a group: see sessioni.h (L11) */
int32_t  sched_console_fg(uint32_t console);
void     sched_set_console_fg(uint32_t console, int32_t fg);

/* Who Ctrl+C stops on a text console (@TASTI-SISTEMA, 28 September 2026).
 *
 * ! IT IS NOT THE FOREGROUND ABOVE, and the difference is the shell: at the
 * prompt the shell IS in the foreground — it reads the keyboard — but a
 * Ctrl+C there must not kill it. The shell already says both things, the
 * same way it does to a pty: SYS_CONSOLE_SETFG with itself, and
 * SYS_PTY_CTL(PTY_CTL_FG) with the child it waits for, or 0 at the prompt.
 * On a console stdin that second call used to answer ENOTTY; now it lands
 * here, and the keyboard driver reads it with SYS_CONSOLE_CTRLC. */
int32_t  sched_console_ctrlc(uint32_t console);
void     sched_set_console_ctrlc(uint32_t console, int32_t fg);
void     sched_unblock_locked(uint32_t pid); /* Come sopra, ma il chiamante deve già avere cli attivo (uso da contesto IRQ, es. ipc.c) */
void     sched_scaduto_locked(struct Process *p);   /* tempofine.c: its deadline came */
void     sched_sleep(uint32_t ms);      /* Dorme per ms millisecondi */
void     sched_dormi_fino(uint32_t fino); /* Dorme fino al tick fino */

/* Statistiche */
void     sched_dump(void);

/* Funzione ASM context switch */
extern void context_switch(vaddr_t *old_esp, vaddr_t new_esp,
                            uintptr_t new_cr3);
extern void sched_enter_usermode(vaddr_t entry, vaddr_t user_esp);
extern void pit_configure(uint32_t frequency_hz);

/* The load average (0.388): three averages over 1, 5 and 15 minutes with 11
 * bits after the point, as Linux; the threads ready now and all of them, the
 * last pid given. Updated every 5 s by IRQ0. */
void sched_carico(uint32_t carico[3], uint32_t *pronti, uint32_t *tutti, uint32_t *ultimo_pid);

/* Tick counter globale (incrementato da IRQ0) */
extern volatile uint32_t g_ticks;
/* (0.393, voce 182) the TSC read at the last tick: SYS_MONOTONO adds the
 * cycles since it. Written by IRQ0 under the kernel's lock. */
extern volatile uint64_t g_tick_tsc;
extern volatile uint32_t g_ticks_giri;  /* the high half of g_ticks: 497 days each */

#endif /* SCHED_H */
