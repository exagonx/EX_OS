/* =============================================================================
 * lib/libc.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Libreria C minimale per programmi utente EX-OS.
 *
 * Compilata come ELF shared object (/lib/libc.so).
 * I programmi utente la linkano dinamicamente per condividere il codice
 * e ridurre l'uso di memoria su floppy.
 *
 * Funzioni implementate:
 *   Stringa:   strlen, strcpy, strncpy, strcmp, strncmp, strcat, strncat,
 *              strchr, strrchr, strstr, strdup, strspn, strcspn, strtok
 *   Memoria:   memset, memcpy, memmove, memcmp, memchr
 *   Stdio:     FILE* bufferizzati (fopen/fread/fwrite/fseek/...), printf e
 *              le sue varianti su un solo formattatore
 *   Stdlib:    malloc/free/realloc/calloc con riuso, atoi, atol, strtol,
 *              strtoul, qsort, bsearch, abs, labs, exit, abort
 *   Altro:     errno + strerror, setjmp/longjmp, ctype
 *   Syscall:   wrappers per tutte le syscall EX-OS
 *
 * -----------------------------------------------------------------------
 * QUESTO FILE E' AUTOSUFFICIENTE, e non e' una svista: il Makefile lo
 * compila SENZA -I lib/include (vedi le regole dei programmi di /bin),
 * quindi non puo' includere libc.h. Tipi, numeri di syscall e costanti
 * sono ripetuti qui e devono restare allineati a mano con l'header — la
 * stessa convenzione gia' usata per DirEntry, MemInfo e i numeri di
 * syscall duplicati fra kernel e libc.
 * ============================================================================= */

/* Tipi base.
 *
 * size_t, ptrdiff_t e NULL vengono da <stddef.h>, che e' un header del
 * COMPILATORE e non della libreria: si include anche qui, dove non c'e'
 * -I lib/include, senza intaccare l'autosufficienza di questo file.
 *
 * Definirli a mano sarebbe stato peggio che ridondante: il gcc di sistema
 * con -m32 dice che size_t e' `unsigned int`, il bersaglio i386-exos dice
 * `long unsigned int`, e la stessa libc compilata dai due avrebbe avuto
 * prototipi diversi da quelli dell'header. Vedi lib/include/libc.h, dove
 * la scelta e' spiegata per esteso e deve restare la stessa. */
#include <stddef.h>

typedef unsigned int        uint32_t;
typedef unsigned short      uint16_t;
typedef unsigned char       uint8_t;
typedef int                 int32_t;
typedef unsigned long long  uint64_t;
typedef __PTRDIFF_TYPE__    ssize_t;
typedef __UINTPTR_TYPE__    uintptr_t;

/* ! DEVONO COINCIDERE CON QUELLI DI lib/include/libc.h, riga per riga.
 * Questo file non include il proprio header — e' autosufficiente di
 * proposito, vedi il commento qui sopra — quindi i due elenchi sono
 * separati e un disaccordo si manifesta come "conflicting types" al primo
 * programma che li usa entrambi. Qui ci sono solo quelli che servono alle
 * funzioni definite in questo file; gli altri stanno solo nell'header. */
typedef int                 pid_t;
typedef long                off_t;
typedef __INT64_TYPE__      off64_t;   /* the *64 functions (see libc.h, off_t) */
typedef unsigned int        mode_t;
/* ! Gli altri tipi di POSIX che compaiono in `struct stat`. Duplicati da
 * lib/include/libc.h e devono restare identici: quella struttura la
 * riempiamo noi e la legge il chiamante, e un tipo diverso fra le due
 * copie non da' un errore — da' campi letti storti. */
typedef unsigned int        dev_t;
typedef unsigned int        ino_t;
typedef unsigned int        nlink_t;
typedef unsigned int        uid_t;
typedef unsigned int        gid_t;
typedef unsigned int        blksize_t;
typedef unsigned int        blkcnt_t;
/* ! wint_t, duplicato da lib/include/libc.h e da tenere identico. Ci
 * vuole perche' wchar_t arriva da <stddef.h> — che e' del compilatore —
 * ma wint_t no: quello e' della libreria, e le isw* e tow* lo prendono
 * come argomento. */
typedef int                 wint_t;
#define WEOF                ((wint_t)-1)

/* Lo stato di una conversione multibyte. Duplicato da lib/include/libc.h,
 * come gli altri tipi: questo file non include il proprio header.
 * (1/12/2026) In UTF-8 it holds a character cut between two calls: the
 * bits so far, how long it is, how many bytes are still missing. */
typedef struct {
    int __st;
} mbstate_t;

/* Quoziente e resto. Anche questi duplicati da lib/include/libc.h: i
 * campi si chiamano `quot` e `rem` perche' lo dice lo standard C, e un
 * programma di terzi li nomina per esteso. */
typedef struct { int  quot; int  rem; } div_t;
typedef struct { long quot; long rem; } ldiv_t;
typedef struct { long long quot; long long rem; } lldiv_t;

/* Duplicati da lib/include/inttypes.h. ! intmax_t E' `long long` su questo
 * bersaglio: e' il tipo intero piu' grande che ha, e lo standard dice che
 * intmax_t dev'essere quello. */
typedef long long           intmax_t;
typedef unsigned long long  uintmax_t;
typedef struct { intmax_t quot; intmax_t rem; } imaxdiv_t;

/* La posizione in un flusso come oggetto opaco. Duplicato da
 * lib/include/libc.h: qui e' un long, ma il contratto e' che nessuno ci
 * faccia aritmetica sopra. */
typedef long fpos_t;

/* Duplicato da lib/include/libc.h, come tutto il resto: questo file non
 * include il proprio header. Deve restare -1. */
#define EOF (-1)

/* Il flusso bufferizzato: la struttura sta piu' avanti, qui serve il nome
 * perche' le funzioni che lo usano vengono prima. */
typedef struct _FILE FILE;

/* Dichiarazioni anticipate. Questo file e' scritto in ordine di
 * argomento, non di dipendenza — lo stdio viene prima dell'allocatore
 * perche' e' li' che un lettore lo cerca — e senza queste righe fdopen()
 * chiamerebbe una malloc() non ancora dichiarata. Su GCC 14 non e' un
 * avviso: e' un errore (vedi KERNEL_CORE_NOTES.md). */
void   *malloc(size_t size);
void    free(void *ptr);
void   *realloc(void *ptr, size_t size);
size_t  strlen(const char *s);
void   *memcpy(void *dst, const void *src, size_t n);
void   *memset(void *dst, int c, size_t n);
int     strncmp(const char *a, const char *b, size_t n);
char   *strchr(const char *s, int c);
int     isspace(int c);
int     isdigit(int c);
double  strtod(const char *s, char **fine);
unsigned int uptime_ms(void);
long    fsize(int fd);
void    abort(void);
/* Il valore di una cifra in una base qualsiasi: sta con le conversioni
 * numeriche, ma sscanf viene prima e ne ha bisogno. */
static int cifra_valore(int c);

/* =============================================================================
 * errno — e perche' le funzioni POSIX ritornano -1, non -errno
 *
 * ! QUESTA REGOLA E' STATA ROVESCIATA AD AGOSTO 2026, e vale la pena
 * lasciare scritto sia cosa diceva prima sia perche' non reggeva.
 *
 * Diceva: su Unix una syscall fallita ritorna -1 e mette il motivo in
 * errno; qui ritorna l'errore NEGATIVO (-2 = ENOENT, -30 = EROFS), tutti i
 * programmi di /bin stampano quel numero, `< 0` resta il test giusto in
 * entrambi i mondi e un -EIO dice piu' di un -1.
 *
 * Il ragionamento e' onesto e vale finche' TUTTI i chiamanti sono nostri.
 * Non lo sono piu'. Il codice di terzi non scrive `< 0`: scrive
 * `!= -1`, perche' e' cio' che lo standard promette. Da libcpp, il
 * preprocessore di GCC:
 *
 *     file->fd = open (file->path, O_RDONLY | O_BINARY, 0666);
 *     if (file->fd != -1)
 *         { fstat (file->fd, &file->st); ... }
 *
 * Con un open() che rende -2 per «non esiste», quel test passa. cc1
 * proseguiva credendo di avere un descrittore, faceva fstat(-2) —
 * che fallisce con EBADF — e moriva con «fatal error: stdio.h:
 * descrittore non valido» su un header che semplicemente non stava in
 * QUELLA directory e stava benissimo nella successiva. Il messaggio
 * accusava il file sbagliato con l'errore sbagliato.
 *
 * Percio': le funzioni con un nome POSIX (open, read, write, close,
 * waitpid...) ritornano -1 e basta, e il codice sta in errno. Le funzioni
 * NOSTRE — quelle che non esistono altrove, come listdir_from() o
 * mount() — tengono il -errno, perche' li' nessuno arriva con
 * un'aspettativa da standard e il numero e' piu' informativo.
 * ============================================================================= */
/* ! DENTRO QUESTO FILE `errno` E' UNA MACRO, non questa variabile, dal 4
 * settembre 2026: vedi la riga subito sotto. Questa resta come posto di
 * scorta — per chi non ha un blocco TLS — e come definizione unica del
 * simbolo. */
int errno_condiviso = 0;

int *__errno_dove(void);
#define errno (*__errno_dove())

/* Dichiarata qui e non accanto a __libc_distruttori_registra(): la usa exit(),
 * che in questo file viene molto prima. */
static void (*g_distruttori_prog)(void) = 0;

/* Informazioni su un file (SYS_STAT). Duplicata da
 * kernel/include/syscall.h, come le altre strutture che attraversano
 * l'ABI. st_attr usa le convenzioni FAT anche sugli altri filesystem:
 * 0x10 = directory, 0x01 = sola lettura. Dalla 0.339 porta anche modo,
 * proprietario, collegamenti e tempi Unix: 56 byte a 32 e a 64 bit. */
typedef struct {
    unsigned long long st_size;
    long long   st_mtime;       /* secondi Unix, 0 = il volume non la tiene */
    long long   st_atime;
    long long   st_ctime;
    uint32_t    st_ident;
    uint32_t    st_nlink;
    uint32_t    st_mode;        /* tipo e permessi POSIX, quelli del volume */
    uint32_t    st_uid;
    uint32_t    st_gid;
    uint16_t    st_attr;
    uint16_t    st_riserva;
} Stat;
typedef char stat_56_byte[sizeof(Stat) == 56 ? 1 : -1];

/* ! QUI C'ERANO DUE MACRO CON IL NOME SBAGLIATO (tolte nel 0.150):
 *
 *     #define S_ISDIR(attr)   (((attr) & 0x10) != 0)
 *     #define S_ISREG(attr)   (((attr) & 0x10) == 0)
 *
 * Lavoravano sull'ATTRIBUTO FAT di `Stat`, non sul `st_mode` POSIX di
 * `struct stat`, e portavano il nome delle macro standard — che piu' sotto
 * questo stesso file definisce di nuovo, correttamente, sopra S_IFMT.
 * Nessuno le usava, finche' opendir() non ha scritto la riga piu' naturale
 * del mondo, `S_ISDIR(st.st_mode)`, e si e' presa la prima delle due:
 * 0040755 & 0x10 fa zero, quindi opendir("/") rispondeva "non e' una
 * directory". Il test lo ha preso al primo giro.
 *
 * Per l'attributo FAT esiste gia' EXOS_ATTR_DIR() in libc.h, che si chiama
 * come cio' che fa. */



/* Costanti di lseek e di open, duplicate da kernel/include/syscall.h. */
#define SEEK_SET    0
#define SEEK_CUR    1
#define SEEK_END    2

#define O_RDONLY    0x0000
#define O_WRONLY    0x0001
#define O_RDWR      0x0002
#define O_CREAT     0x0040
#define O_TRUNC     0x0200
#define O_APPEND    0x0400

/* Numeri syscall */
#define SYS_EXIT        1
#define SYS_READ        3
#define SYS_WRITE       4
#define SYS_OPEN        5
#define SYS_CLOSE       6
#define SYS_PREAD       8
#define SYS_PWRITE      9
#define SYS_SPAWN        2
#define SYS_WAITPID      7
#define SYS_ATTENDI_UNIX 308     /* D44, kernel 0.388: the status as Unix encodes it */
#define SYS_SECCOMP      309     /* D42: seccomp, no_new_privs (kernel/syscall/seccomp.c) */
#define SYS_IOPERM       310     /* voce 173: ioperm, iopl (root's ports) */
#define SYS_VIDEO_AVVIO  312     /* voce 184 A: the boot mode */
#define SYS_BIOS_BASSA   313     /* voce 184 D: the real-mode vectors and BDA */
#define SYS_MONOTONO     314     /* voce 182: the monotonic clock in ns (TSC) */
/* I fili (4 settembre 2026): stessi numeri di kernel/include/syscall.h. */
#define SYS_THREAD_CREA    201
#define SYS_THREAD_ESCI    202
#define SYS_THREAD_ATTENDI 203
#define SYS_ATTESA_DORMI   204
#define SYS_ATTESA_SVEGLIA 205
#define SYS_THREAD_FERMA    206
#define SYS_THREAD_STACCA   217
#define SYS_THREAD_PILA     218
#define SYS_PROC_GRUPPO     164
/* Signals and mprotect (kernel 0.227): see "SIGNALS, DELIVERED BY THE KERNEL". */
#define SYS_MPROTECT        125
#define SYS_SEG_AZIONE      165
#define SYS_SEG_MASCHERA    166
#define SYS_SEG_RITORNO     167
#define SYS_SEG_PILA        168
#define SYS_SEG_MANDA       169
#define SYS_SEG_ATTENDI     171     /* sigwait (kernel 0.279) */
#define SYS_SEG_SOSPENDI    172     /* sigsuspend */
#define SYS_THREAD_FERMARSI 207
#define SYS_GETPID      20
#define SYS_GETPPID     64
/* ! I NUMERI SONO DUPLICATI DA kernel/include/syscall.h, come tutti gli altri
 * qui sopra: libc.c non include quell'header. Sono quelli di Linux. */
#define SYS_SETUID      23
#define SYS_GETUID      24
#define SYS_PROC_UID    25
#define SYS_CHOWN      182
#define SYS_CHMOD       15
#define SYS_FB_MAP     249
#define SYS_INTERROMPI 250
#define SYS_PTY_APRI   251
#define SYS_PTY_CTL    252
#define SYS_STATPERM   253
#define SYS_SU         254
#define SYS_EXEC        11
#define SYS_MMAP        90
#define SYS_MUNMAP      91
#define SYS_SO_MAPPA   274   /* a shared object from the kernel's cache (0.351) */
#define SYS_IPC_RECV_CHI 275 /* ipc_recv with the sender's uid/gid (0.356) */
#define SYS_IPC_FILTRO   280 /* who may write to my mailbox (0.359) */
#define SYS_CONSOLE_UTENTE 281 /* who sits at a console (0.359) */
#define SYS_FCHOWN         282 /* by descriptor, for now a pty (0.367) */
#define SYS_FCHMOD         283
#define SYS_SOCKETPAIR   276 /* two ends of a unix socket (0.358) */
#define SYS_UNIX_PRESA   294 /* unix sockets with a name (0.382) */
#define SYS_UNIX_MANDA   277 /* send on an end, with descriptors */
#define SYS_UNIX_RICEVI  278 /* receive on an end, with descriptors */
#define SYS_SHMFD_CREA   279 /* memory that is a kernel descriptor (0.358) */
#define SYS_SBRK        45
#define SYS_SCHED_YIELD 158
#define SYS_SLEEP       162
#define SYS_GETCWD      183
#define SYS_GETENV      184
#define SYS_MKDIR        39
#define SYS_RMDIR        40
#define SYS_UNLINK       10
#define SYS_VERSION     185
#define SYS_UPTIME      186
#define SYS_MEMINFO     187
#define SYS_CPU_INFO    181
#define SYS_KLOG         86
#define SYS_AHCI_PASSA   85
#define SYS_GUARDIA      259
#define SYS_SYNC         260
#define SYS_CPUFREQ      261
#define SYS_ATTIVITA     262
#define SYS_FORK         263     /* kernel 0.313: see fork() */
#define SYS_ALLARME      264     /* kernel 0.317: see alarm() */
#define SYS_CPU_AFFINITA 265     /* kernel 0.319: see cpu_aff_leggi() */
#define SYS_IRQ_FRONTI   266     /* kernel 0.323: see irq_fronti_accendi() */
#define SYS_IOPORT_DIRETTO 267   /* kernel 0.324: see ioport_diretto() */
#define SYS_SMP_LAVORA   87
#define SYS_PROCINFO    188
#define SYS_PROC_USO    180
#define SYS_DISKINFO    189
#define SYS_BLKINFO     190
#define SYS_MOUNT       191
#define SYS_UMOUNT      192
#define SYS_MOUNTINFO   193
#define SYS_BOOTINSTALL 194
#define SYS_PARTWRITE   195
#define SYS_BLKREAD     196
#define SYS_BLKWRITE    197
#define SYS_TRUNCATE     92
#define SYS_CHDIR       12
#define SYS_LSEEK        19
#define SYS_STAT        268     /* la Stat da 56 byte, kernel 0.339 */
#define SYS_FSTAT       269
#define SYS_FTRUNCATE   109
#define SYS_READDIR     141
#define SYS_IPC_SEND     220
#define SYS_IPC_RECV     221
#define SYS_IPC_REGISTER 222
#define SYS_IPC_LOOKUP   223
#define SYS_IRQ_BIND      224
#define SYS_IOPORT_BIND   225
#define SYS_IOPORT_IN     226
#define SYS_IOPORT_OUT    227
#define SYS_IOPORT_IN16   233
#define SYS_IOPORT_OUT16  234
#define SYS_IOPORT_IN32   235
#define SYS_IOPORT_OUT32  236
#define SYS_FDPROVA       198
#define SYS_KBPROVA       199

/* ! DEVE RESTARE IDENTICA a FdPasso in kernel/include/syscall.h e in
 * lib/include/libc.h. TRE copie, come per DmaZona e ShmZona, e per la stessa
 * ragione: questo file non include libc.h. La riempie il kernel scrivendo
 * nella memoria del processo, quindi due definizioni che divergono danno
 * numeri letti dal campo sbagliato — una diagnostica che mente e' peggio di
 * una che non c'e'. */
typedef struct {
    unsigned int passo;
    unsigned int codice;
    int          esito;
    unsigned int a, b;
} FdPasso;

/* ! MUST STAY IDENTICAL to IrqFrontiStato in kernel/include/syscall.h and in
 * lib/include/libc.h (kernel 0.323): the kernel writes it whole. */
typedef struct {
    uint32_t hz, cap, in_coda, persi, fronti, tsc, spuri, riservato;
    uint64_t adesso;
} IrqFrontiStato;
#define SYS_IRQ_UNBIND    219
#define SYS_IRQ_DONE      237
#define SYS_DMA_ALLOC     239
#define SYS_RANDOM        240

/* ! DEVE RESTARE IDENTICA a DmaZona in kernel/include/syscall.h e in
 * lib/include/libc.h. La riempie il kernel scrivendo nella memoria del
 * processo: due definizioni che divergono danno un indirizzo fisico letto
 * dal campo sbagliato, cioe' una scheda che fa DMA dove capita. */
typedef struct {
    unsigned int byte;
    unsigned int virt;
    unsigned int fisico;
} DmaZona;

#define SYS_MMIO_MAP      241
#define SYS_MMIO_MAP64    326   /* kernel 0.398 */
#define SYS_BLK_OFFRI     208
#define SYS_BLK_ATTENDI   209
#define SYS_BLK_RISPOSTA  210
#define SYS_BLK_SCANSIONA 211
#define SYS_BLK_ESPELLI   212

/* ! DEVE RESTARE IDENTICA a MmioZona in kernel/include/syscall.h e in
 * lib/include/libc.h. E' la TERZA copia: questo file non include libc.h e
 * ridichiara tutto a mano. Due definizioni che divergono darebbero un
 * indirizzo fisico letto dal campo sbagliato — cioe' i registri di una
 * scheda mappati altrove, o peggio un pezzo di RAM. */
typedef struct {
    unsigned int fisico;
    unsigned int byte;
    unsigned int virt;
} MmioZona;

#define SYS_SHM_APRI      242
#define SYS_SHM_CHIUDI    243
#define SHM_CREA          0x0001

/* ! DEVE RESTARE IDENTICA a ShmZona in kernel/include/syscall.h e in
 * lib/include/libc.h — la TERZA copia, perche' questo file non include
 * libc.h. Qui il campo che non si puo' sbagliare e' `byte`: entra come
 * richiesta ed esce come dimensione VERA della zona. */
typedef struct {
    char         nome[16];
    unsigned int byte;
    unsigned int flag;
    unsigned int virt;
} ShmZona;

#define SYS_POLL          244
#define SYS_MODO_TESTO    245
#define SYS_REBOOT        88
#define SYS_VIDEO_INFO    246
#define SYS_VIDEO_MODI    27
#define SYS_MODULO        28
#define SYS_VIDEO_SCHEDA  29
#define SYS_VIDEO_CAMBIA  30
#define SYS_LOG           247

/* ! DEVE RESTARE IDENTICA a struct pollfd in kernel/include/syscall.h e in
 * lib/include/libc.h — la TERZA copia, perche' questo file non include
 * libc.h. I campi sono int e short come su POSIX: sono 8 byte, e il kernel
 * copia l'elenco contando su quella misura. */
struct pollfd {
    int   fd;
    short events;
    short revents;
};

#define POLL_FD_IPC       128   /* = FD_IPC, dal kernel 0.232 */
#define POLL_IN       0x0001
#define POLL_OUT      0x0004

/* fd_set: one bit per descriptor, FD_SETSIZE of them (25 October 2026, the
 * openssl program's s_client). Since kernel 0.281 files, pipes and sockets
 * share one numbering, the lowest free first, so the first 2048 descriptors
 * of a program fit whatever they are; a program with more uses poll() or
 * epoll, which have no such ceiling (POSIX select stops at FD_SETSIZE
 * everywhere). Until 0.280 sockets started at 1024. Until 25 October it was
 * one 32-bit word. select() reads and writes only the words
 * below nfds, so a program built with the old one-word fd_set (nfds <= 32)
 * still works with the new libc.so. Definition repeated in lib/include/libc.h. */
#define FD_SETSIZE  2048
typedef struct { unsigned int bit[FD_SETSIZE / 32]; } fd_set;
#define FD_ZERO(s)      ((void)__builtin_memset((s), 0, sizeof(fd_set)))
#define FD_SET(f, s)    ((s)->bit[(unsigned int)(f) / 32u] |=  (1u << ((unsigned int)(f) % 32u)))
#define FD_CLR(f, s)    ((s)->bit[(unsigned int)(f) / 32u] &= ~(1u << ((unsigned int)(f) % 32u)))
#define FD_ISSET(f, s)  (((s)->bit[(unsigned int)(f) / 32u] >> ((unsigned int)(f) % 32u)) & 1u)

#define SYS_IPC_RECV_TMO  228
#define SYS_IPC_RECV_SEG   272  /* voce 37: a caught signal cuts it (-EINTR) */
#define SYS_IPC_RECV_SEG_R 273  /* ... and SA_RESTART starts it again */
/* (kernel 0.349, voce 105) this bit in the number: a cancellation point */
#define SYS_PUNTO         0x40000000u

/* The cancellation points (see annulla_se_chiesto): `pn` gives a syscall
 * that may sleep the SYS_PUNTO bit when the thread is inside a point and
 * can be cancelled; the public functions that POSIX names points go in with
 * punto_entra and out with punto_esci, and punto_eintr ends the thread when
 * an EINTR was a pthread_cancel. */
static uint32_t pn(uint32_t n);
static void    *punto_entra(void);
static void     punto_esci(void *pf);
static int32_t  punto_eintr(int32_t r);
static long     punto_fine(void *pf, long r);
#define SYS_TIME           13
#define SYS_TIME_SET      213
#define SYS_FUSO          270   /* (0.340) the zone: int32_t[2] minutes, summer */
#define SYS_FUSO_SET      271
#define SYS_CONSOLE_SWITCH 229
#define SYS_CONSOLE_WRITE  230
#define SYS_CONSOLE_INFO   231
#define SYS_CONSOLE_SETFG  232
#define SYS_CONSOLE_GRAFICA 255
#define SYS_CONSOLE_TESTO  214
#define SYS_CONSOLE_REGISTRO 215
#define SYS_CONSOLE_CTRLC  216
#define SYS_CONSOLE_PRONTO 170
#define SYS_IOCTL         54
#define SYS_DUP           41
#define SYS_DUP2          63
#define SYS_FCNTL         55
#define SYS_PIPE          42
#define SYS_RENAME        38

/* Comandi ioctl del terminale — devono restare identici a
 * drivers/tty/tty.h e a lib/include/libc.h (stessa convenzione di
 * DirEntry qui sotto: questo file non include il proprio header). */
#define TTY_IOCTL_GETSIZE    0x01
#define TTY_IOCTL_SETRAW     0x02
#define TTY_IOCTL_SETCOOKED  0x03
#define TTY_IOCTL_CLEAR      0x04
#define TTY_IOCTL_SETCOLOR   0x05

typedef struct {
    uint16_t rows;
    uint16_t cols;
    uint16_t xpixel;
    uint16_t ypixel;
} TtyWinSize;

/* Voce di directory — deve restare identica a kernel/include/syscall.h
 * (DirEntry) e a lib/include/libc.h: attraversa l'ABI della syscall.
 *
 * ! SONO TRE COPIE DELLA STESSA STRUTTURA e vanno cambiate insieme. Questa
 * e' la terza, e c'e' perche' libc.c non include libc.h (si compila da
 * sola). `ident` e' arrivato ad agosto 2026: vedi il commento accanto alla
 * copia del kernel per cosa costava lo zero che c'era al posto suo. */
#define DIRENT_NAME_MAX 256
typedef struct {
    char           name[DIRENT_NAME_MAX];
    unsigned int   size;
    unsigned int   ident;
    unsigned char  is_dir;
    unsigned char  tipo;    /* (kernel 0.382) 0x87 a symbolic link: d_type DT_LNK */
} DirEntry;

/* Nomi degli errori. Stessa convenzione del resto del file: duplicati da
 * lib/include/libc.h perche' libc.c si compila SENZA -I, e allineati alla
 * tabella di strerror() qui sotto. */
#define EPERM         1
#define ENOENT        2
#define ENXIO         6
#define ESRCH         3
#define EINTR         4
#define EIO           5
#define E2BIG         7     /* iconv: no room left in the output */
#define EBADF         9
#define ECHILD       10
#define EAGAIN       11
#define ENOMEM       12
#define EACCES       13
#define EFAULT       14
#define EBUSY        16
#define EEXIST       17
#define ENODEV       19
#define ENOTDIR      20
#define EISDIR       21
#define EINVAL       22
#define EMFILE       24
#define ENOTTY       25
#define ENOSPC       28
#define EROFS        30
#define ENOSYS       38
#ifndef EOPNOTSUPP
#define EOPNOTSUPP   95      /* fchown/fchmod off a terminal (kernel 0.367) */
#endif
#define ENOTEMPTY    39
#define ENAMETOOLONG 36
#define ELOOP        40      /* (kernel 0.382) too many symbolic links */
#define EILSEQ       84
#define EDOM         33
#define EOVERFLOW    75
#define EFBIG        27

/* ! A POSITION THE KERNEL CANNOT HOLD IS REFUSED, NOT CUT (25 October
 * 2026): the syscalls take 32 bits, and at 64 bit a long of 3 GB arrived as
 * a negative number or as another position (ftruncate to 3 GB changed the
 * file). FUORI_32 is never true at 32 bit, where a long is the kernel's. */
#define FUORI_32(x)  ((long)(x) > 2147483647L || (long)(x) < -2147483647L)

#define ERANGE       34
#define ETIMEDOUT   110

/* La lunghezza massima di un percorso: VFS_PATH_MAX del kernel, e le due
 * devono restare uguali. Duplicata anche in <limits.h> e <sys/param.h>. */
#define PERCORSO_MAX 320

/* Numero massimo di voci per chiamata a listdir: vedi libc.h. */
#define LISTDIR_MAX_BATCH 16

/* spawn con ambiente e redirezioni — duplicate da kernel/include/syscall.h
 * e da lib/include/libc.h. La magia impedisce al kernel di leggere ESI
 * quando lo chiama un programma compilato per la vecchia forma. */
/* ! La magia e' 0x53504E59 e non piu' ...58: e' cambiata la disposizione
 * di SpawnAzione. Vedi lib/include/libc.h. */
/* ! UNA DEFINIZIONE SOLA dal 17 agosto 2026: ce n'erano quattro e una e'
 * rimasta indietro, costando alla shell redirezioni e ambiente per tre
 * giorni senza un messaggio. Vedi lib/include/spawn_abi.h.
 *
 * ! IL PERCORSO E' RELATIVO E NON PASSA DA -I, perche' libc.c viene compilata
 * da una ventina di regole del Makefile e non tutte hanno `-I lib/include`.
 * Scriverlo relativo lo fa trovare a tutte senza toccarne nemmeno una. */
#include "include/spawn_abi.h"

typedef struct {
    int         fd;
    int         flags;
    const char *percorso;   /* NULL = passa il descrittore `fd_padre` */
    int         fd_padre;
} SpawnRedir;

int spawn_ex(const char *path, char *const argv[], char *const envp[],
             const SpawnRedir *redir, int n_redir);
int spawn_su_console(const char *path, char *const argv[], char *const envp[],
                     const SpawnRedir *redir, int n_redir, int console);

/* Directory nella forma POSIX */
#define DT_UNKNOWN  0
#define DT_REG      8
#define DT_DIR      4
#define DT_LNK     10       /* (kernel 0.382) */

struct dirent {
    unsigned int  d_ino;
    unsigned char d_type;
    char          d_name[DIRENT_NAME_MAX];
};
typedef struct __dir DIR;

/* Dichiarazioni anticipate: queste funzioni sono definite piu' in basso
 * ma servono qui sopra (mkstemp usa access, rename usa unlink, raise usa
 * strsignal). In un file solo l'ordine non puo' accontentare tutti. */
/* ! THE stat FUNCTIONS HAVE TWO NAMES SINCE 7 NOVEMBER 2026 (st_rdev, for
 * Mesa). struct stat grew one field at the end; code compiled before (the
 * libraries in the sysroots: libstdc++, openssl, ffmpeg...) passes the old,
 * shorter struct to `stat`, and must keep getting only that. So, as glibc
 * does with its versioned symbols: the headers send new code to
 * __exos_stat2 & c. (EXOS_STAT2 in lib/include/libc.h), which fill the whole
 * struct; the old names stay, at the end of this file, and copy only the
 * fields that were there before. Inside the libc every call and definition
 * below goes to the new names through these macros. */
/* (18 November 2026) a third generation, __exos_stat3 & c.: st_atim,
 * st_mtim, st_ctim at the end; __exos_stat2 & c. stay for code compiled
 * between the two, at the end of the file as well. */
#define stat(p, s)      __exos_stat3(p, s)
#define lstat(p, s)     __exos_lstat3(p, s)
#define fstat(f, s)     __exos_fstat3(f, s)
#define stat64(p, s)    __exos_stat64_3(p, s)
#define lstat64(p, s)   __exos_lstat64_3(p, s)
#define fstat64(f, s)   __exos_fstat64_3(f, s)
extern char **environ;
struct stat;
int         stat(const char *path, struct stat *st);
int         lstat(const char *path, struct stat *st);           /* (0.382) fstatat */
int         fstat(int fd, struct stat *st);                     /* libc_dl.c: a library's identity */
struct stat64;
int         lstat64(const char *path, struct stat64 *st);       /* (0.382) fstatat64 */
ssize_t     readlink(const char *percorso, char *buf, size_t n);  /* realpath (0.382) */
int         access(const char *path, int modo);
int         unlink(const char *path);
char *strsignal(int sig);
char       *strdup(const char *s);
int         tolower(int c);     /* strcasecmp, molto piu' su di dove sta */
char       *getenv(const char *chiave);   /* tmp_componi legge TMPDIR */
int         mkdir(const char *path, mode_t modo);   /* mkdtemp */

/* Modi di access() */
#define F_OK    0
#define X_OK    1
#define W_OK    2
#define R_OK    4

/* Segnali: i nomi ci sono, la consegna no */
#define SIGHUP   1
#define SIGINT   2
#define SIGQUIT  3
#define SIGILL   4
#define SIGABRT  6
#define SIGFPE   8
#define SIGKILL  9
#define SIGSEGV 11
#define SIGPIPE 13
#define SIGALRM 14
#define SIGTERM 15
#define SIG_MAX 32
#define SIG_DFL ((void (*)(int))0)
#define SIG_IGN ((void (*)(int))1)
#define SIG_ERR ((void (*)(int))-1)
#define SIGBUS   7
#define SIGSTOP 19

/* The signal types, duplicated from lib/include/libc.h like everything else
 * here (kernel 0.227, @SEGNALI). The layouts are explained there. */
typedef unsigned int sigset_t;
typedef struct {
    int si_signo;
    int si_errno;
    int si_code;
    union {
        void *si_addr;
        struct { int si_pid; unsigned int si_uid; int si_status; } _mandato;
        int _resto[29];
    } _campi;
} siginfo_t;
struct sigaction {
    union {
        void (*sa_handler)(int);
        void (*sa_sigaction)(int, siginfo_t *, void *);
    } _gestore;
    sigset_t sa_mask;
    int      sa_flags;
};
#define sa_handler   _gestore.sa_handler
#define sa_sigaction _gestore.sa_sigaction
#define SA_SIGINFO   0x00000004
#define SA_RESTART   0x10000000
#define SA_RESETHAND 0x80000000
#define SIG_BLOCK    0
#define SIG_UNBLOCK  1
#define SIG_SETMASK  2
typedef struct { void *ss_sp; int ss_flags; size_t ss_size; } stack_t;
#if defined(__x86_64__)
typedef struct {            /* vedi lib/include/libc.h e kernel/include/syscall.h */
    long long     gregs[23];
    void         *fpregs;
    unsigned long riservato[8];
} mcontext_t;
#else
typedef struct {
    int           gregs[19];
    void         *fpregs;
    unsigned long oldmask;
    unsigned long cr2;
} mcontext_t;
#endif
typedef struct ucontext_t {
    unsigned long      uc_flags;
    struct ucontext_t *uc_link;
    stack_t            uc_stack;
    mcontext_t         uc_mcontext;
    sigset_t           uc_sigmask;
} ucontext_t;
#if defined(__x86_64__)
typedef unsigned long jmp_parola;
typedef unsigned long sigjmp_buf[10];
#else
typedef unsigned int jmp_parola;
typedef unsigned int sigjmp_buf[8];
#endif
int  sigprocmask(int come, const sigset_t *nuova, sigset_t *prima);
void longjmp(jmp_parola *env, int val) __attribute__((noreturn));

/* sysconf */
#define _SC_ARG_MAX             0
#define _SC_OPEN_MAX            4
#define _SC_PAGESIZE           30
#define _SC_IOV_MAX            60
/* pathconf: duplicati da lib/include/libc.h come tutto il resto. */
#define _PC_LINK_MAX            0
#define _PC_NAME_MAX            3
#define _PC_MAX_CANON           1   /* (18/11/2026, GNU nano) */
#define _PC_MAX_INPUT           2
#define _PC_PATH_MAX            4
#define _PC_PIPE_BUF            5
#define _PC_CHOWN_RESTRICTED    6
#define _PC_NO_TRUNC            7
#define _PC_VDISABLE            8
#define _SC_CLK_TCK             2
#define _SC_NPROCESSORS_ONLN   84
#define _SC_PHYS_PAGES         85
#define _SC_GETPW_R_SIZE_MAX   70
#define _SC_GETGR_R_SIZE_MAX   69    /* (1/12/2026, CPython grp) */
#define _SC_AVPHYS_PAGES       86
#define _SC_SYMLOOP_MAX       173   /* (18/11/2026, Qt) */
#define _SC_TTY_NAME_MAX      72    /* (1/12/2026, CPython) */
#define _SC_HOST_NAME_MAX    180    /* (2/12/2026, util-linux) */

typedef long clock_t;
struct tms { clock_t tms_utime, tms_stime, tms_cutime, tms_cstime; };

/* Stato della memoria — deve restare identico a kernel/include/syscall.h
 * (MemInfo) e a lib/include/libc.h: attraversa l'ABI della syscall, e
 * sys_meminfo rifiuta la chiamata se le sizeof non coincidono. */
typedef struct {
    unsigned int conv_total_kb, conv_free_kb;
    unsigned int uma_total_kb,  uma_free_kb;
    unsigned int ext_total_kb,  ext_free_kb;
    unsigned int ems_total_kb,  ems_free_kb;
    unsigned int total_kb,      free_kb;
    unsigned int page_size;
    unsigned int swap_total_kb, swap_used_kb;   /* kernel 0.276 */
    unsigned int swap_out, swap_in;
} MemInfo;

/* I processori: copia di CpuInfo in lib/include/libc.h, che e' la copia di
 * SmpInfo in kernel/include/smp.h. Le tre si cambiano insieme. */
typedef struct {
    unsigned char apic_id, stato, apic_ver, numero;
    unsigned int  firma, capacita, battiti, messaggi;
} CpuVoce;
typedef struct {
    unsigned int n, fermi, fonte, motivo, apic_locale, n_ioapic, ioapic, troppi;
    unsigned int timer_per_tick, tick;
    CpuVoce      cpu[16];
} CpuInfo;

/* Processo + stack — deve restare identico a kernel/include/syscall.h
 * (ProcInfo) e a lib/include/libc.h: attraversa l'ABI della syscall. */
#define PROCINFO_NAME_MAX   32
typedef struct {
    unsigned int pid;
    unsigned int ppid;
    unsigned int state;
    unsigned int prio;
    char         name[PROCINFO_NAME_MAX];
    unsigned int ustack_top;
    unsigned int ustack_base;
    unsigned int ustack_limit;
    unsigned int kstack_base;
    unsigned int kstack_top;
} ProcInfo;

/* Chi usa un montaggio — deve restare identico a kernel/include/syscall.h
 * (ProcUso) e a lib/include/libc.h. */
typedef struct {
    unsigned int pid;
    unsigned int ppid;
    unsigned int state;
    unsigned int uid;
    unsigned int perche;
    unsigned int n_file;
    char         name[PROCINFO_NAME_MAX];
    char         punto_prog[24];
} ProcUso;

/* Proprietario e permessi — deve restare identico a kernel/include/syscall.h
 * (StatPerm) e a lib/include/libc.h: attraversa l'ABI della syscall, e la
 * chiamata porta con se' il sizeof proprio per accorgersene. */
typedef struct {
    unsigned short modo;
    unsigned short uid;
    unsigned short gid;
} StatPerm;


/* Disco + partizioni — deve restare identico a kernel/include/syscall.h
 * (DiskInfo/PartInfo) e a lib/include/libc.h. I 64 bit viaggiano spezzati
 * in _lo/_hi per non dover concordare un allineamento a 8 byte fra kernel
 * e libc. */
#define DISKINFO_MAX_PART   16
typedef struct {
    unsigned int attiva, tipo, logica;
    unsigned int numero;   /* numero alla fdisk: 1-4 primarie, 5+ logiche */
    unsigned int inizio_lo, inizio_hi;
    unsigned int settori_lo, settori_hi;
    unsigned int fs_tipo;          /* 0 sconosciuto, 2/3/4 ext, 12/16/32 FAT, 255 illeggibile */
    unsigned int fs_incoerente;
    unsigned int fs_sett_per_clu;
    unsigned int fs_n_cluster;
    char         fs_etichetta[12];
} PartInfo;
typedef struct {
    unsigned int presente, tipo, canale, unita;
    unsigned int lba48, hpa, clippato;
    unsigned int settori_lo, settori_hi;
    unsigned int nativi_lo,  nativi_hi;
    char         modello[44];
    char         seriale[24];
    char         firmware[12];
    unsigned int schema, problemi, n_part;
    PartInfo     part[DISKINFO_MAX_PART];
} DiskInfo;

#define BLKINFO_NOME_MAX    12
#define MOUNTINFO_PUNTO_MAX 24
/* ! TERZA COPIA, e il 9 settembre 2026 e' stata quella dimenticata.
 * Aggiungendo `guasto` a BlkInfo sono state corrette syscall.h e libc.h ma non
 * questa: sys_blkinfo controlla che il chiamante dichiari la STESSA misura
 * (`size != sizeof(BlkInfo)` -> EINVAL), quindi la libc chiedeva 40 byte a un
 * kernel che ne voleva 44 e l'elenco tornava VUOTO. Il sintomo era «'ram0' non
 * esiste» su un dispositivo perfettamente registrato, e `disk` che non
 * mostrava piu' nemmeno il CD.
 *
 * Quel controllo ha funzionato: ha rifiutato invece di riempire una struttura
 * della misura sbagliata. Vale la pena di ricordarlo quando si e' tentati di
 * toglierlo. */
typedef struct {
    char         nome[BLKINFO_NOME_MAX];
    unsigned int tipo;
    unsigned int sola_lettura;
    unsigned int primo_lo, primo_hi;
    unsigned int settori_lo, settori_hi;
    unsigned int guasto;
} BlkInfo;

/* Montaggio attivo — deve restare identico a kernel/include/syscall.h
 * (MountInfo) e a lib/include/libc.h: attraversa l'ABI della syscall, e
 * sys_mountinfo rifiuta la chiamata se le sizeof non coincidono. */
typedef struct {
    char         punto[MOUNTINFO_PUNTO_MAX];
    char         dev[BLKINFO_NOME_MAX];
    unsigned int fs;
    unsigned int sola_lettura;
} MountInfo;

/* Esito dell'installazione dell'avvio — identico a kernel/include/syscall.h
 * (BootInstallInfo) e a lib/include/libc.h. */
typedef struct {
    unsigned int s2_lba, s2_cnt;
    unsigned int k_lba,  k_cnt;
    unsigned int k_next;
    unsigned int disco;
    unsigned int voce;
} BootInstallInfo;

/* Tabella delle partizioni proposta — identica a kernel/include/syscall.h
 * (PartVoce/PartTabella) e a lib/include/libc.h: attraversa l'ABI della
 * syscall, e sys_partwrite rifiuta la chiamata se le sizeof non
 * coincidono. */
#define PARTWRITE_MAX_VOCI  4
typedef struct {
    unsigned int attiva;
    unsigned int tipo;
    unsigned int inizio_lo,  inizio_hi;
    unsigned int settori_lo, settori_hi;
} PartVoce;
typedef struct {
    unsigned int problemi;
    PartVoce     voce[PARTWRITE_MAX_VOCI];
} PartTabella;

/* Messaggio IPC — deve restare identico a kernel/include/sched.h
 * (IpcMessage) e a lib/include/libc.h: attraversa l'ABI della syscall. */
/* 1536 = un frame Ethernet intero; il perche' e' in kernel/include/sched.h.
 * Qui non c'e' data[]: ipc_recv scrive il payload nel buffer separato che
 * gli si passa, e questa struttura porta solo l'intestazione. Vedi il
 * commento in libc.h. */
#define IPC_MSG_MAX_DATA 1536
typedef struct {
    unsigned int  sender_pid;
    unsigned int  tipo;      /* si chiama cosi' anche in libc.h: vedi li' */
    unsigned int  len;
} IpcMessage;

/* the header with the sender's uid/gid (SYS_IPC_RECV_CHI, 0.356): identical
 * to lib/include/libc.h, where the reason is */
typedef struct {
    unsigned int  sender_pid;
    unsigned int  tipo;
    unsigned int  len;
    unsigned int  uid;
    unsigned int  gid;
} IpcChi;
#define IPC_CHI_IGNOTO  0xFFFFFFFFu

/* Il filtro di ipc_scegli, e le tre risposte che puo' dare. Deve restare
 * identico a lib/include/libc.h, dove sta anche il perche'. */
#define IPC_ALTRUI   0
#define IPC_MIO      1
#define IPC_BUTTA  (-1)

/* Una scadenza che vuol dire «non aspettare affatto»: vedi ipc_scegli. */
#define IPC_SUBITO  ((unsigned int)-1)

typedef int (*IpcFiltro)(const IpcMessage *meta, void *dato);

/* Data e ora — deve restare identica a kernel/include/rtc.h (RtcTime)
 * e a lib/include/libc.h: attraversa l'ABI della syscall. */
typedef struct {
    unsigned int anno, mese, giorno, ora, minuto, secondo;
} RtcTime;

/* Data e ora nella forma del C standard. Duplicate a mano da
 * lib/include/time.h e lib/include/sys/time.h — questo file si compila
 * senza -I lib/include, come dice la nota in testa.
 *
 * time_t e' `long` e non `long long`: a 32 bit con segno arriva al 2038,
 * che per un sistema del 2026 e' un problema vero ma non di oggi, mentre
 * allargarlo adesso cambierebbe la dimensione di ogni struttura che lo
 * contiene. Il posto in cui cambiarlo e' questo, e va cambiato anche
 * nell'header. */
/* =============================================================================
 * ! 64 BIT E NON 32, dal kernel 0.175 — e non e' solo il 2038
 *
 * Un `time_t` a 32 bit con segno finisce il 19 gennaio 2038. Su un sistema
 * scritto nel 2026 sarebbe una scadenza scritta in partenza, ed e' la
 * ragione per cui i Linux a 32 bit sono passati a time64.
 *
 * Ma il difetto che l'ha reso urgente e' un altro, ed e' aritmetico. GCC
 * misura il tempo cosi' (gcc/timevar.cc):
 *
 *     now->wall = tv.tv_sec * 1000000000 + tv.tv_usec * 1000;
 *
 * Con tv_sec a 32 bit quella moltiplicazione TRABOCCA prima di essere
 * allargata — 1,7 miliardi per un miliardo non ci sta — e il rapporto dei
 * tempi di cc1 usciva con fasi da 18446744071 secondi, cioe' differenze
 * negative lette come senza segno. Non e' codice di GCC da correggere: e'
 * codice giusto su un time_t giusto.
 * ============================================================================= */
typedef long long time_t;

struct tm {
    int tm_sec;     /* 0..60 (il 60 e' il secondo intercalare) */
    int tm_min;     /* 0..59 */
    int tm_hour;    /* 0..23 */
    int tm_mday;    /* 1..31 */
    int tm_mon;     /* 0..11 — gennaio e' ZERO */
    int tm_year;    /* anni dal 1900 */
    int tm_wday;    /* 0..6, domenica = 0 */
    int tm_yday;    /* 0..365 */
    int tm_isdst;   /* sempre 0: EX-OS non conosce l'ora legale */

    /* ! GLI ULTIMI DUE CAMPI ESISTONO DA QUANDO SERVONO A QUALCUNO — li
     * chiede QuickJS, e stanno in POSIX dal 2024. Valgono sempre 0 e «UTC»
     * perche' EX-OS non sa in che fuso si trova, e un fuso inventato sarebbe
     * peggio che nessun campo. Il perche' per esteso e' in lib/include/libc.h,
     * accanto al gemello di questa struttura: le due definizioni vanno tenute
     * allineate a mano, come dice il commento in testa a questo file. */
    long        tm_gmtoff;
    const char *tm_zone;
};

/* ! tv_sec E' time_t, NON long, E QUESTA RIGA E' COSTATA CARA.
 *
 * Quando time_t e' passato a 64 bit questa struttura e' rimasta indietro:
 * lib/include/libc.h diceva 16 byte con un tv_sec da 8, questo file
 * scriveva 8 byte con un tv_sec da 4. La libc e il suo stesso header non
 * erano d'accordo sulla struttura che si scambiano.
 *
 * Il sintomo non nominava niente di tutto questo. gettimeofday() tornava
 * un tv_sec con la meta' bassa GIUSTA e la meta' alta piena di tv_usec,
 * cioe' un orologio grande un milione di volte il dovuto. `cc1` ci
 * calcolava sopra i tempi delle fasi, il suo autocontrollo trovava che la
 * somma delle parti superava il totale, e moriva con
 *
 *     internal compiler error: in validate_phases, at timevar.cc:553
 *
 * DOPO aver compilato — lasciando un .s con dentro solo l'intestazione.
 * Sembrava un difetto di GCC.
 *
 * La prova che lo coglie sta in bin/libctest: stampa le due meta' da 32
 * bit separate, perche' un %lld rotto avrebbe potuto mentire pure lui. */
struct timeval {
    time_t tv_sec;
    long   tv_usec;
};

/* I parametri di mmap, duplicati da kernel/include/syscall.h: e' l'ABI
 * della syscall, e cambiarla vuol dire cambiare il kernel. */
typedef struct {
    uint32_t    addr;
    uint32_t    length;
    uint32_t    prot;
    uint32_t    flags;
    int32_t     fd;
    uint32_t    offset;
} MmapParams;

#define MAP_ANONYMOUS   0x20
#ifndef MAP_SHARED                      /* gli stessi valori di lib/include/libc.h */
#define MAP_SHARED      0x01
#define MAP_PRIVATE     0x02
#define PROT_READ       0x1
#define PROT_WRITE      0x2
#endif
#define MAP_FAILED      ((void *)-1)
#define RUSAGE_SELF      0
#define RUSAGE_CHILDREN (-1)

/* Duplicata da lib/include/libc.h. ! Solo `ru_utime` e `ru_stime` vengono
 * riempiti, e il primo con un limite superiore invece che una misura: vedi
 * getrusage() piu' avanti. */
struct rusage {
    struct timeval ru_utime;
    struct timeval ru_stime;
    long ru_maxrss;
    long ru_ixrss;
    long ru_idrss;
    long ru_isrss;
    long ru_minflt;
    long ru_majflt;
    long ru_nswap;
    long ru_inblock;
    long ru_oublock;
    long ru_msgsnd;
    long ru_msgrcv;
    long ru_nsignals;
    long ru_nvcsw;
    long ru_nivcsw;
};

/* Duplicata da lib/include/libc.h come tutto il resto. ! La risoluzione
 * vera e' 10 ms: tv_nsec e' sempre un multiplo di 10 000 000. ! tv_sec e'
 * time_t dal 29 settembre 2026: vedi l'header. */
struct timespec {
    time_t tv_sec;
    long   tv_nsec;
};
#define TIME_UTC 1

/* Le convenzioni numeriche della locale. Duplicata da lib/include/libc.h:
 * ! l'ORDINE DEI CAMPI deve combaciare riga per riga, non solo i nomi —
 * qui e' il chiamante a leggere la struttura che noi riempiamo, e due
 * disposizioni diverse darebbero campi scambiati senza nessun errore. */
struct lconv {
    char *decimal_point;
    char *thousands_sep;
    char *grouping;
    char *int_curr_symbol;
    char *currency_symbol;
    char *mon_decimal_point;
    char *mon_thousands_sep;
    char *mon_grouping;
    char *positive_sign;
    char *negative_sign;
    char  int_frac_digits;
    char  frac_digits;
    char  p_cs_precedes;
    char  p_sep_by_space;
    char  n_cs_precedes;
    char  n_sep_by_space;
    char  p_sign_posn;
    char  n_sign_posn;
    char  int_p_cs_precedes;
    char  int_p_sep_by_space;
    char  int_n_cs_precedes;
    char  int_n_sep_by_space;
    char  int_p_sign_posn;
    char  int_n_sign_posn;
};

/* Attributi FAT e forma POSIX di stat: duplicati da lib/include/libc.h e
 * da lib/include/sys/stat.h. Il perche' dei due tipi affiancati sta
 * nell'header; qui basta sapere che devono restare identici. */
#define EXOS_ATTR_DIR(attr)     (((attr) & 0x10) != 0)
#define EXOS_ATTR_RDONLY(attr)  (((attr) & 0x01) != 0)

#define S_IFMT      0170000
#define S_IFDIR     0040000
#define S_IFREG     0100000
#define S_IFCHR     0020000

/* Le due macro standard, che qui dentro mancavano: c'erano solo i nomi
 * dei tipi. Vedi il commento sulle due omonime tolte in testa al file. */
#define S_ISDIR(m)  (((m) & S_IFMT) == S_IFDIR)
#define S_ISREG(m)  (((m) & S_IFMT) == S_IFREG)

/* ! I TIPI DI POSIX, non `unsigned int`: deve combaciare CAMPO PER CAMPO
 * e TIPO PER TIPO con lib/include/libc.h. Il motivo per cui i tipi contano
 * anche quando la larghezza e' la stessa sta spiegato li'. */
struct stat {
    dev_t           st_dev;
    ino_t           st_ino;
    mode_t          st_mode;
    nlink_t         st_nlink;
    uid_t           st_uid;
    gid_t           st_gid;
    off_t           st_size;
    blksize_t       st_blksize;
    blkcnt_t        st_blocks;
    time_t          st_atime;
    time_t          st_mtime;
    time_t          st_ctime;
    dev_t           st_rdev;    /* (7/11/2026) lib/include/exos_stat.h */
    struct timespec st_atim;    /* (18/11/2026) lib/include/exos_stat.h */
    struct timespec st_mtim;
    struct timespec st_ctim;
};

/* struct stat with a 64-bit st_size: stat64 & c. (lib/include/exos_stat.h) */
struct stat64 {
    dev_t           st_dev;
    ino_t           st_ino;
    mode_t          st_mode;
    nlink_t         st_nlink;
    uid_t           st_uid;
    gid_t           st_gid;
    off64_t         st_size;
    blksize_t       st_blksize;
    blkcnt_t        st_blocks;
    time_t          st_atime;
    time_t          st_mtime;
    time_t          st_ctime;
    dev_t           st_rdev;    /* (7/11/2026) lib/include/exos_stat.h */
    struct timespec st_atim;    /* (18/11/2026) lib/include/exos_stat.h */
    struct timespec st_mtim;
    struct timespec st_ctim;
};

/* Console virtuali — deve restare identica a kernel/include/syscall.h
 * (ConsoleInfo) e a lib/include/libc.h. */
typedef struct {
    unsigned int totale;
    unsigned int mia;
    unsigned int visibile;
    unsigned int fg;
} ConsoleInfo;

/* =============================================================================
 * Syscall wrappers
 * ============================================================================= */

/* Cinque argomenti: EDI e' il quinto. Serve a SYS_BOOTINSTALL, che deve
 * passare percorso, struttura, dimensione, modalita' e i nomi alternativi
 * — e non si e' voluto un numero di syscall nuovo per una variante che
 * cambia solo se scrive o no. */
/* ! @EXOS-64: GLI ARGOMENTI SONO LARGHI QUANTO UN REGISTRO (uintptr_t), non 32
 * bit: quasi sempre uno di loro e' un puntatore. A 32 bit e' lo stesso tipo di
 * prima; a 64 i registri sono RAX, RBX, RCX, RDX, RSI, RDI - gli stessi nomi
 * allargati, ed e' cosi' che il kernel li legge (le macro FR_* di idt.h). Il
 * risultato resta di 32 bit: e' un numero o un errore negativo, e le chiamate
 * che rendono un indirizzo (sbrk, mmap) lo rendono sotto i 4 GB. */
/* Il puntatore del filo (l'indirizzo del suo TCB, che il kernel scrive in
 * testa al TCB stesso). A 32 bit si legge da %gs:0; a 64 da %fs:0, che e' la
 * convenzione di x86-64 - quella per cui GCC compila le variabili __thread.
 * Sta sotto i 4 GB in tutti e due i casi, e chi lo usa lo tiene in 32 bit. */
#if defined(__x86_64__)
#define TP_LEGGI(tp) do { uintptr_t tp__; \
        __asm__ __volatile__("mov %%fs:0, %0" : "=r"(tp__)); (tp) = (unsigned int)tp__; } while (0)
#else
#define TP_LEGGI(tp) __asm__ __volatile__("movl %%gs:0, %0" : "=r"(tp))
#endif

static inline int32_t _syscall5(uint32_t n, uintptr_t a, uintptr_t b, uintptr_t c,
                                uintptr_t d, uintptr_t e)
{
    int32_t r;
    __asm__ volatile("int $0x80"
        : "=a"(r)
        : "a"(n), "b"(a), "c"(b), "d"(c), "S"(d), "D"(e)
        : "memory");
    return r;
}

static inline int32_t _syscall4(uint32_t n, uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d)
{
    int32_t r;
    __asm__ volatile("int $0x80"
        : "=a"(r)
        : "a"(n), "b"(a), "c"(b), "d"(c), "S"(d)
        : "memory");
    return r;
}

static inline int32_t _syscall3(uint32_t n, uintptr_t a, uintptr_t b, uintptr_t c)
{
    int32_t r;
    __asm__ volatile("int $0x80"
        : "=a"(r)
        : "a"(n), "b"(a), "c"(b), "d"(c)
        : "memory");
    return r;
}

static inline int32_t _syscall2(uint32_t n, uintptr_t a, uintptr_t b)
{
    return _syscall3(n, a, b, 0);
}

static inline int32_t _syscall1(uint32_t n, uintptr_t a)
{
    return _syscall3(n, a, 0, 0);
}

/* =============================================================================
 * THE LIBC'S WORDS IN THE TCB (kernel 0.393, voce 180 J)
 *
 * ! errno AND pthread_self WALKED A TABLE AT EVERY CALL, comparing each
 * thread's tp: with Firefox's hundred threads every errno was a hundred
 * compares. The kernel's TCB is now 64 bytes (TLS_TCB_SIZE) and the words
 * after the self pointer are ours: one read from %gs/%fs. Asked once with
 * SYS_TCB - an older kernel's TCB is 8 bytes and the tables stay, as before.
 * ============================================================================= */
#define SYS_TCB          315

typedef struct TcbExos {
    uintptr_t   se;     /* tp itself: what %gs:0 / %fs:0 read */
    void      **dtv;    /* __tls_get_addr: dtv[0] slots, dtv[id] the block */
    void       *filo;   /* the pthread descriptor (Filo) */
    int         err;    /* errno */
    const char *dlerr;  /* dlerror's pending message (voce 180 L 1.8) */
    char       *dltesto;/* its text, DL_TESTO bytes, made at the first error */
} TcbExos;

static volatile int g_tcb_noto;         /* 0 not asked, 1 ours, -1 an older kernel */

static TcbExos *tcb_mio(void)
{
    uintptr_t tp;

    if (__builtin_expect(g_tcb_noto <= 0, 0)) {
        if (g_tcb_noto < 0) return 0;
        g_tcb_noto = _syscall1(SYS_TCB, 0) >= (int32_t)sizeof(TcbExos) ? 1 : -1;
        if (g_tcb_noto < 0) return 0;
    }
#if defined(__x86_64__)
    __asm__ __volatile__("mov %%fs:0, %0" : "=r"(tp));
#else
    __asm__ __volatile__("movl %%gs:0, %0" : "=r"(tp));
#endif
    return (TcbExos *)tp;              /* 0: a task without a TCB */
}

/* =============================================================================
 * mem_parola — il tipo con cui si leggono quattro byte per volta
 *
 * ! LEGGERE BYTE ATTRAVERSO UN uint32_t* E' ESATTAMENTE CIO' CHE LA REGOLA DI
 * ALIASING DI C VIETA, e -O2 senza -fno-strict-aliasing e' il posto in cui
 * quella regola si paga: il compilatore ha il diritto di dare per scontato che
 * una scrittura a byte e una lettura a parola non tocchino la stessa memoria, e
 * di riordinarle. may_alias glielo toglie, dichiarandolo invece di sperare che
 * non se ne accorga. Costa una riga e toglie una classe di difetti che si
 * manifestano lontano da dove sono stati fatti.
 *
 * Serve a strlen qui sotto e a tutte le funzioni memoria piu' avanti, ed e'
 * dichiarato qui perche' il primo che lo usa e' strlen.
 * ============================================================================= */
typedef uint32_t __attribute__((__may_alias__)) mem_parola;

/* =============================================================================
 * Funzioni stringa
 * ============================================================================= */

/* ! strlen A PAROLE — il trucco di Mycroft, e perche' e' SICURO
 *
 * (v - 0x01010101) & ~v & 0x80808080 e' diverso da zero se e solo se una delle
 * quattro colonne della parola vale zero: il prestito del sottrarre uno accende
 * il bit alto di quel byte, e ~v lo tiene acceso solo dove il byte era nullo.
 * Quattro byte esaminati con tre operazioni invece che con quattro confronti.
 *
 * ! LEGGERE QUATTRO BYTE DOVE IL CHIAMANTE NE HA GARANTITI MENO SAREBBE UNA
 * LETTURA FUORI BUFFER, e la si evita in un modo solo: prima si avanza a byte
 * fino ad allineare il puntatore a quattro, POI si legge a parole. Una parola
 * allineata non attraversa mai il confine di una pagina, quindi o la pagina e'
 * la stessa da cui si stava gia' leggendo, o il byte nullo si e' gia' trovato.
 * Saltare l'allineamento fa una libreria che funziona per anni e poi prende un
 * page fault su una stringa che finisce in fondo a una pagina.
 *
 * ! LA CODA TORNA AI BYTE APPOSTA: la parola dice CHE c'e' uno zero, non DOVE.
 */
size_t strlen(const char *s)
{
    const char       *p = s;
    const mem_parola *w;

    while (((unsigned long)p & 3u) != 0) {
        if (*p == '\0') return (size_t)(p - s);
        p++;
    }

    for (w = (const mem_parola *)p;
         ((*w - 0x01010101u) & ~*w & 0x80808080u) == 0;
         w++) { }

    p = (const char *)w;
    while (*p) p++;
    return (size_t)(p - s);
}

char *strcpy(char *dst, const char *src)
{
    char *d = dst;
    while ((*d++ = *src++));
    return dst;
}

/* =============================================================================
 * strncpy — e il post-decremento che azzerava tutta la memoria
 *
 * ! QUI C'ERA UN DIFETTO CHE SI VEDEVA SOLO NEL CASO PER CUI strncpy
 * ESISTE, cioe' quando la sorgente NON ci sta in n. Le due righe erano:
 *
 *     while (n-- && (*d++ = *src++));
 *     while (n--) *d++ = '\0';
 *
 * Con una sorgente piu' corta di n il conto torna. Con una sorgente lunga
 * almeno n, il primo ciclo esce perche' `n--` VALE 0 — ma il
 * post-decremento scatta lo stesso, e n e' un size_t: da 0 passa a
 * SIZE_MAX. Il secondo ciclo si mette allora a scrivere zeri per quattro
 * miliardi di byte, e si ferma solo quando incontra una pagina non
 * mappata.
 *
 * Il sintomo non somigliava alla causa: dentro EX-OS usciva come
 *
 *     [FAULT] PID 12 '/cdrom/exos/libexec/gcc/i386-ex': page fault a
 *             0x0813b000 (pagina assente, scrittura, EIP=0x080aeef0)
 *
 * — collect2 che muore scrivendo esattamente al confine del proprio heap,
 * cioe' l'aspetto di un allocatore rotto. L'allocatore non c'entrava
 * niente: era questa funzione che gli passava sopra.
 *
 * ! La gemella larga, wcsncpy() piu' in basso, era gia' scritta bene —
 * `while (n && ...)` con il decremento DENTRO il corpo. Vale la pena
 * saperlo: quando due funzioni fanno la stessa cosa su tipi diversi, la
 * differenza fra le due e' il posto dove guardare per primo.
 * ============================================================================= */
char *strncpy(char *dst, const char *src, size_t n)
{
    char *d = dst;

    while (n > 0 && *src) { *d++ = *src++; n--; }

    /* Il riempimento con zeri fino a n e' lo standard, ed e' anche la
     * parte che tutti dimenticano — compreso il caso n == 0, in cui NON
     * si scrive niente e nemmeno il terminatore. */
    while (n > 0) { *d++ = '\0'; n--; }

    return dst;
}

int strcmp(const char *a, const char *b)
{
    while (*a && *b && *a == *b) { a++; b++; }
    return (unsigned char)*a - (unsigned char)*b;
}

/* ! QUI IL TRABOCCO DI `n` E' VOLUTO, ed e' l'opposto del difetto che
 * strncpy aveva poco piu' sopra: uscire dal ciclo con `n` passato a
 * SIZE_MAX significa «li ho confrontati tutti e n, ed erano uguali», ed e'
 * proprio cio' che il confronto con (size_t)-1 riconosce. La differenza
 * con strncpy e' che li' `n` veniva RIUSATO da un secondo ciclo, qui no.
 *
 * La stessa funzione, copiata, sta in kernel/fs/cfg.c e in bin/sh/shell.c,
 * che non possono usare la libc: se si tocca una, si toccano tutte e tre. */
int strncmp(const char *a, const char *b, size_t n)
{
    while (n-- && *a && *b && *a == *b) { a++; b++; }
    return n == (size_t)-1 ? 0 : ((unsigned char)*a - (unsigned char)*b);
}

/* Confronto senza distinzione fra maiuscole e minuscole.
 *
 * Non sono nel C standard — stanno in <strings.h>, che e' POSIX — ma le
 * chiama tutto: bfd le usa per riconoscere il nome di un'architettura
 * scritto come capita. Il confronto passa da tolower(), quindi segue le
 * regole della locale "C", l'unica che EX-OS ha: sopra il 127 non
 * converte niente, e va bene cosi' finche' i nomi restano ASCII. */
/* ffs, ffsl, ffsll: the first bit set counting from 1, 0 for 0 (POSIX;
 * D58, alsa-lib's masks - the libc had none) */
int ffs(int i)          { return __builtin_ffs(i); }
int ffsl(long i)        { return __builtin_ffsl(i); }
int ffsll(long long i)  { return __builtin_ffsll(i); }

int strcasecmp(const char *a, const char *b)
{
    while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
        a++; b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

int strncasecmp(const char *a, const char *b, size_t n)
{
    while (n && *a && tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
        a++; b++; n--;
    }
    if (n == 0) return 0;
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

/* Nella locale "C" — l'unica che EX-OS ha — l'ordine di collazione E'
 * l'ordine dei byte, quindi strcoll e strcmp sono la stessa funzione. C'e'
 * perche' chi ordina dei nomi per l'utente scrive strcoll: `nm` lo fa per
 * ordinare i simboli. */
int strcoll(const char *a, const char *b)
{
    return strcmp(a, b);
}

/* La trasformazione che rende strcmp equivalente a strcoll. Nella locale
 * "C" i due gia' coincidono, quindi qui e' una copia.
 *
 * ! RITORNA LA LUNGHEZZA DELL'ORIGINALE, non quella copiata, ed e' cio'
 * che permette al chiamante di accorgersi che il buffer era corto: se il
 * valore di ritorno e' >= n, il contenuto di dst non e' utilizzabile. Con
 * la lunghezza copiata non ci sarebbe modo di distinguere una copia
 * completa da una troncata. */
size_t strxfrm(char *dst, const char *src, size_t n)
{
    size_t len = strlen(src);
    size_t i;

    for (i = 0; i < n && i < len; i++) dst[i] = src[i];
    if (n > 0 && i < n) dst[i] = '\0';

    return len;
}

/* Il primo carattere di `s` che compare in `accetta`, o NULL. E' strcspn
 * che ritorna un puntatore invece di una lunghezza — e infatti le due si
 * usano nello stesso posto: gas ci cerca il primo separatore dentro il
 * nome di una sezione. */
char *strpbrk(const char *s, const char *accetta)
{
    for (; *s; s++) {
        const char *a;
        for (a = accetta; *a; a++)
            if (*s == *a) return (char *)s;
    }
    return NULL;
}

char *strcat(char *dst, const char *src)
{
    char *d = dst + strlen(dst);
    while ((*d++ = *src++));
    return dst;
}

/* =============================================================================
 * Multibyte and wide characters: two codesets (1 December 2026, voce 144)
 *
 * LC_CTYPE "C": a byte IS the character of the same number (ISO-8859-1),
 * nothing can be invalid. LC_CTYPE "C.UTF-8" (setlocale, newlocale): real
 * UTF-8 - overlong forms, surrogates and anything above U+10FFFF are EILSEQ,
 * a character cut between two calls waits in the mbstate_t.
 * ! WHY TWO: ExWin starts the desktop with LANG=C.UTF-8 and Qt reads names as
 * UTF-8; LibreOffice asks the libc (nl_langinfo CODESET). Until 1/12/2026
 * there was only the byte, and the same file had two names (the user chose
 * real UTF-8 in the libc). A program that never calls setlocale stays in
 * "C", as POSIX says: gas, the shell, the old ports see no change.
 * g_mb_globale is setlocale's choice, g_mb_uso uselocale's (-1: follow
 * setlocale; process-wide, see uselocale in libc_gnu.c).
 * ============================================================================= */
static int g_mb_globale = 0;
static int g_mb_uso = -1;
static int mb_utf8(void) { return g_mb_uso >= 0 ? g_mb_uso : g_mb_globale; }

/* MB_CUR_MAX of the headers: glibc's name, so code built for Linux links */
size_t __ctype_get_mb_cur_max(void) { return mb_utf8() ? 4 : 1; }

/* One character from s (n bytes), going on from *st; the result as
 * mbrtowc's. The state: bits << 4 | (length - 1) << 2 | bytes missing. */
static size_t utf8_dec(wchar_t *dst, const unsigned char *s, size_t n, int *st)
{
    unsigned int v = (unsigned int)*st, cp = v >> 4, lun = (v >> 2) & 3, manca = v & 3;
    size_t i = 0;

    if (n == 0) return (size_t)-2;
    if (manca == 0) {
        unsigned int c = s[0];
        if (c < 0x80) { if (dst) *dst = (wchar_t)c; return c ? 1 : 0; }
        if (c < 0xC2) goto male;                 /* continuation, or C0/C1: overlong */
        else if (c < 0xE0) { cp = c & 0x1F; manca = 1; }
        else if (c < 0xF0) { cp = c & 0x0F; manca = 2; }
        else if (c < 0xF5) { cp = c & 0x07; manca = 3; }
        else goto male;
        lun = manca;
        i = 1;
    }
    for (; i < n && manca; i++) {
        if ((s[i] & 0xC0) != 0x80) goto male;
        cp = (cp << 6) | (s[i] & 0x3F);
        manca--;
    }
    if (manca) { *st = (int)((cp << 4) | (lun << 2) | manca); return (size_t)-2; }
    *st = 0;
    if ((lun == 2 && cp < 0x800) || (lun == 3 && cp < 0x10000) ||
        cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) { errno = EILSEQ; return (size_t)-1; }
    if (dst) *dst = (wchar_t)cp;
    return i;                                    /* cp is never 0 here */
male:
    *st = 0;
    errno = EILSEQ;
    return (size_t)-1;
}

/* the bytes of one character into d (room for 4); -1 = no such character */
static int utf8_enc(char *d, unsigned long c)
{
    if (c < 0x80) { d[0] = (char)c; return 1; }
    if (c < 0x800) { d[0] = (char)(0xC0 | (c >> 6)); d[1] = (char)(0x80 | (c & 0x3F)); return 2; }
    if (c >= 0xD800 && c <= 0xDFFF) return -1;
    if (c < 0x10000) {
        d[0] = (char)(0xE0 | (c >> 12)); d[1] = (char)(0x80 | ((c >> 6) & 0x3F));
        d[2] = (char)(0x80 | (c & 0x3F)); return 3;
    }
    if (c <= 0x10FFFF) {
        d[0] = (char)(0xF0 | (c >> 18)); d[1] = (char)(0x80 | ((c >> 12) & 0x3F));
        d[2] = (char)(0x80 | ((c >> 6) & 0x3F)); d[3] = (char)(0x80 | (c & 0x3F)); return 4;
    }
    return -1;
}

/* With dst NULL it only counts, as the standard says. In "C" it never
 * fails (gas asks mbstowcs(NULL, name, 0) whether a name is writable). */
size_t mbstowcs(wchar_t *dst, const char *src, size_t n)
{
    size_t i = 0;

    if (src == NULL) return (size_t)-1;
    if (mb_utf8()) {
        const unsigned char *s = (const unsigned char *)src;
        int st = 0;
        for (;;) {
            wchar_t w;
            size_t r;
            if (dst && i >= n) return i;
            r = utf8_dec(&w, s, 4, &st);
            if (r == (size_t)-1 || r == (size_t)-2) { errno = EILSEQ; return (size_t)-1; }
            if (r == 0) { if (dst) dst[i] = 0; return i; }
            if (dst) dst[i] = w;
            i++;
            s += r;
        }
    }
    if (dst == NULL) return strlen(src);
    while (i < n && src[i] != '\0') {
        dst[i] = (wchar_t)(unsigned char)src[i];
        i++;
    }
    if (i < n) dst[i] = 0;
    return i;
}

/* the state of the callers that pass none, as the standard wants */
static mbstate_t g_mbrtowc_st;

size_t mbrtowc(wchar_t *dst, const char *src, size_t n, mbstate_t *stato)
{
    if (stato == NULL) stato = &g_mbrtowc_st;
    if (src == NULL) { dst = NULL; src = ""; n = 1; }
    if (mb_utf8()) return utf8_dec(dst, (const unsigned char *)src, n, &stato->__st);
    if (n == 0) return (size_t)-2;
    if (dst != NULL) *dst = (wchar_t)(unsigned char)*src;
    return (*src == '\0') ? 0 : 1;
}

size_t wcstombs(char *dst, const wchar_t *src, size_t n)
{
    size_t i = 0;

    if (src == NULL) return (size_t)-1;
    if (mb_utf8()) {
        char b[4];
        for (; *src; src++) {
            int l = utf8_enc(b, (unsigned long)*src);
            if (l < 0) { errno = EILSEQ; return (size_t)-1; }
            if (dst) {
                if (i + (size_t)l > n) return i;     /* no half characters */
                memcpy(dst + i, b, (size_t)l);
            }
            i += (size_t)l;
        }
        if (dst && i < n) dst[i] = '\0';
        return i;
    }
    if (dst == NULL) {
        while (src[i] != 0) {
            if ((unsigned long)src[i] > 0xFF) { errno = EILSEQ; return (size_t)-1; }
            i++;
        }
        return i;
    }
    while (i < n && src[i] != 0) {
        /* ! above 255 it FAILS instead of truncating: a silent truncation is
         * a wrong file name that looks right */
        if ((unsigned long)src[i] > 0xFF) { errno = EILSEQ; return (size_t)-1; }
        dst[i] = (char)(unsigned char)src[i];
        i++;
    }
    if (i < n) dst[i] = '\0';
    return i;
}

/* =============================================================================
 * mblen, mbtowc, wctomb - one character. <cstdlib> of libstdc++ does
 * `using ::mblen;`. They return int, not size_t: -1 error, 0 the NUL. Called
 * with s NULL they ask "has the encoding a shift state?": no, in both.
 * ============================================================================= */
static mbstate_t g_mbtowc_st;
int mbtowc(wchar_t *dst, const char *src, size_t n);

int mblen(const char *s, size_t n)
{
    return mbtowc(NULL, s, n);
}

int mbtowc(wchar_t *dst, const char *src, size_t n)
{
    if (src == NULL) { g_mbtowc_st.__st = 0; return 0; }
    if (n == 0) return -1;
    if (mb_utf8()) {
        size_t r = utf8_dec(dst, (const unsigned char *)src, n, &g_mbtowc_st.__st);
        if (r == (size_t)-2) { g_mbtowc_st.__st = 0; errno = EILSEQ; return -1; }
        return r == (size_t)-1 ? -1 : (int)r;
    }
    if (dst != NULL) *dst = (wchar_t)(unsigned char)*src;
    return (*src == '\0') ? 0 : 1;
}

int wctomb(char *dst, wchar_t c)
{
    if (dst == NULL) return 0;
    if (mb_utf8()) {
        int l = utf8_enc(dst, (unsigned long)c);
        if (l < 0) errno = EILSEQ;
        return l;
    }
    /* same rule as wcstombs: above 255 it fails, never truncates */
    if ((unsigned long)c > 0xFF) { errno = EILSEQ; return -1; }
    *dst = (char)(unsigned char)c;
    return 1;
}

char *strchr(const char *s, int c)
{
    while (*s && *s != (char)c) s++;
    return (*s == (char)c) ? (char *)s : NULL;
}

char *strrchr(const char *s, int c)
{
    const char *last = NULL;
    while (*s) { if (*s == (char)c) last = s; s++; }
    return (char *)last;
}

/* =============================================================================
 * Funzioni memoria
 *
 * ! QUI C'ERA UN BYTE PER VOLTA, E QUANTO COSTAVA E' STATO MISURATO.
 * `while (n--) *d++ = *s++;` in RAM non si vede — la cache assorbe, 357 MB/s —
 * ma verso il framebuffer sono 47 MB/s contro i 375 della stessa copia fatta a
 * otto byte: OTTO VOLTE. La misura e' di bin/fbprova sull'Acer Aspire 3000
 * (SiS 6330, 800x600x32), 16 settembre 2026, ed e' quella che ha giustificato
 * questa riscrittura. Il kernel la copia a parole ce l'aveva gia'
 * (kernel/arch/x86/memfun.c): era solo lo spazio utente a pagarla.
 *
 * -----------------------------------------------------------------------------
 * ! TRE STRADE, E SI SCEGLIE SULLA MISURA DEL BLOCCO, non su quella della
 * macchina:
 *
 *   sotto 32 byte          byte per volta. Un blocco corto e' il caso NORMALE
 *                          — una struttura, un nome di file, una riga — e li'
 *                          il prologo che allinea costa piu' di quanto faccia
 *                          risparmiare.
 *   da 32 byte in su       parole da 32 bit.
 *   da 256 byte in su      MMX, otto byte per store.
 *
 * ! LE DUE SOGLIE NON SONO TONDE PER CASO: sono i due punti in cui bin/memprova
 * vede le curve incrociarsi. Alzarle o abbassarle senza rifare quella misura
 * vuol dire disfare una prova gia' pagata.
 *
 * ! E SI ALLINEA LA DESTINAZIONE, NON LA SORGENTE. Su x86 un carico non
 * allineato costa poco; uno STORE non allineato che attraversa una riga di
 * cache costa, e sulla memoria video write-combining ROMPE LA COMBINAZIONE —
 * cioe' proprio il meccanismo per cui li' MMX vale il doppio. E' la scelta di
 * musl e di glibc, per questa ragione e non per tradizione.
 *
 * -----------------------------------------------------------------------------
 * ! MMX SI PUO' USARE DENTRO UNA FUNZIONE DI LIBRERIA, E NON E' OVVIO. I
 * registri MMX sono quelli dell'x87: sporcarli qui e' lecito solo perche'
 *
 *   (a) il kernel salva lo stato FPU al cambio di contesto — fnsave/fxsave con
 *       commutazione pigra via CR0_TS — quindi due processi non se li
 *       calpestano a vicenda;
 *   (b) l'ABI i386 dichiara lo stack x87 VUOTO al momento della chiamata,
 *       quindi nessun chiamante ha valori vivi li' dentro da perdere.
 *
 * E' lo stesso ragionamento che ha permesso MMX nel compositore di wserver.
 *
 * ! E SI CHIAMA emms ALLA FINE DI OGNI GIRO. Senza, la prima istruzione in
 * virgola mobile che arriva dopo — anche in un ALTRO processo, se lo scheduler
 * entra prima — trova uno stack x87 che non e' suo. E' l'errore classico di
 * MMX, e non da' nessun sintomo finche' qualcuno non usa la virgola mobile.
 *
 * ! SI GUARDA CPUID UNA VOLTA SOLA. La CPU di base e' -march=pentium-mmx,
 * quindi MMX ci sarebbe per definizione; si controlla lo stesso, perche' una
 * istruzione che non c'e' non e' un numero brutto, e' una #UD. Stessa scelta,
 * e stessa forma, di wserver.c e di fbprova.
 *
 * ! LE PAROLE SI LEGGONO CON mem_parola, che e' un uint32_t may_alias: il
 * perche' sta dove e' dichiarato, sopra le funzioni stringa.
 * ============================================================================= */

#define MEM_SOGLIA_PAROLA   32u     /* sotto: il byte per byte conviene */
#define MEM_SOGLIA_MMX     256u     /* sotto: le parole bastano         */

/* -1 = non ancora guardato. L'inizializzatore la porta in .data e non nel BSS,
 * ed e' voluto: 0 vorrebbe dire «gia' guardato, e MMX non c'e'», cioe' il
 * ripiego a byte per sempre su una macchina che MMX ce l'ha. */
static int g_mem_mmx = -1;

#if defined(__x86_64__)
/* @EXOS-64: a 64 bit niente MMX a mano. Le due funzioni qui sotto sono scritte
 * per i registri a 32 bit, e su un processore a 64 bit la copia a parole (di
 * otto byte) fa gia' il lavoro. mem_ha_mmx dice di no e il resto non cambia. */
static int  mem_ha_mmx(void) { return 0; }
static void mem_copia_mmx(unsigned char *d, const unsigned char *s, unsigned int b) { (void)d; (void)s; (void)b; }
static void mem_riempi_mmx(unsigned char *d, const unsigned long long *q, unsigned int b) { (void)d; (void)q; (void)b; }
#else
static int mem_ha_mmx(void)
{
    unsigned int a, b, c, d;

    if (g_mem_mmx >= 0) return g_mem_mmx;

    __asm__ __volatile__("cpuid"
                         : "=a"(a), "=b"(b), "=c"(c), "=d"(d)
                         : "a"(1));
    g_mem_mmx = (d & (1u << 23)) ? 1 : 0;
    return g_mem_mmx;
}

/* Copia a blocchi di 64 byte. La destinazione e' gia' allineata a otto; la
 * sorgente puo' non esserlo, e movq non se ne lamenta (l'allineamento lo
 * pretende movdqa di SSE, non MMX). */
static void mem_copia_mmx(unsigned char *d, const unsigned char *s,
                          unsigned int blocchi)
{
    __asm__ __volatile__(
        "1:\n\t"
        "movq   0(%1), %%mm0\n\t"
        "movq   8(%1), %%mm1\n\t"
        "movq  16(%1), %%mm2\n\t"
        "movq  24(%1), %%mm3\n\t"
        "movq  32(%1), %%mm4\n\t"
        "movq  40(%1), %%mm5\n\t"
        "movq  48(%1), %%mm6\n\t"
        "movq  56(%1), %%mm7\n\t"
        "movq  %%mm0,  0(%0)\n\t"
        "movq  %%mm1,  8(%0)\n\t"
        "movq  %%mm2, 16(%0)\n\t"
        "movq  %%mm3, 24(%0)\n\t"
        "movq  %%mm4, 32(%0)\n\t"
        "movq  %%mm5, 40(%0)\n\t"
        "movq  %%mm6, 48(%0)\n\t"
        "movq  %%mm7, 56(%0)\n\t"
        "addl  $64, %0\n\t"
        "addl  $64, %1\n\t"
        "decl  %2\n\t"
        "jnz   1b\n\t"
        "emms"
        : "+r"(d), "+r"(s), "+r"(blocchi)
        :
        : "memory", "cc");
}

/* Riempimento a blocchi di 64 byte, con la parola gia' replicata negli otto
 * byte di *q. */
static void mem_riempi_mmx(unsigned char *d, const unsigned long long *q,
                           unsigned int blocchi)
{
    __asm__ __volatile__(
        "movq  (%2), %%mm0\n\t"
        "1:\n\t"
        "movq  %%mm0,  0(%0)\n\t"
        "movq  %%mm0,  8(%0)\n\t"
        "movq  %%mm0, 16(%0)\n\t"
        "movq  %%mm0, 24(%0)\n\t"
        "movq  %%mm0, 32(%0)\n\t"
        "movq  %%mm0, 40(%0)\n\t"
        "movq  %%mm0, 48(%0)\n\t"
        "movq  %%mm0, 56(%0)\n\t"
        "addl  $64, %0\n\t"
        "decl  %1\n\t"
        "jnz   1b\n\t"
        "emms"
        : "+r"(d), "+r"(blocchi)
        : "r"(q)
        : "memory", "cc");
}
#endif /* MMX */

void *memset(void *dst, int c, size_t n)
{
    uint8_t *d = (uint8_t *)dst;
    uint8_t  v = (uint8_t)c;

    if (n >= MEM_SOGLIA_PAROLA) {
        uint32_t parola;

        while (((unsigned long)d & 7u) != 0) { *d++ = v; n--; }

        parola = ((uint32_t)v << 24) | ((uint32_t)v << 16) |
                 ((uint32_t)v << 8)  |  (uint32_t)v;

        if (n >= MEM_SOGLIA_MMX && mem_ha_mmx()) {
            unsigned long long q = ((unsigned long long)parola << 32) | parola;
            unsigned int blocchi = (unsigned int)(n >> 6);

            mem_riempi_mmx(d, &q, blocchi);
            d += (size_t)blocchi << 6;
            n -= (size_t)blocchi << 6;
        }

        while (n >= 4) {
            *(mem_parola *)d = parola;
            d += 4; n -= 4;
        }
    }

    while (n--) *d++ = v;
    return dst;
}

void *memcpy(void *dst, const void *src, size_t n)
{
    uint8_t       *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;

    if (n >= MEM_SOGLIA_PAROLA) {
        while (((unsigned long)d & 7u) != 0) { *d++ = *s++; n--; }

        if (n >= MEM_SOGLIA_MMX && mem_ha_mmx()) {
            unsigned int blocchi = (unsigned int)(n >> 6);

            if (blocchi) {
                mem_copia_mmx(d, s, blocchi);
                d += (size_t)blocchi << 6;
                s += (size_t)blocchi << 6;
                n -= (size_t)blocchi << 6;
            }
        }

        while (n >= 4) {
            *(mem_parola *)d = *(const mem_parola *)s;
            d += 4; s += 4; n -= 4;
        }
    }

    while (n--) *d++ = *s++;
    return dst;
}

/* ! memmove DEVE FUNZIONARE ANCHE QUANDO LE DUE ZONE SI SOVRAPPONGONO: copiando
 * in avanti su una sovrapposizione si riscrivono i byte che non si sono ancora
 * letti. In avanti non c'e' niente da inventare — e' memcpy — e all'indietro le
 * parole si possono usare lo stesso, purche' si scenda a blocchi interi.
 *
 * ! E ALL'INDIETRO E' SICURO PROPRIO PERCHE' dst > src: si scrive sempre a un
 * indirizzo PIU' ALTO di quello che si dovra' ancora leggere, quindi il blocco
 * appena scritto non puo' coprire byte non ancora presi. Se fosse dst < src
 * varrebbe il contrario, e infatti quel caso finisce in memcpy. */
void *memmove(void *dst, const void *src, size_t n)
{
    uint8_t       *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;

    if (d == s || n == 0) return dst;
    if (d < s) return memcpy(dst, src, n);

    d += n;
    s += n;

    if (n >= MEM_SOGLIA_PAROLA) {
        while (((unsigned long)d & 3u) != 0) { *--d = *--s; n--; }

        while (n >= 4) {
            d -= 4; s -= 4; n -= 4;
            *(mem_parola *)d = *(const mem_parola *)s;
        }
    }

    while (n--) *--d = *--s;
    return dst;
}

/* ! IL CONFRONTO A PAROLE SI FERMA SULLA PRIMA PAROLA DIVERSA E POI TORNA AI
 * BYTE, e non e' un ripiego: memcmp deve rendere il segno del PRIMO byte
 * diverso, e quale sia dentro la parola lo dice solo il confronto a byte. La
 * parola serve a saltare in fretta tutto cio' che e' uguale, che nel caso
 * normale e' quasi tutto. */
int memcmp(const void *a, const void *b, size_t n)
{
    const uint8_t *pa = (const uint8_t *)a;
    const uint8_t *pb = (const uint8_t *)b;

    if (n >= MEM_SOGLIA_PAROLA) {
        while (n >= 4) {
            if (*(const mem_parola *)pa != *(const mem_parola *)pb) break;
            pa += 4; pb += 4; n -= 4;
        }
    }

    while (n--) {
        if (*pa != *pb) return (int)*pa - (int)*pb;
        pa++; pb++;
    }
    return 0;
}

/* =============================================================================
 * STDIO — flussi bufferizzati
 *
 * ! COSA C'ERA PRIMA. putchar() faceva una SYSCALL PER CARATTERE, e
 * printf() chiamava putchar() per ogni carattere formattato: una riga di
 * ottanta colonne costava ottanta cambi di contesto, e su una console con
 * lo specchio seriale a 38400 baud si vedeva a occhio nudo. Non c'era
 * nessun FILE*: leggere un file significava open/read/close a mano, con il
 * proprio buffer, in ogni programma che ne avesse bisogno.
 *
 * -----------------------------------------------------------------------
 * LA POLITICA DI BUFFERING, che e' la sola decisione non ovvia qui
 *
 * stdout e stderr sono bufferizzati DENTRO la singola chiamata e svuotati
 * alla sua fine (flag _F_AUTO). Cioe': un printf costa una syscall invece
 * di ottanta, ma verso l'esterno il comportamento e' identico a prima —
 * quando printf ritorna, i byte sono usciti.
 *
 * NON e' il line buffering di Unix, ed e' una scelta contro corrente che
 * vale la pena spiegare. Con il line buffering, tutto cio' che non finisce
 * con '\n' resta nel buffer: il prompt della shell ("ex-os:/> ") sparirebbe
 * fino alla riga successiva, e un programma che disegna a schermo — gfedit
 * — mostrerebbe l'ultima riga incompleta solo dopo il tasto seguente. Unix
 * se la cava perche' la lettura da stdin svuota stdout per convenzione;
 * qui pero' gfedit NON legge da stdin (parla via IPC con il servizio kbd),
 * quindi quella convenzione non lo salverebbe. Svuotare a fine chiamata
 * elimina la classe di problemi e conserva quasi tutto il guadagno.
 *
 * I FILE su disco sono invece bufferizzati per davvero (4 KB): li' nessuno
 * guarda lo schermo, e una write() per fputc renderebbe inutile l'intero
 * strato.
 *
 * -----------------------------------------------------------------------
 * UN FLUSSO ALLA VOLTA LEGGE O SCRIVE, NON ENTRAMBI
 *
 * Un FILE aperto "r+" tiene un buffer solo. Passare da lettura a scrittura
 * richiede fseek() o fflush(), come impone anche il C standard: qui la
 * regola e' applicata invece che documentata e basta — una write dopo una
 * read senza riposizionare scriverebbe dove e' arrivato il buffer, non
 * dove crede il chiamante.
 * ============================================================================= */

#define _F_LETT     0x0001  /* aperto in lettura            */
#define _F_SCRIT    0x0002  /* aperto in scrittura          */
#define _F_EOF      0x0004
#define _F_ERR      0x0008
#define _F_AUTO     0x0010  /* svuota alla fine di ogni chiamata */
#define _F_MIO      0x0020  /* buffer allocato da noi: free alla chiusura */
#define _F_INSCRIT  0x0040  /* il buffer contiene byte da scrivere */
#define _F_APPEND   0x0080

struct _FILE {
    int             fd;
    unsigned        flag;
    unsigned char  *buf;
    size_t          dim;    /* capacita' del buffer            */
    size_t          pos;    /* byte consumati (R) o accumulati (W) */
    size_t          fine;   /* byte validi nel buffer (solo R) */
    /* ! QUATTRO CARATTERI DI ungetc, NON UNO (30 settembre 2026). Uno e' il
     * minimo che il C garantisce, ma la shell di SpiderMonkey ne rimette tre
     * di fila (guarda se il file comincia col BOM dell'UTF-8) e con uno solo
     * gli ultimi due si perdevano: ogni file JavaScript arrivava al parser
     * senza i primi due caratteri. La glibc ne tiene di piu'; qui quattro. */
    int             rimessi;    /* quanti ce ne sono in pila */
    unsigned char   pila[4];    /* l'ultimo rimesso e' il primo a uscire */
    /* The stream lock (24 October 2026): see flockfile below. */
    volatile int    lucch;      /* the three-state futex, 0 = free     */
    unsigned int    padrone;    /* thread holding it, 0 = nobody       */
    int             conta;      /* how many times it holds it          */
    /* open_memstream (7 November 2026, lib/libc_gnu.c): when mem_dove is
     * set the stream writes into mem instead of a descriptor. */
    char          **mem_dove;   /* the caller's pointer to the bytes   */
    size_t         *mem_quanti; /* the caller's count                  */
    char           *mem;        /* the bytes, always '\0'-terminated   */
    size_t          mem_cap, mem_fine, mem_pos;
};

#define STDIN_BUF_SIZE  512     /* quanto una riga del driver kbd */
#define FILE_BUF_SIZE   4096

static unsigned char buf_stdin[STDIN_BUF_SIZE];
static unsigned char buf_stdout[512];
static unsigned char buf_stderr[128];

static FILE f_stdin  = { 0, _F_LETT,             buf_stdin,  STDIN_BUF_SIZE, 0, 0, 0 };
static FILE f_stdout = { 1, _F_SCRIT | _F_AUTO,  buf_stdout, sizeof(buf_stdout), 0, 0, 0 };
static FILE f_stderr = { 2, _F_SCRIT | _F_AUTO,  buf_stderr, sizeof(buf_stderr), 0, 0, 0 };

FILE *stdin  = &f_stdin;
FILE *stdout = &f_stdout;
FILE *stderr = &f_stderr;

/* I flussi aperti, per svuotarli tutti all'uscita. Un programma che
 * scrive un file e poi chiama exit() senza fclose() deve trovare il file
 * scritto: e' la trappola classica dei buffer, e la si chiude qui invece
 * di chiederlo a ogni chiamante. */
/* ! NO CEILING ON OPEN STREAMS (7 November 2026). The list had 16 places,
 * and the 17th stream opened was not in it: exit() did not flush it, and a
 * program that wrote a file without fclose lost the end of it. Now it grows
 * with the streams; if malloc fails the stream works, unlisted, as before. */
static FILE **flussi = 0;
static int    n_flussi = 0;
static int    cap_flussi = 0;

/* =============================================================================
 * ! EVERY STREAM HAS ITS LOCK (24 October 2026, kernel 0.277).
 *
 * It had none: buffer, position and flags were moved by whoever called, and
 * two threads printing on stderr together - Gecko logs from dozens - could
 * write the same byte of the buffer, or empty it twice. POSIX wants every
 * stdio function to behave as if it took flockfile() on its stream, and lets
 * a program hold it across several calls to keep its lines whole.
 *
 * ! THE LOCK IS RECURSIVE, because the public functions call each other
 * (fread uses fgetc, vfscanf uses ftell, fread and fseek) and a program may
 * call fprintf while holding flockfile. The holder is the thread pointer, read
 * from %gs/%fs without a system call; only a task without a TCB pays getpid.
 *
 * ! THE LIST LOCK IS NEVER TAKEN WHILE HOLDING A STREAM: fclose and freopen
 * let their stream go before touching the list, fflush(NULL) takes the list
 * first and then each stream. One order only, or two threads deadlock.
 * ============================================================================= */
void mutex_prendi(volatile int *m);
void mutex_lascia(volatile int *m);
int  mutex_prova(volatile int *m);
static int filo_id(void);
static volatile int g_flussi_m = 0;

static unsigned int flusso_chi(void)
{
    unsigned int tp;

    TP_LEGGI(tp);
    return tp ? tp : (unsigned int)filo_id();
}

void flockfile(FILE *f)
{
    unsigned int io;

    if (f == NULL) return;
    io = flusso_chi();
    if (f->padrone == io) { f->conta++; return; }
    mutex_prendi(&f->lucch);
    f->padrone = io;
    f->conta   = 1;
}

int ftrylockfile(FILE *f)
{
    unsigned int io;

    if (f == NULL) return -1;
    io = flusso_chi();
    if (f->padrone == io) { f->conta++; return 0; }
    if (!mutex_prova(&f->lucch)) return -1;
    f->padrone = io;
    f->conta   = 1;
    return 0;
}

void funlockfile(FILE *f)
{
    if (f == NULL || f->conta <= 0) return;
    if (--f->conta > 0) return;
    f->padrone = 0;
    mutex_lascia(&f->lucch);
}

/* fork's child (voce 180 C): every stream lock another thread held at the
 * fork is set free - that thread does not exist here, and the child's first
 * printf waited for it for ever. The forking thread's own holds stay (it is
 * in the middle of flockfile...funlockfile), with the child's identity. Not
 * taken before the fork, as glibc: a thread asleep in fgets(stdin) holds its
 * stream until a line comes, and fork would wait with it. A buffer that
 * thread was filling stays as it was, as on glibc. Called with g_flussi_m
 * held by fork, so the list stands still. */
#ifndef EXOS_LIBC_SO     /* the floppy's libc.so has no fork */
static void flussi_nel_figlio(unsigned int io_prima)
{
    unsigned int io = flusso_chi();
    int          i;

    for (i = -3; i < n_flussi; i++) {
        FILE *g = i == -3 ? stdin : i == -2 ? stdout : i == -1 ? stderr : flussi[i];

        if (g == NULL) continue;
        if (g->conta > 0 && g->padrone == io_prima) {
            g->padrone = io;
            continue;
        }
        g->padrone = 0;
        g->conta   = 0;
        g->lucch   = 0;
    }
}
#endif

static void registra_flusso(FILE *f)
{
    mutex_prendi(&g_flussi_m);
    if (n_flussi == cap_flussi) {
        int    nuova = cap_flussi ? cap_flussi * 2 : 16;
        FILE **n = (FILE **)realloc(flussi, (size_t)nuova * sizeof(FILE *));
        if (n) { flussi = n; cap_flussi = nuova; }
    }
    if (n_flussi < cap_flussi) flussi[n_flussi++] = f;
    mutex_lascia(&g_flussi_m);
}

static void dimentica_flusso(FILE *f)
{
    int i;

    mutex_prendi(&g_flussi_m);
    for (i = 0; i < n_flussi; i++) {
        if (flussi[i] == f) {
            flussi[i] = flussi[--n_flussi];
            break;
        }
    }
    mutex_lascia(&g_flussi_m);
}

/* Scrive sul descrittore tutto cio' che il buffer ha accumulato. */
#ifndef EXOS_LIBC_SO
static int  memstream_scarica(FILE *f);              /* lib/libc_gnu.c */
static long memstream_dove(FILE *f);
static int  memstream_vai(FILE *f, long off, int da);
#endif

static int scarica(FILE *f)
{
    size_t scritti = 0;

#ifndef EXOS_LIBC_SO
    if (f->mem_dove) return (f->flag & _F_INSCRIT) ? memstream_scarica(f) : (f->pos = 0, 0);
#endif
    if (!(f->flag & _F_INSCRIT) || f->pos == 0) { f->pos = 0; return 0; }

    while (scritti < f->pos) {
        int32_t n = _syscall3(SYS_WRITE, (uint32_t)f->fd,
                              (uintptr_t)(f->buf + scritti),
                              (uint32_t)(f->pos - scritti));
        /* Una write parziale non e' un errore: si insiste. Una che ritorna
         * zero o meno lo e', e insistere sarebbe un ciclo infinito. */
        if (n <= 0) { f->flag |= _F_ERR; f->pos = 0; return -1; }
        scritti += (size_t)n;
    }

    f->pos = 0;
    return 0;
}

/* Riempie il buffer di lettura. Ritorna 0, -1 a fine file o errore. */
static int riempi(FILE *f)
{
    int32_t n;

    if (f->pos < f->fine) return 0;
    if (!(f->flag & _F_LETT)) { f->flag |= _F_ERR; return -1; }

    n = _syscall3(SYS_READ, (uint32_t)f->fd, (uintptr_t)f->buf,
                  (uint32_t)f->dim);
    if (n < 0)  { f->flag |= _F_ERR; return -1; }
    if (n == 0) { f->flag |= _F_EOF; return -1; }

    f->pos  = 0;
    f->fine = (size_t)n;
    return 0;
}

/* Da chiamare in uscita da ogni funzione pubblica che ha scritto. */
static void auto_scarica(FILE *f)
{
    if (f->flag & _F_AUTO) scarica(f);
}

static int mette(FILE *f, unsigned char c)
{
    if (!(f->flag & _F_SCRIT)) { f->flag |= _F_ERR; return -1; }

    /* Passaggio da lettura a scrittura: il buffer di lettura contiene
     * byte gia' presi dal kernel e non ancora consumati, e la posizione
     * vera del file e' piu' avanti di cosi'. Si riporta indietro il
     * descrittore, o la scrittura finirebbe dopo i byte scartati. */
    if (!(f->flag & _F_INSCRIT)) {
        if (f->fine > f->pos) {
            _syscall3(SYS_LSEEK, (uint32_t)f->fd,
                      (uint32_t)(int32_t)-(int32_t)(f->fine - f->pos), 1);
        }
        f->pos = f->fine = 0;
        f->flag |= _F_INSCRIT;
    }

    if (f->pos >= f->dim && scarica(f) != 0) return -1;

    f->buf[f->pos++] = c;
    return (int)c;
}

int fputc(int c, FILE *f)
{
    int r;

    if (f == NULL) return -1;
    flockfile(f);
    r = mette(f, (unsigned char)c);
    auto_scarica(f);
    funlockfile(f);
    return r;
}

int putc(int c, FILE *f) { return fputc(c, f); }

/* The _unlocked forms: for whoever already holds flockfile. */
int fputc_unlocked(int c, FILE *f)
{
    int r;

    if (f == NULL) return -1;
    r = mette(f, (unsigned char)c);
    auto_scarica(f);
    return r;
}
int putc_unlocked(int c, FILE *f) { return fputc_unlocked(c, f); }
int putchar_unlocked(int c) { return fputc_unlocked(c, stdout); }

int putchar(int c)
{
    return fputc(c, stdout);
}

int fputs(const char *s, FILE *f)
{
    int n = 0;

    if (s == NULL || f == NULL) return -1;
    flockfile(f);
    while (*s) {
        if (mette(f, (unsigned char)*s++) < 0) { n = -1; break; }
        n++;
    }
    auto_scarica(f);
    funlockfile(f);
    return n;
}

int puts(const char *s)
{
    int n;

    if (s == NULL) s = "(null)";
    n = 0;
    flockfile(stdout);
    while (s[n]) { if (mette(stdout, (unsigned char)s[n]) < 0) break; n++; }
    mette(stdout, '\n');
    auto_scarica(stdout);
    funlockfile(stdout);
    return n;
}

size_t fwrite(const void *ptr, size_t dim, size_t n, FILE *f)
{
    const unsigned char *p = (const unsigned char *)ptr;
    size_t tot, i;

    if (ptr == NULL || f == NULL || dim == 0 || n == 0) return 0;

    tot = dim * n;
    flockfile(f);
    for (i = 0; i < tot; i++) {
        if (mette(f, p[i]) < 0) break;
    }
    auto_scarica(f);
    funlockfile(f);
    return i / dim;
}

/* fgetc without the lock: fread, fgets and gets take it once outside. */
int fgetc_unlocked(FILE *f)
{
    if (f == NULL) return -1;

    if (f->rimessi > 0) return (int)f->pila[--f->rimessi];

    if (f->flag & _F_INSCRIT) { scarica(f); f->flag &= ~(unsigned)_F_INSCRIT; }
    if (riempi(f) != 0) return -1;

    return (int)f->buf[f->pos++];
}
int getc_unlocked(FILE *f) { return fgetc_unlocked(f); }
int getchar_unlocked(void) { return fgetc_unlocked(stdin); }

int fgetc(FILE *f)
{
    int c;

    if (f == NULL) return -1;
    flockfile(f);
    c = fgetc_unlocked(f);
    funlockfile(f);
    return c;
}

int getc(FILE *f) { return fgetc(f); }

int getchar(void)
{
    return fgetc(stdin);
}

int ungetc(int c, FILE *f)
{
    /* Fino a quattro caratteri: vedi struct _FILE. */
    if (f == NULL || c < 0) return -1;
    flockfile(f);
    if (f->rimessi >= 4) { funlockfile(f); return -1; }
    f->pila[f->rimessi++] = (unsigned char)c;
    f->flag &= ~(unsigned)_F_EOF;
    funlockfile(f);
    return c;
}

size_t fread(void *ptr, size_t dim, size_t n, FILE *f)
{
    unsigned char *p = (unsigned char *)ptr;
    size_t tot, i = 0;

    if (ptr == NULL || f == NULL || dim == 0 || n == 0) return 0;

    tot = dim * n;
    flockfile(f);
    while (i < tot) {
        int c = fgetc_unlocked(f);
        if (c < 0) break;
        p[i++] = (unsigned char)c;
    }
    funlockfile(f);
    return i / dim;
}

char *fgets(char *buf, int max, FILE *f)
{
    int i = 0, c;

    if (buf == NULL || max <= 0 || f == NULL) return NULL;

    flockfile(f);
    while (i < max - 1) {
        c = fgetc_unlocked(f);
        if (c < 0) break;
        buf[i++] = (char)c;
        if (c == '\n') break;
    }
    funlockfile(f);

    buf[i] = '\0';
    return (i > 0) ? buf : NULL;
}

/* gets() di EX-OS NON e' la gets() del C: prende la dimensione del buffer
 * (quindi non e' quella insicura) e toglie il fine riga. Firma e
 * comportamento restano quelli che i programmi di /bin gia' usano —
 * NULL su riga vuota compresa. */
char *gets(char *buf, int max)
{
    int i = 0, c;

    if (buf == NULL || max <= 0) return NULL;

    flockfile(stdin);
    while (i < max - 1 && (c = fgetc_unlocked(stdin)) >= 0 && c != '\n') {
        buf[i++] = (char)c;
    }
    funlockfile(stdin);
    buf[i] = '\0';
    return (i > 0) ? buf : NULL;
}

int fflush(FILE *f)
{
    int i, r = 0;

    /* fflush(NULL) svuota tutto, come da C standard. */
    if (f == NULL) {
        mutex_prendi(&g_flussi_m);
        for (i = -2; i < n_flussi; i++) {
            FILE *g = i == -2 ? stdout : i == -1 ? stderr : flussi[i];
            flockfile(g);
            if (scarica(g) != 0) r = -1;
            funlockfile(g);
        }
        mutex_lascia(&g_flussi_m);
        return r;
    }

    flockfile(f);
    r = scarica(f);
    funlockfile(f);
    return r;
}

int feof(FILE *f)      { return (f && (f->flag & _F_EOF))  ? 1 : 0; }
int ferror(FILE *f)    { return (f && (f->flag & _F_ERR))  ? 1 : 0; }
void clearerr(FILE *f)
{
    if (!f) return;
    flockfile(f);
    f->flag &= ~(unsigned)(_F_EOF | _F_ERR);
    funlockfile(f);
}
int fileno(FILE *f)    { return f ? f->fd : -1; }

/* <stdio_ext.h> (18 November 2026, GNU nano): gnulib asks these instead of
 * touching the fields itself; without __fseterr its fseterr.c is an #error */
size_t __fbufsize(FILE *f)   { return f ? f->dim : 0; }
size_t __fpending(FILE *f)   { return (f && (f->flag & _F_INSCRIT)) ? f->pos : 0; }
size_t __freadahead(FILE *f)
{
    if (!f || (f->flag & _F_INSCRIT)) return 0;
    return (f->fine > f->pos ? f->fine - f->pos : 0) + (size_t)f->rimessi;
}
int __freadable(FILE *f)     { return (f && (f->flag & _F_LETT))  ? 1 : 0; }
int __fwritable(FILE *f)     { return (f && (f->flag & _F_SCRIT)) ? 1 : 0; }
int __freading(FILE *f)
{
    if (!f) return 0;
    if (!(f->flag & _F_SCRIT)) return (f->flag & _F_LETT) ? 1 : 0;
    return (f->flag & _F_LETT) && !(f->flag & _F_INSCRIT) && (f->fine > 0 || f->rimessi);
}
int __fwriting(FILE *f)
{
    if (!f) return 0;
    if (!(f->flag & _F_LETT)) return (f->flag & _F_SCRIT) ? 1 : 0;
    return (f->flag & _F_INSCRIT) ? 1 : 0;
}
int __flbf(FILE *f)          { return (f && (f->flag & _F_AUTO)) ? 1 : 0; }
void __fpurge(FILE *f)
{
    if (!f) return;
    flockfile(f);
    f->pos = 0; f->fine = 0; f->rimessi = 0;
    f->flag &= ~(unsigned)_F_INSCRIT;
    funlockfile(f);
}
void __fseterr(FILE *f)
{
    if (!f) return;
    flockfile(f);
    f->flag |= _F_ERR;
    funlockfile(f);
}
int __fsetlocking(FILE *f, int tipo) { (void)f; (void)tipo; return 1; /* INTERNAL */ }
void _flushlbf(void)         { fflush(NULL); }


/* ! THE WHOLE MODE STRING, NOT TWO CHARACTERS (voce 180 A, 15 December
 * 2026): "rb+", "wb+" and "ab+" are C's own spellings of "r+b"..., and
 * looking at modo[1] alone opened "rb+" READ-ONLY - every write failed. After
 * the first letter any order of + b x e, up to ",ccs=..." (no wide streams
 * here); other letters are skipped as glibc and musl skip them ("rt" of code
 * from Windows must open), a bad first letter is EINVAL. 'x' is C11's O_EXCL,
 * 'e' POSIX 2024's O_CLOEXEC. *apri gets open()'s flags, the return the
 * stream's own (_F_*), 0 for a bad mode. */
static unsigned int modo_flusso(const char *modo, int *apri)
{
    unsigned int fl;
    int          o, piu = 0, excl = 0, cloexec = 0;
    const char  *c;

    if (modo == NULL) { errno = EINVAL; return 0; }
    for (c = modo + 1; *c && *c != ','; c++) {
        if      (*c == '+') piu = 1;
        else if (*c == 'x') excl = 1;
        else if (*c == 'e') cloexec = 1;
    }
    switch (modo[0]) {
    case 'r': o = piu ? O_RDWR : O_RDONLY;                          fl = _F_LETT;  break;
    case 'w': o = (piu ? O_RDWR : O_WRONLY) | O_CREAT | O_TRUNC;    fl = _F_SCRIT; break;
    case 'a': o = (piu ? O_RDWR : O_WRONLY) | O_CREAT | O_APPEND;   fl = _F_SCRIT | _F_APPEND; break;
    default:  errno = EINVAL; return 0;
    }
    if (excl) o |= 0x80;                 /* O_EXCL (<fcntl.h>, kernel 0.330) */
    if (cloexec) o |= 0x80000;           /* O_CLOEXEC (kernel 0.349) */
    if (piu) fl |= (modo[0] == 'r') ? _F_SCRIT : _F_LETT;
    if (apri) *apri = o;
    return fl;
}

FILE *fdopen(int fd, const char *modo)
{
    FILE        *f;
    unsigned int fl;

    if (fd < 0) { errno = EBADF; return NULL; }
    fl = modo_flusso(modo, NULL);
    if (fl == 0) return NULL;

    f = (FILE *)malloc(sizeof(FILE));
    if (f == NULL) return NULL;

    f->buf = (unsigned char *)malloc(FILE_BUF_SIZE);
    if (f->buf == NULL) { free(f); return NULL; }

    f->fd      = fd;
    f->dim     = FILE_BUF_SIZE;
    f->pos     = 0;
    f->fine    = 0;
    f->rimessi = 0;
    f->flag    = _F_MIO;
    f->lucch   = 0;         /* malloc does not clear it */
    f->padrone = 0;
    f->conta   = 0;
    f->mem_dove = 0;
    f->mem_quanti = 0;
    f->mem = 0;
    f->mem_cap = f->mem_fine = f->mem_pos = 0;

    f->flag |= fl;

    registra_flusso(f);
    return f;
}

FILE *fopen(const char *path, const char *modo)
{
    int   flags = 0;
    int   fd;
    FILE *f;

    if (path == NULL) { errno = EINVAL; return NULL; }
    if (modo_flusso(modo, &flags) == 0) return NULL;

    fd = _syscall3(SYS_OPEN, (uintptr_t)path, (uint32_t)flags, 0);
    if (fd < 0) { errno = -fd; return NULL; }

    f = fdopen(fd, modo);
    if (f == NULL) { _syscall1(SYS_CLOSE, (uint32_t)fd); return NULL; }

    /* "a" scrive sempre in coda: ci si posiziona subito, cosi' anche una
     * ftell() fatta prima della prima scrittura dice la verita'. */
    if (f->flag & _F_APPEND) _syscall3(SYS_LSEEK, (uint32_t)fd, 0, 2);

    return f;
}

/* Riapre un flusso GIA' ESISTENTE su un altro file, tenendo lo stesso
 * FILE*. Serve a chi ha gia' consegnato il puntatore a qualcun altro e non
 * puo' cambiarlo — il caso classico e' `freopen("/log", "w", stderr)`, e
 * infatti il primo a chiederla e' stato fopen_unlocked.c di libiberty.
 *
 * ! IL DESCRITTORE PUO' CAMBIARE NUMERO. Su Unix freopen() riusa lo
 * stesso fd (chiude e riapre sullo stesso numero); qui si chiude e si
 * apre, quindi il numero e' quello che capita. Per stdout e stderr la
 * differenza si sente: dopo una freopen su stdout, il descrittore 1 NON e'
 * piu' il file — chi lo scrive con write(1, ...) invece che con printf
 * scrive altrove. Farlo davvero vorrebbe dire una dup2 dopo l'apertura, e
 * si potra' fare adesso che dup2 c'e'; non lo si e' fatto perche' nessuno
 * dei due casi d'uso in vista mescola i due livelli. */
int dup3(int vecchio, int nuovo, int flag);
int fcntl(int fd, int cmd, ...);

/* ! THE STREAM KEEPS ITS DESCRIPTOR NUMBER (voce 180 B, 15 December 2026), as
 * glibc's freopen: the new file is opened, then dup3 puts it on the old
 * number. Before, freopen("log", "w", stderr) left descriptor 2 on the
 * terminal and stderr on a new 3 - every child (and write(2, ...)) still
 * wrote to the screen. ISO C: the old stream is closed even when the open
 * fails, and NULL comes back. path NULL changes the mode of the same file
 * (POSIX): the access the descriptor has must allow it (EBADF otherwise),
 * O_APPEND follows the mode. */
FILE *freopen(const char *path, const char *modo, FILE *f)
{
    unsigned int fl;
    int          apri, vecchio, nuovo;

    if (f == NULL || modo == NULL) { errno = EINVAL; return NULL; }
    fl = modo_flusso(modo, &apri);
    if (fl == 0) return NULL;

    /* what was waiting goes out BEFORE the descriptor changes */
    flockfile(f);
    scarica(f);
    vecchio = f->fd;

    if (path == NULL) {
        int ora = fcntl(vecchio, 3 /* F_GETFL */);
        int acc = ora & 3;
        if (ora < 0 || ((fl & _F_LETT) && acc == O_WRONLY) || ((fl & _F_SCRIT) && acc == O_RDONLY)) {
            funlockfile(f);
            if (ora >= 0) errno = EBADF;
            return NULL;
        }
        fcntl(vecchio, 4 /* F_SETFL */, (ora & ~O_APPEND) | (apri & O_APPEND));
        if (apri & 0x80000) fcntl(vecchio, 2 /* F_SETFD */, 1 /* FD_CLOEXEC */);
    } else {
        nuovo = (int)_syscall3(SYS_OPEN, (uintptr_t)path, (uint32_t)apri, 0);
        if (nuovo < 0) {
            errno = -nuovo;
            if (vecchio >= 0) _syscall1(SYS_CLOSE, (uint32_t)vecchio);
            f->fd = -1;
            f->flag |= _F_ERR;
            funlockfile(f);
            return NULL;
        }
        if (vecchio >= 0 && nuovo != vecchio) {
            if (dup3(nuovo, vecchio, apri & 0x80000) < 0) {
                int e = errno;
                _syscall1(SYS_CLOSE, (uint32_t)nuovo);
                _syscall1(SYS_CLOSE, (uint32_t)vecchio);
                f->fd = -1;
                f->flag |= _F_ERR;
                funlockfile(f);
                errno = e;
                return NULL;
            }
            _syscall1(SYS_CLOSE, (uint32_t)nuovo);
        } else {
            vecchio = nuovo;
        }
    }

    f->fd      = vecchio;
    f->flag    = fl | (f->flag & (_F_MIO | _F_AUTO));
    f->pos     = 0;
    f->fine    = 0;
    f->rimessi = 0;
    funlockfile(f);
    return f;
}

int fclose(FILE *f)
{
    int r = 0;

    if (f == NULL) return -1;

    flockfile(f);
    if (scarica(f) != 0) r = -1;

    /* =====================================================================
     * ! SU stdin, stdout E stderr SI SVUOTA E BASTA — NON SI CHIUDE.
     *
     * Il kernel rifiuta close() sui descrittori 0, 1 e 2 di proposito:
     * lascerebbe il processo senza un posto dove dire che qualcosa e'
     * andato storto (vedi kernel/syscall/syscall_impl.c). La conseguenza
     * era che fclose(stdout) tornava -1, e i programmi scritti bene —
     * quelli che l'esito lo GUARDANO — lo trattavano come un guasto.
     *
     * Ci e' cascato `cc1`, che alla fine di ogni compilazione fa
     *
     *     if (ferror (stdout) || fclose (stdout))
     *         fatal_error (input_location, "%s: %m", "stdout");
     *
     * e moriva con «cc1: fatal error: stdout: descrittore non valido»
     * DOPO aver fatto tutto il lavoro. Il sintomo non nominava la causa in
     * nessun modo: sembrava un difetto del compilatore.
     *
     * Chi chiama fclose(stdout) alla fine del programma sta dicendo «ho
     * finito, svuota»: quello si puo' fare, e riesce. Il descrittore resta
     * aperto, che e' esattamente cio' che il kernel vuole garantire.
     * ===================================================================== */
    if (f->fd > 2) {
        if (_syscall1(SYS_CLOSE, (uint32_t)f->fd) < 0) r = -1;
    }
    funlockfile(f);         /* before the list: see flockfile */

    dimentica_flusso(f);

    if (f->flag & _F_MIO) {
        free(f->buf);
        free(f);
    }
    return r;
}

long ftell(FILE *f)
{
    int32_t k;
    long    dove;

    if (f == NULL) return -1;

    flockfile(f);
#ifndef EXOS_LIBC_SO
    if (f->mem_dove) { dove = memstream_dove(f); funlockfile(f); return dove; }
#endif
    k = _syscall3(SYS_LSEEK, (uint32_t)f->fd, 0, 1);   /* SEEK_CUR */
    if (k < 0) { funlockfile(f); errno = -k; return -1; }

    /* Il descrittore e' avanti rispetto alla posizione logica di quanto
     * resta nel buffer di lettura, e indietro di quanto e' accumulato nel
     * buffer di scrittura. Restituire la posizione del kernel senza questa
     * correzione e' l'errore che fa scrivere gli indici sbagliati in ogni
     * formato di file che li contiene. */
    if (f->flag & _F_INSCRIT) dove = (long)k + (long)f->pos;
    else dove = (long)k - (long)(f->fine - f->pos) - f->rimessi;
    funlockfile(f);
    return dove;
}

int fseek(FILE *f, long off, int whence)
{
    int32_t r;

    if (f == NULL) return -1;

    flockfile(f);
#ifndef EXOS_LIBC_SO
    if (f->mem_dove) { r = memstream_vai(f, off, whence); funlockfile(f); return r; }
#endif
    if (f->flag & _F_INSCRIT) {
        if (scarica(f) != 0) { funlockfile(f); return -1; }
        f->flag &= ~(unsigned)_F_INSCRIT;
    } else if (whence == 1 /* SEEK_CUR */) {
        /* Stessa correzione di ftell: uno spostamento RELATIVO deve
         * partire da dove crede il chiamante, non da dove e' arrivata la
         * lettura anticipata. */
        off -= (long)(f->fine - f->pos) + f->rimessi;
    }

    f->pos = f->fine = 0;
    f->rimessi = 0;
    f->flag &= ~(unsigned)_F_EOF;

    r = _syscall3(SYS_LSEEK, (uint32_t)f->fd, (uint32_t)off, (uint32_t)whence);
    funlockfile(f);
    if (r < 0) { errno = -r; return -1; }
    return 0;
}

void rewind(FILE *f)
{
    flockfile(f);
    fseek(f, 0, 0);
    clearerr(f);
    funlockfile(f);
}

/* =============================================================================
 * fgetpos, fsetpos — ftell/fseek con un'altra faccia
 *
 * Su EX-OS non aggiungono niente: la posizione E' un numero. Esistono
 * perche' su un sistema con codifiche a stato variabile non lo sarebbe, e
 * perche' <cstdio> della libstdc++ le dichiara. ! Ritornano 0/-1, non la
 * posizione: chi le confonde con ftell legge sempre "inizio del file".
 * ============================================================================= */
int fgetpos(FILE *f, fpos_t *pos)
{
    long p;

    if (f == NULL || pos == NULL) { errno = EINVAL; return -1; }

    p = ftell(f);
    if (p < 0) return -1;

    *pos = (fpos_t)p;
    return 0;
}

int fsetpos(FILE *f, const fpos_t *pos)
{
    if (f == NULL || pos == NULL) { errno = EINVAL; return -1; }
    return fseek(f, (long)*pos, 0 /* SEEK_SET */);
}

/* =============================================================================
 * setbuf, setvbuf — ! CI SONO MA NON CAMBIANO NIENTE
 *
 * La politica di bufferizzazione di EX-OS e' decisa e documentata piu'
 * sopra (4 KB sui file, svuotamento a fine chiamata su stdout/stderr), e
 * non e' regolabile: i buffer stanno DENTRO la struttura FILE, non
 * allocati a parte, quindi non c'e' niente da sostituire.
 *
 * ! setvbuf RITORNA DIVERSO DA ZERO — «non l'ho fatto» — invece di
 * fingere. Un programma che chiede _IONBF e riceve 0 andrebbe avanti
 * convinto che ogni putc sia gia' arrivato a destinazione, e su un log di
 * debug quella e' esattamente la differenza fra vedere l'ultima riga prima
 * di un crash e non vederla.
 *
 * L'unico caso che si accetta e' la richiesta che gia' descrive cio' che
 * facciamo: _IOFBF con dimensione uguale alla nostra. Dire di no a quella
 * sarebbe rifiutare di aver fatto cio' che si e' fatto.
 * ============================================================================= */
int setvbuf(FILE *f, char *buf, int modo, size_t dim)
{
    (void)buf;

    if (f == NULL) { errno = EINVAL; return -1; }

    if (modo == 0 /* _IOFBF */ && dim == FILE_BUF_SIZE) return 0;

    errno = ENOSYS;
    return -1;
}

/* ! Non ritorna niente per definizione, quindi NON PUO' dire che non ha
 * funzionato. E' il motivo per cui lo standard stesso raccomanda setvbuf,
 * ed e' il motivo per cui qui non fa proprio niente invece di provarci. */
void setbuf(FILE *f, char *buf)
{
    (void)f;
    (void)buf;
}

/* =============================================================================
 * NOTA STORICA — getchar() e il TTY orientato alla riga (luglio 2026)
 *
 * getchar() faceva _syscall3(SYS_READ, 0, &c, 1), cioe' chiedeva UN byte
 * allo stdin. Il TTY di EX-OS pero' non e' orientato al carattere: il
 * servizio kbd accumula la riga e la consegna intera su Invio (vedi
 * drivers/kbd/kbd.c). Una read() da 1 byte faceva consumare al driver
 * l'INTERA riga per poi consegnarne un solo carattere: tutto il resto
 * veniva buttato, e gets() restituiva solo il primo carattere di ogni riga
 * digitata.
 *
 * Il rimedio di allora era un buffer di riga privato di getchar(). Da
 * agosto 2026 quel buffer NON esiste piu' come caso speciale: e' il
 * buffer di stdin, cioe' lo stesso meccanismo di qualunque altro flusso.
 * La proprieta' che contava — una read() per riga, non per carattere —
 * resta, e adesso vale anche per fgets() e fread().
 * ============================================================================= */

/* =============================================================================
 * IL FORMATTATORE, UNO SOLO PER TUTTE LE printf
 *
 * Supporta:  %d %i %u %x %X %o %c %s %p %%
 *   flag     '-' (sinistra), '0' (zeri), '+' e ' ' (segno), '#' (0x/0)
 *   ampiezza  numero oppure '*'
 *   precisione '.' numero oppure '.*'  (cifre minime, o lunghezza massima
 *              per %s)
 *   modificatori di lunghezza  h hh l ll z
 *
 * PERCHE' UNO SOLO. printf, fprintf, sprintf e snprintf differiscono per
 * DOVE finiscono i caratteri, non per come si formattano: con quattro
 * copie, il giorno che si corregge la larghezza di campo si corregge in
 * una sola e le altre tre restano sbagliate. Qui la destinazione e' una
 * struttura `Uscita` e il resto e' condiviso.
 *
 * LA VIRGOLA MOBILE C'E' da agosto 2026: %f, %e, %g e %a con le loro
 * maiuscole. Prima consumavano l'argomento e stampavano "<float>" —
 * bastava finche' nessuno stampava numeri, e il primo a farlo e' stato
 * cc1, il cui rapporto dei tempi usciva cosi':
 *
 *     phase setup : <float> (<float>%)   985k
 *
 * ! LE CIFRE SIGNIFICATIVE SI FERMANO A 19, E OLTRE SI STAMPANO ZERI.
 * Un `double` porta al massimo 17 cifre decimali di informazione, il
 * `long double` a 80 bit ne porta 19: quello che c'e' oltre non e' un
 * dato dell'utente, e' l'espansione esatta del valore BINARIO. glibc la
 * stampa (con un'aritmetica a precisione arbitraria), noi no:
 *
 *     printf("%.30f", 0.1)
 *       glibc  0.100000000000000005551115123126
 *       EX-OS  0.100000000000000000000000000000
 *
 * Le prime 17 cifre coincidono, che e' tutto cio' che 0.1 contiene. La
 * differenza si vede solo chiedendo piu' cifre di quante il numero ne
 * abbia, e allora e' bene che si veda.
 *
 * I NUMERI A 64 BIT sono formattati con una divisione fatta a mano
 * (div64_10 e simili). Non e' pedanteria: dividere un uint64_t sull'i386
 * fa chiamare al compilatore __udivdi3 di libgcc, e i programmi di EX-OS
 * si linkano con -nostdlib e SENZA libgcc — l'errore sarebbe al link, non
 * a runtime.
 * ============================================================================= */


/* =============================================================================
 * Conversione di un `long double` in cifre decimali
 *
 * ! SI SCALA CON UNA TABELLA DI POTENZE, NON DIVIDENDO PER 10 IN CICLO.
 * Portare 1e300 nell'intervallo [0.1, 1) dividendo per dieci vuol dire
 * TRECENTO divisioni, e ognuna arrotonda: l'errore si accumula e le
 * ultime cifre escono sbagliate. Con la tabella (1e1, 1e2, 1e4, ... 1e256)
 * bastano nove moltiplicazioni, cioe' nove arrotondamenti invece di
 * trecento.
 *
 * ! SI LAVORA IN `long double`. Su i386 e' l'x87 a 80 bit, con 64 bit di
 * mantissa: 19 cifre decimali. Fare gli stessi conti in `double` ne
 * lascerebbe 15-16, cioe' meno di quante ne ha il numero da stampare, e
 * l'ultima cifra di un %.17g uscirebbe sbagliata.
 * ============================================================================= */
#define CIFRE_MAX  24       /* capienza del buffer, riporto compreso */

/* ! DICIOTTO, ED E' UN NUMERO MISURATO NON STIMATO. Oltre questa soglia
 * le cifre che escono dalla scalatura non sono piu' quelle del numero: la
 * moltiplicazione per le potenze di dieci arrotonda, e l'errore affiora
 * proprio in coda. Provato confrontando ld_cifre() con glibc su una
 * dozzina di valori: fino a 18 nessuna discordanza, a 19 la prima, a 22
 * cinque.
 *
 * Il caso che l'ha fatto vedere: 1234567890123456.0 con %.6f dava
 * "1234567890123456.000012" — dodici millesimi comparsi dal nulla su un
 * valore ESATTO, perche' si chiedevano 22 cifre a un numero che ne porta
 * 16. Oltre la soglia si stampano zeri, che e' l'unica cosa vera che si
 * puo' dire. */
#define CIFRE_UTILI 18

static const long double g_pot10[] = {
    1e1L, 1e2L, 1e4L, 1e8L, 1e16L, 1e32L, 1e64L, 1e128L, 1e256L
};

/* Scompone v > 0 in cifre[] ed esponente: v = 0.d1d2d3... * 10^(*exp10).
 * Produce esattamente `quante` cifre (<= CIFRE_MAX), gia' arrotondate. */
static void ld_cifre(long double v, char *cifre, int quante, int *exp10)
{
    int e = 0, i;

    if (quante > CIFRE_MAX) quante = CIFRE_MAX;

    /* Scala verso il basso: v >= 1 */
    if (v >= 1.0L) {
        for (i = 8; i >= 0; i--) {
            while (v >= g_pot10[i]) { v /= g_pot10[i]; e += (1 << i); }
        }
    }
    /* Scala verso l'alto: v < 0.1 */
    else {
        for (i = 8; i >= 0; i--) {
            while (v * g_pot10[i] < 1.0L && v != 0.0L) {
                v *= g_pot10[i];
                e -= (1 << i);
            }
        }
    }

    /* ! LA SCALATURA PUO' SBAGLIARE DI UNO per l'arrotondamento
     * dell'ultima moltiplicazione: si corregge dopo, guardando il valore
     * vero invece di fidarsi del conto. */
    while (v >= 1.0L) { v /= 10.0L; e++; }
    while (v < 0.1L && v != 0.0L) { v *= 10.0L; e--; }

    /* Estrazione: una cifra in piu' di quelle chieste, per arrotondare. */
    for (i = 0; i < quante + 1 && i < CIFRE_MAX; i++) {
        int d;

        v *= 10.0L;
        d = (int)v;
        if (d < 0) d = 0;
        if (d > 9) d = 9;
        cifre[i] = (char)('0' + d);
        v -= (long double)d;
    }

    /* =====================================================================
     * ! ARROTONDAMENTO AL PARI, non "mezzo verso l'alto".
     *
     * Con la regola ingenua (>= 5 sale) 2.5 con %.0f darebbe 3, e lo
     * standard dice 2: il modo di arrotondamento predefinito e' "al piu'
     * vicino, e a parita' al PARI". Non e' pedanteria — sommare una
     * colonna di valori arrotondati sempre verso l'alto accumula un
     * errore che cresce col numero di righe, mentre al pari gli scarti
     * si compensano.
     *
     * La parita' si guarda solo quando il resto e' ESATTAMENTE mezzo:
     * cifra di guardia '5' e niente dopo. Se dopo c'e' qualcosa — anche
     * un solo bit — il valore e' sopra la meta' e sale comunque.
     * `v` qui e' proprio quel resto.
     * ===================================================================== */
    if (i > quante &&
        (cifre[quante] > '5' ||
         (cifre[quante] == '5' &&
          (v != 0.0L || (quante > 0 && ((cifre[quante-1] - '0') & 1)))))) {
        int k = quante - 1;

        while (k >= 0) {
            if (cifre[k] != '9') { cifre[k]++; break; }
            cifre[k] = '0';
            k--;
        }
        /* Riporto uscito in testa: 999 -> 1000, e l'esponente sale. */
        if (k < 0) {
            for (k = quante - 1; k > 0; k--) cifre[k] = cifre[k-1];
            cifre[0] = '1';
            e++;
        }
    }

    cifre[quante] = '\0';
    *exp10 = e;
}

/* Vero per NaN: e' l'unico valore diverso da se stesso. */
static int ld_e_nan(long double v) { return v != v; }

static int ld_e_inf(long double v)
{
    return v > 1.7976931348623157e308L || v < -1.7976931348623157e308L;
}

/* Compone la rappresentazione di v in `out` secondo `conv` ('f','e','g'),
 * precisione `prec`, e i flag. Ritorna la lunghezza. `out` deve avere
 * almeno 512 byte. */
static int ld_formatta(char *out, long double v, char conv, int prec,
                       int alt, int maiuscolo)
{
    char cifre[CIFRE_MAX + 2];
    int  n = 0;
    int  negativo = 0;

    if (v < 0.0L) { negativo = 1; v = -v; }

    if (ld_e_nan(v)) {
        const char *s = maiuscolo ? "NAN" : "nan";
        while (*s) out[n++] = *s++;
        out[n] = '\0';
        return n;   /* il segno di un NaN non significa niente: non si stampa */
    }
    if (ld_e_inf(v)) {
        const char *s = maiuscolo ? "INF" : "inf";
        if (negativo) out[n++] = '-';
        while (*s) out[n++] = *s++;
        out[n] = '\0';
        return n;
    }

    if (prec < 0) prec = 6;

    /* --- %g: decide fra %e e %f, poi toglie gli zeri finali --- */
    if (conv == 'g') {
        int p = (prec == 0) ? 1 : prec;
        int e;

        if (v == 0.0L) e = 0;
        else {
            int volute = (p > CIFRE_UTILI) ? CIFRE_UTILI : p;
            ld_cifre(v, cifre, volute, &e);
            e = e - 1;
        }

        /* La regola dello standard: notazione scientifica se l'esponente
         * e' sotto -4 o non minore della precisione. */
        if (e < -4 || e >= p) {
            n = ld_formatta(out, negativo ? -v : v, 'e', p - 1, alt, maiuscolo);
        } else {
            n = ld_formatta(out, negativo ? -v : v, 'f', p - 1 - e, alt, maiuscolo);
        }

        if (!alt) {
            /* Zeri finali e punto orfano: %g li toglie, a meno di '#'. */
            int punto = -1, fine = n, k;

            for (k = 0; k < n; k++) if (out[k] == '.') { punto = k; break; }
            if (punto >= 0) {
                for (k = 0; k < n; k++)
                    if (out[k] == 'e' || out[k] == 'E') { fine = k; break; }
                k = fine - 1;
                while (k > punto && out[k] == '0') k--;
                if (k == punto) k--;
                if (fine < n) {
                    int j, d = fine - (k + 1);
                    for (j = fine; j < n; j++) out[j - d] = out[j];
                    n -= d;
                } else {
                    n = k + 1;
                }
                out[n] = '\0';
            }
        }
        return n;
    }

    if (negativo) out[n++] = '-';

    /* --- %e --- */
    if (conv == 'e') {
        int e, k, ae, sig = CIFRE_MAX;

        if (v == 0.0L) {
            for (k = 0; k < CIFRE_MAX; k++) cifre[k] = '0';
            cifre[CIFRE_MAX] = '\0';
            e = 1;
        } else {
            int volute = prec + 1;

            if (volute > CIFRE_UTILI) volute = CIFRE_UTILI;
            ld_cifre(v, cifre, volute, &e);
            sig = volute;
        }
        ae = e - 1;

        out[n++] = cifre[0];
        if (prec > 0 || alt) out[n++] = '.';
        for (k = 0; k < prec; k++) out[n++] = (k + 1 < sig) ? cifre[k+1] : '0';

        out[n++] = maiuscolo ? 'E' : 'e';
        out[n++] = (ae < 0) ? '-' : '+';
        if (ae < 0) ae = -ae;
        /* ! ALMENO DUE CIFRE DI ESPONENTE, come dice lo standard: "1e+5"
         * e' sbagliato, va scritto "1e+05". */
        if (ae >= 100) {
            out[n++] = (char)('0' + ae / 100);
            out[n++] = (char)('0' + (ae / 10) % 10);
            out[n++] = (char)('0' + ae % 10);
        } else {
            out[n++] = (char)('0' + ae / 10);
            out[n++] = (char)('0' + ae % 10);
        }
        out[n] = '\0';
        return n;
    }

    /* --- %f --- */
    {
        int e, k, sig;

        if (v == 0.0L) {
            out[n++] = '0';
            if (prec > 0 || alt) {
                out[n++] = '.';
                for (k = 0; k < prec; k++) out[n++] = '0';
            }
            out[n] = '\0';
            return n;
        }

        /* Cifre significative utili: quelle prima della virgola piu' la
         * precisione, limitate a quante il numero ne contiene davvero. */
        ld_cifre(v, cifre, CIFRE_UTILI, &e);
        sig = CIFRE_UTILI;

        /* ! RIESTRAZIONE CON L'ARROTONDAMENTO AL POSTO GIUSTO. La prima
         * chiamata serviva solo a sapere l'esponente: arrotondare a 22
         * cifre e poi troncare a `prec` darebbe 2.4999... -> 2.4 invece
         * di 2.5. Ora si chiede esattamente il numero di cifre che
         * finiranno stampate. */
        {
            int volute = e + prec;

            if (volute < 0) volute = 0;
            if (volute > CIFRE_UTILI) volute = CIFRE_UTILI;
            if (volute == 0) {
                /* Il numero e' interamente sotto la precisione chiesta:
                 * resta zero, ma va deciso se arrotonda a 1 nell'ultima
                 * posizione. */
                long double resto = v;
                int         sale;

                ld_cifre(v, cifre, 1, &e);
                sig = 1;

                /* Stessa regola del pari: la cifra implicita davanti e'
                 * uno zero, che e' pari — quindi 0.5 con %.0f resta 0.
                 * Serve pero' sapere se dopo il '5' c'era altro, e
                 * ld_cifre non lo dice: si riguarda il valore originale
                 * contro mezzo nell'ultima posizione utile. */
                sale = 0;
                if (e + prec == 0) {
                    long double meta = 0.5L;
                    int k;

                    for (k = 0; k < prec; k++) meta /= 10.0L;
                    if (resto > meta) sale = 1;
                }

                if (sale) {
                    cifre[0] = '1';
                    e = -prec + 1;
                } else if (e + prec <= 0) {
                    cifre[0] = '0';
                    e = 1;
                }
            } else {
                ld_cifre(v, cifre, volute, &e);
                sig = volute;
            }
        }

        if (e <= 0) {
            out[n++] = '0';
        } else {
            for (k = 0; k < e; k++)
                out[n++] = (k < sig) ? cifre[k] : '0';
        }

        if (prec > 0 || alt) {
            out[n++] = '.';
            for (k = 0; k < prec; k++) {
                int idx = e + k;

                if (idx < 0 || idx >= sig) out[n++] = '0';
                else                       out[n++] = cifre[idx];
            }
        }
        out[n] = '\0';
        return n;
    }
}

typedef struct {
    FILE   *f;      /* destinazione a flusso... */
    char   *buf;    /* ...oppure a buffer del chiamante */
    size_t  max;    /* capacita' del buffer, terminatore compreso */
    size_t  n;      /* caratteri PRODOTTI, anche oltre la capacita' */
} Uscita;

static void u_car(Uscita *u, char c)
{
    if (u->f != NULL) {
        mette(u->f, (unsigned char)c);
    } else if (u->buf != NULL && u->max > 0 && u->n + 1 < u->max) {
        u->buf[u->n] = c;
    }
    /* Si conta comunque: snprintf deve dire quanto SAREBBE servito, ed e'
     * l'unico modo che ha il chiamante di accorgersi del troncamento. */
    u->n++;
}

static void u_ripeti(Uscita *u, char c, int n)
{
    while (n-- > 0) u_car(u, c);
}

/* Divisione di un intero a 64 bit per una base piccola, a mano.
 * Algoritmo classico a spostamenti: un bit per giro, dal piu' alto. */
static uint64_t div64(uint64_t n, uint32_t d, uint32_t *resto)
{
    uint64_t q = 0;
    uint32_t r = 0;
    int      i;

    for (i = 63; i >= 0; i--) {
        r = (r << 1) | (uint32_t)((n >> i) & 1u);
        if (r >= d) { r -= d; q |= ((uint64_t)1u << i); }
    }
    if (resto) *resto = r;
    return q;
}

/* Converte a ritroso da `fine` (che ospita il terminatore) e ritorna il
 * puntatore alla prima cifra. */
static char *u_conv(uint64_t v, unsigned base, int maiuscole, char *fine)
{
    static const char giu[] = "0123456789abcdef";
    static const char su[]  = "0123456789ABCDEF";
    const char *cifre = maiuscole ? su : giu;
    char *p = fine;

    *p = '\0';
    if (v == 0) { *--p = '0'; return p; }

    while (v > 0) {
        uint32_t r;
        v = div64(v, base, &r);
        *--p = cifre[r];
    }
    return p;
}

/* =============================================================================
 * ! POSITIONAL ARGUMENTS, %1$s (voce 180 G). Translations swap the order of
 * the arguments ("%1$s di %2$s" becomes "%2$s's %1$s" in English): gettext,
 * GTK, GIMP and ExOffice in Italian pass such strings to printf, and
 * formatta() printed "%1" and took the arguments out of step. POSIX: when
 * the format has "N$", a first walk learns each argument's type, they are
 * read in order into a table, and the conversions take theirs from it; a
 * conversion without N$ in such a format takes the next one (as glibc).
 * Without '$' nothing changes. NO %n, positional or not: it writes through
 * an argument, the classic vehicle of format-string attacks.
 * ============================================================================= */
enum { PK_NIENTE, PK_INT, PK_LONG, PK_LLONG, PK_DOUBLE, PK_LDOUBLE, PK_PTR };
typedef union { long long ll; double d; long double ld; void *p; } ArgPos;
#define POS_SUBITO  16          /* on the stack; more are allocated */

/* "N$" at *pf: N (1 or more) and *pf past it; otherwise 0, *pf unmoved */
static int pos_numero(const char **pf)
{
    const char *f = *pf;
    int         n = 0;

    if (*f < '1' || *f > '9') return 0;
    while (*f >= '0' && *f <= '9') {
        n = n * 10 + (*f++ - '0');
        if (n > 1000000) return 0;
    }
    if (*f != '$') return 0;
    *pf = f + 1;
    return n;
}

static int pos_tipo(char spec, int lungo)
{
    switch (spec) {
        case 'd': case 'i': case 'u': case 'x': case 'X': case 'o':
            return lungo >= 2 ? PK_LLONG : lungo == 1 ? PK_LONG : PK_INT;
        case 'c':
            return PK_INT;
        case 'f': case 'F': case 'e': case 'E': case 'g': case 'G':
            return lungo == 3 ? PK_LDOUBLE : PK_DOUBLE;
        case 's': case 'p':
            return PK_PTR;
    }
    return PK_NIENTE;
}

/* The first walk: the highest argument number if the format has an N$,
 * else 0; tipi[1..cap] get the types (the rest is only counted). The same
 * parsing as formatta, the same order: the stars' arguments before the
 * conversion's own. */
static int pos_tipi(const char *fmt, unsigned char *tipi, int cap)
{
    int seq = 0, max = 0, usa = 0;

#define POS_METTI(i, t) do { int i_ = (i); if (i_ > max) max = i_; \
                             if (i_ <= cap) tipi[i_] = (unsigned char)(t); } while (0)
    while (*fmt) {
        int  n, m, lungo = 0;
        char spec;

        if (*fmt++ != '%') continue;
        if ((n = pos_numero(&fmt)) != 0) usa = 1;
        while (*fmt == '-' || *fmt == '0' || *fmt == '+' || *fmt == ' ' || *fmt == '#') fmt++;
        if (*fmt == '*') {
            fmt++;
            if ((m = pos_numero(&fmt)) != 0) usa = 1; else m = ++seq;
            POS_METTI(m, PK_INT);
        } else while (*fmt >= '0' && *fmt <= '9') fmt++;
        if (*fmt == '.') {
            fmt++;
            if (*fmt == '*') {
                fmt++;
                if ((m = pos_numero(&fmt)) != 0) usa = 1; else m = ++seq;
                POS_METTI(m, PK_INT);
            } else while (*fmt >= '0' && *fmt <= '9') fmt++;
        }
        for (;;) {
            if      (*fmt == 'l') { lungo++;   fmt++; }
            else if (*fmt == 'h') { fmt++; }
            else if (*fmt == 'z' || *fmt == 't') { lungo = 1; fmt++; }
            else if (*fmt == 'j') { lungo = 2; fmt++; }
            else if (*fmt == 'L') { lungo = 3; fmt++; }
            else break;
        }
        spec = *fmt;
        if (spec == '\0') break;
        fmt++;
        if (pos_tipo(spec, lungo) == PK_NIENTE) continue;   /* %% and unknown: nothing taken */
        if (n == 0) n = ++seq;
        POS_METTI(n, pos_tipo(spec, lungo));
    }
#undef POS_METTI
    return usa ? max : 0;
}

/* Reads arguments 1..max in order, each by its type (a number no conversion
 * names is taken as an int, as glibc). */
static void pos_leggi(ArgPos *a, const unsigned char *tipi, int max, __builtin_va_list args)
{
    int i;

    for (i = 1; i <= max; i++)
        switch (tipi[i]) {
            case PK_LONG:    a[i - 1].ll = __builtin_va_arg(args, long);        break;
            case PK_LLONG:   a[i - 1].ll = __builtin_va_arg(args, long long);   break;
            case PK_DOUBLE:  a[i - 1].d  = __builtin_va_arg(args, double);      break;
            case PK_LDOUBLE: a[i - 1].ld = __builtin_va_arg(args, long double); break;
            case PK_PTR:     a[i - 1].p  = __builtin_va_arg(args, void *);      break;
            default:         a[i - 1].ll = __builtin_va_arg(args, int);         break;
        }
}

static int formatta_conv(Uscita *u, const char *fmt, __builtin_va_list args, ArgPos *pos);

static int formatta(Uscita *u, const char *fmt, __builtin_va_list args)
{
    unsigned char  tipi_s[POS_SUBITO + 1], *tipi = tipi_s;
    ArgPos         pos_s[POS_SUBITO], *pos = pos_s;
    int            max, n;

    if (strchr(fmt, '$') == NULL || (max = pos_tipi(fmt, NULL, 0)) == 0)
        return formatta_conv(u, fmt, args, NULL);
    if (max > POS_SUBITO) {
        tipi = (unsigned char *)malloc((size_t)max + 1);
        pos  = (ArgPos *)malloc((size_t)max * sizeof(ArgPos));
        if (tipi == NULL || pos == NULL) {
            free(tipi); free(pos);
            return formatta_conv(u, fmt, args, NULL);   /* no memory: as before */
        }
    }
    memset(tipi, PK_NIENTE, (size_t)max + 1);
    (void)pos_tipi(fmt, tipi, max);
    pos_leggi(pos, tipi, max, args);
    n = formatta_conv(u, fmt, args, pos);
    if (tipi != tipi_s) { free(tipi); free(pos); }
    return n;
}

/* The arguments: from the table when the format is positional (`pos`),
 * else the next one. */
#define ARG_I(T)    (pos ? (T)pos[nr - 1].ll : __builtin_va_arg(args, T))
#define ARG_D(T)    (pos ? (T)pos[nr - 1].d  : __builtin_va_arg(args, T))
#define ARG_LD(T)   (pos ? (T)pos[nr - 1].ld : __builtin_va_arg(args, T))
#define ARG_P(T)    (pos ? (T)pos[nr - 1].p  : __builtin_va_arg(args, T))

static int formatta_conv(Uscita *u, const char *fmt, __builtin_va_list args, ArgPos *pos)
{
    int seq = 0;                /* the next argument for a conversion without N$ */

    while (*fmt) {
        int  sinistra = 0, zeri = 0, segno = 0, spazio = 0, alt = 0;
        int  ampiezza = 0, precisione = -1;
        int  lungo = 0;             /* 1 = long, 2 = long long, 3 = long double */
        int  nr = 0;                /* positional: this conversion's argument */
        char spec;

        if (*fmt != '%') { u_car(u, *fmt++); continue; }
        fmt++;
        if (pos) nr = pos_numero(&fmt);

        for (;;) {
            if      (*fmt == '-') { sinistra = 1; fmt++; }
            else if (*fmt == '0') { zeri     = 1; fmt++; }
            else if (*fmt == '+') { segno    = 1; fmt++; }
            else if (*fmt == ' ') { spazio   = 1; fmt++; }
            else if (*fmt == '#') { alt      = 1; fmt++; }
            else break;
        }

        if (*fmt == '*') {
            fmt++;
            if (pos) {
                int m = pos_numero(&fmt);
                ampiezza = (int)pos[(m ? m : ++seq) - 1].ll;
            } else
                ampiezza = __builtin_va_arg(args, int);
            if (ampiezza < 0) { sinistra = 1; ampiezza = -ampiezza; }
        } else {
            while (*fmt >= '0' && *fmt <= '9') ampiezza = ampiezza * 10 + (*fmt++ - '0');
        }

        if (*fmt == '.') {
            fmt++;
            precisione = 0;
            if (*fmt == '*') {
                fmt++;
                if (pos) {
                    int m = pos_numero(&fmt);
                    precisione = (int)pos[(m ? m : ++seq) - 1].ll;
                } else
                    precisione = __builtin_va_arg(args, int);
            } else {
                while (*fmt >= '0' && *fmt <= '9')
                    precisione = precisione * 10 + (*fmt++ - '0');
            }
            if (precisione < 0) precisione = -1;
        }

        for (;;) {
            if      (*fmt == 'l') { lungo++;  fmt++; }
            else if (*fmt == 'h') { fmt++; }        /* h/hh: promossi a int */
            else if (*fmt == 'z') { lungo = 1; fmt++; }
            /* ! 'j' (intmax_t, long long) AND 't' (ptrdiff_t, long): without
             * them "%jd" printed nothing for the number and took it as the
             * argument of the next %s -- Valkey's INFO persistence
             * ("rdb_last_save_time:%jd") died of SIGSEGV on the clock read
             * as a pointer. */
            else if (*fmt == 'j') { lungo = 2; fmt++; }
            else if (*fmt == 't') { lungo = 1; fmt++; }
            /* 'L' vale solo per la virgola mobile: dice `long double`.
             * Si usa lo stesso contatore perche' i due insiemi di
             * conversioni non si sovrappongono — %Ld non esiste. */
            else if (*fmt == 'L') { lungo = 3; fmt++; }
            else break;
        }

        spec = *fmt;
        if (spec == '\0') { u_car(u, '%'); break; }
        fmt++;
        if (pos && nr == 0 && pos_tipo(spec, lungo) != PK_NIENTE) nr = ++seq;

        switch (spec) {
            case 'd': case 'i': {
                char      tmp[24];
                char     *p;
                uint64_t  uv;
                int       neg = 0;
                int       len, pad, prefisso = 0;

                if (lungo >= 2) {
                    long long v = ARG_I(long long);
                    neg = (v < 0);
                    uv  = neg ? (uint64_t)(-v) : (uint64_t)v;
                } else {
                    long v = (lungo == 1) ? ARG_I(long) : (long)ARG_I(int);
                    neg = (v < 0);
                    uv  = neg ? (uint64_t)(-(long long)v) : (uint64_t)v;
                }

                p   = u_conv(uv, 10, 0, tmp + sizeof(tmp) - 1);
                len = (int)strlen(p);

                if (neg || segno || spazio) prefisso = 1;
                if (precisione > len) len = precisione;

                pad = ampiezza - len - prefisso;

                /* Con la precisione gli zeri di riempimento non contano:
                 * "%05.3d" da' "  007", non "00007". E' la regola del C,
                 * ed e' il genere di dettaglio che si scopre solo quando
                 * una colonna esce disallineata. */
                if (!sinistra && !(zeri && precisione < 0)) u_ripeti(u, ' ', pad);
                if (neg)         u_car(u, '-');
                else if (segno)  u_car(u, '+');
                else if (spazio) u_car(u, ' ');
                if (!sinistra && zeri && precisione < 0) u_ripeti(u, '0', pad);

                u_ripeti(u, '0', precisione - (int)strlen(p));
                while (*p) u_car(u, *p++);

                if (sinistra) u_ripeti(u, ' ', pad);
                break;
            }
            case 'u': case 'x': case 'X': case 'o': {
                char      tmp[24];
                char     *p;
                uint64_t  uv;
                unsigned  base = (spec == 'u') ? 10u : (spec == 'o' ? 8u : 16u);
                int       len, pad, prefisso = 0;

                if (lungo >= 2)      uv = ARG_I(unsigned long long);
                else if (lungo == 1) uv = ARG_I(unsigned long);
                else                 uv = ARG_I(unsigned int);

                p   = u_conv(uv, base, spec == 'X', tmp + sizeof(tmp) - 1);
                len = (int)strlen(p);

                if (alt && uv != 0 && base == 16u) prefisso = 2;
                if (alt && base == 8u)             prefisso = 1;
                if (precisione > len) len = precisione;

                pad = ampiezza - len - prefisso;

                if (!sinistra && !(zeri && precisione < 0)) u_ripeti(u, ' ', pad);
                if (prefisso == 2) { u_car(u, '0'); u_car(u, spec == 'X' ? 'X' : 'x'); }
                if (prefisso == 1) u_car(u, '0');
                if (!sinistra && zeri && precisione < 0) u_ripeti(u, '0', pad);

                u_ripeti(u, '0', precisione - (int)strlen(p));
                while (*p) u_car(u, *p++);

                if (sinistra) u_ripeti(u, ' ', pad);
                break;
            }
            case 'p': {
                /* ! ALL THE POINTER'S DIGITS AND THE WIDTH (voce 180 L): it
                 * padded to 8 digits at 64 bit too and ignored %20p and
                 * %-20p. 0x and 8 digits at 32 bit as always, 16 at 64. */
                char  tmp[24];
                char *p = u_conv((uint64_t)(uintptr_t)ARG_P(void *),
                                 16, 0, tmp + sizeof(tmp) - 1);
                int   len = (int)strlen(p), cifre = (int)sizeof(void *) * 2;
                int   pad = ampiezza - 2 - (len > cifre ? len : cifre);

                if (!sinistra) u_ripeti(u, ' ', pad);
                u_car(u, '0'); u_car(u, 'x');
                u_ripeti(u, '0', cifre - len);
                while (*p) u_car(u, *p++);
                if (sinistra) u_ripeti(u, ' ', pad);
                break;
            }
            case 's': {
                const char *s = ARG_P(const char *);
                int         len = 0, pad;

                if (s == NULL) s = "(null)";
                while (s[len] && (precisione < 0 || len < precisione)) len++;

                pad = ampiezza - len;
                if (!sinistra) u_ripeti(u, ' ', pad);
                { int i; for (i = 0; i < len; i++) u_car(u, s[i]); }
                if (sinistra)  u_ripeti(u, ' ', pad);
                break;
            }
            case 'c': {
                char c   = (char)ARG_I(int);
                int  pad = ampiezza - 1;

                if (!sinistra) u_ripeti(u, ' ', pad);
                u_car(u, c);
                if (sinistra)  u_ripeti(u, ' ', pad);
                break;
            }
            case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': {
                char        num[512];
                long double v;
                char        conv;
                int         maiuscolo = (spec >= 'A' && spec <= 'Z');
                int         len, pad, i, salta_segno = 0;

                /* ! UN `float` PASSATO A UNA FUNZIONE VARIADICA ARRIVA
                 * COME `double`: e' la promozione automatica del C, e
                 * leggerlo come float darebbe quattro byte al posto di
                 * otto disallineando tutto il resto. Solo 'L' cambia
                 * davvero il tipo sullo stack. */
                if (lungo == 3) v = ARG_LD(long double);
                else            v = (long double)ARG_D(double);

                conv = (char)(maiuscolo ? spec - 'A' + 'a' : spec);

                len = ld_formatta(num, v, conv, precisione, alt, maiuscolo);

                /* Segno esplicito: ld_formatta mette solo il '-'. */
                if (num[0] != '-' && (segno || spazio)) {
                    for (i = len; i >= 0; i--) num[i + 1] = num[i];
                    num[0] = segno ? '+' : ' ';
                    len++;
                }

                /* ! GLI ZERI DI RIEMPIMENTO VANNO DOPO IL SEGNO, non
                 * prima: "%+08.2f" di 3.5 e' "+0003.50", non "0000+3.5".
                 * E non si usano su inf e nan, dove riempirebbero di zeri
                 * una parola. */
                if (num[0] == '-' || num[0] == '+' || num[0] == ' ') salta_segno = 1;

                pad = ampiezza - len;
                if (pad < 0) pad = 0;

                if (sinistra) {
                    for (i = 0; i < len; i++) u_car(u, num[i]);
                    u_ripeti(u, ' ', pad);
                } else if (zeri && !ld_e_nan(v) && !ld_e_inf(v)) {
                    if (salta_segno) u_car(u, num[0]);
                    u_ripeti(u, '0', pad);
                    for (i = salta_segno; i < len; i++) u_car(u, num[i]);
                } else {
                    u_ripeti(u, ' ', pad);
                    for (i = 0; i < len; i++) u_car(u, num[i]);
                }
                break;
            }
            case '%':
                u_car(u, '%');
                break;
            default:
                /* Specificatore sconosciuto: si stampa alla lettera e NON
                 * si consuma niente — non sapendo di che tipo sia
                 * l'argomento, prenderlo sarebbe peggio che lasciarlo. */
                u_car(u, '%');
                u_car(u, spec);
                break;
        }
    }

    return (int)u->n;
}
#undef ARG_I
#undef ARG_D
#undef ARG_LD
#undef ARG_P

int vfprintf(FILE *f, const char *fmt, __builtin_va_list args)
{
    Uscita u;
    int    n;

    if (f == NULL || fmt == NULL) return -1;

    u.f = f; u.buf = NULL; u.max = 0; u.n = 0;
    flockfile(f);
    n = formatta(&u, fmt, args);
    auto_scarica(f);
    funlockfile(f);
    return n;
}

int fprintf(FILE *f, const char *fmt, ...)
{
    __builtin_va_list args;
    int n;

    __builtin_va_start(args, fmt);
    n = vfprintf(f, fmt, args);
    __builtin_va_end(args);
    return n;
}

int printf(const char *fmt, ...)
{
    __builtin_va_list args;
    int n;

    __builtin_va_start(args, fmt);
    n = vfprintf(stdout, fmt, args);
    __builtin_va_end(args);
    return n;
}

int vprintf(const char *fmt, __builtin_va_list args)
{
    return vfprintf(stdout, fmt, args);
}

int vsnprintf(char *buf, size_t dim, const char *fmt, __builtin_va_list args)
{
    Uscita u;
    int    n;

    u.f = NULL; u.buf = buf; u.max = dim; u.n = 0;
    n = formatta(&u, fmt, args);

    /* Il terminatore c'e' SEMPRE quando c'e' spazio per almeno un byte, e
     * va messo alla fine di cio' che ci sta, non alla fine di cio' che
     * sarebbe servito. */
    if (buf != NULL && dim > 0) {
        buf[(u.n < dim) ? u.n : dim - 1] = '\0';
    }
    return n;
}

int snprintf(char *buf, size_t dim, const char *fmt, ...)
{
    __builtin_va_list args;
    int n;

    __builtin_va_start(args, fmt);
    n = vsnprintf(buf, dim, fmt, args);
    __builtin_va_end(args);
    return n;
}

int vsprintf(char *buf, const char *fmt, __builtin_va_list args)
{
    /* Senza limite: e' l'interfaccia insicura del C, offerta perche' il
     * codice esistente la usa. Chi puo' scegliere usi snprintf. */
    return vsnprintf(buf, (size_t)-1, fmt, args);
}

int sprintf(char *buf, const char *fmt, ...)
{
    __builtin_va_list args;
    int n;

    __builtin_va_start(args, fmt);
    n = vsnprintf(buf, (size_t)-1, fmt, args);
    __builtin_va_end(args);
    return n;
}

/* =============================================================================
 * _assert_fallita — il corpo di assert(), che e' una macro in <assert.h>
 *
 * Scrive su stderr e non ritorna. Il testo della condizione arriva gia'
 * stampato dal preprocessore (#cond nella macro): senza quello il
 * messaggio direbbe solo che qualcosa e' andato storto, che e' la parte
 * che si sapeva gia'.
 * ============================================================================= */
void _assert_fallita(const char *cond, const char *file, int riga)
{
    fprintf(stderr, "assert fallita: %s (%s:%d)\n",
            cond ? cond : "?", file ? file : "?", riga);
    abort();
}

/* =============================================================================
 * Lettura formattata — sscanf
 *
 * E' l'inverso di printf, e come printf ha un solo motore. Ne esiste una
 * sola versione, quella che legge da una stringa: fscanf() e scanf()
 * NON ci sono perche' nessuno le chiede, e sarebbero due righe di
 * involucro sopra questo motore piu' un buffer di ritorno da gestire —
 * lavoro vero, non copia-incolla, e quindi si fa il giorno che serve.
 *
 * IL VALORE DI RITORNO ha tre casi e vanno distinti tutti e tre: il numero
 * di conversioni RIUSCITE (non di argomenti passati), zero se la prima
 * conversione ha trovato qualcosa che non le andava bene, e -1 se
 * l'ingresso era gia' finito prima di provarci. Confondere gli ultimi due
 * e' il modo classico di scrivere un ciclo di lettura che non termina.
 * ============================================================================= */

/* Legge un intero rispettando la larghezza massima del campo, cosa che
 * strtoll() non sa fare: "%2d" su "1234" deve fermarsi a 12. */
static int scan_intero(const char **pp, int base, int larghezza,
                       unsigned long long *out, int *negativo)
{
    const char *p = *pp;
    unsigned long long v = 0;
    int cifre = 0;

    *negativo = 0;

    if (larghezza > 0 && (*p == '+' || *p == '-')) {
        *negativo = (*p == '-');
        p++; larghezza--;
    }

    /* Prefisso 0x: vale per %x e per %i, che la base la deduce. */
    if ((base == 16 || base == 0) && larghezza >= 2 && p[0] == '0' &&
        (p[1] == 'x' || p[1] == 'X') && cifra_valore((unsigned char)p[2]) >= 0) {
        p += 2; larghezza -= 2; base = 16;
    } else if (base == 0) {
        base = (p[0] == '0' && cifra_valore((unsigned char)p[1]) >= 0) ? 8 : 10;
    }

    while (larghezza > 0) {
        int c = cifra_valore((unsigned char)*p);
        if (c < 0 || c >= base) break;
        v = v * (unsigned long long)base + (unsigned long long)c;
        p++; larghezza--; cifre++;
    }

    if (cifre == 0) return 0;
    *pp = p;
    *out = v;
    return 1;
}

/* Il corpo vero. `fine` riceve dove la scansione si e' fermata, ed e' cio'
 * che serve a vfscanf per riportare indietro il flusso di quanto NON ha
 * consumato: senza, leggere da un FILE vorrebbe dire riscrivere tutto lo
 * scanner con una sorgente diversa. */
static int scan_stringa(const char *s, const char *fmt,
                        __builtin_va_list args, const char **fine_out,
                        const char **fmt_out)
{
    const char *p = s;
    int         assegnate = 0;
    int         visto_qualcosa = 0;

    while (*fmt) {
        /* Uno spazio nel formato significa "salta QUANTO spazio vuoi,
         * anche nessuno": non e' un carattere da far combaciare. */
        if (isspace((unsigned char)*fmt)) {
            while (isspace((unsigned char)*p)) p++;
            fmt++;
            continue;
        }

        if (*fmt != '%') {
            if (*p != *fmt) break;      /* non combacia: si smette */
            p++; fmt++;
            continue;
        }

        fmt++;                          /* oltre il '%' */

        if (*fmt == '%') {              /* "%%" e' un '%' letterale */
            if (*p != '%') break;
            p++; fmt++;
            continue;
        }

        int sopprimi = 0;
        if (*fmt == '*') { sopprimi = 1; fmt++; }

        int larghezza = 0;
        while (isdigit((unsigned char)*fmt)) larghezza = larghezza * 10 + (*fmt++ - '0');
        if (larghezza == 0) larghezza = 0x7FFFFFFF;   /* nessun limite */

        /* Modificatori di lunghezza. 'hh' e 'll' sono due lettere uguali di
         * fila: si contano invece di elencare i casi. */
        int lungo = 0, corto = 0;
        while (*fmt == 'l' || *fmt == 'h' || *fmt == 'L' || *fmt == 'z' || *fmt == 'j') {
            if (*fmt == 'l' || *fmt == 'L' || *fmt == 'j') lungo++;
            if (*fmt == 'h') corto++;
            if (*fmt == 'z') lungo++;
            fmt++;
        }

        int spec = *fmt++;
        if (spec == '\0') break;

        /* %c e %n non saltano lo spazio davanti: %c deve poter leggere uno
         * spazio, e %n non legge niente. Tutti gli altri lo saltano. */
        if (spec != 'c' && spec != 'n' && spec != '[') {
            while (isspace((unsigned char)*p)) p++;
        }

        if (*p == '\0' && spec != 'n') {
            /* Ingresso finito. Se non si era ancora convertito niente, il
             * chiamante deve poter distinguere questo caso da "c'era
             * qualcosa ma non andava bene": e' il -1. */
            if (assegnate == 0 && !visto_qualcosa) return -1;
            break;
        }
        visto_qualcosa = 1;

        switch (spec) {

        case 'd': case 'i': case 'u': case 'o': case 'x': case 'X': {
            int base = (spec == 'd' || spec == 'u') ? 10 :
                       (spec == 'o') ? 8 :
                       (spec == 'i') ? 0 : 16;
            unsigned long long v;
            int neg;

            if (!scan_intero(&p, base, larghezza, &v, &neg)) goto fine;
            if (neg) v = (unsigned long long)(-(long long)v);

            if (!sopprimi) {
                if (lungo >= 2)      *__builtin_va_arg(args, long long *)  = (long long)v;
                else if (lungo == 1) *__builtin_va_arg(args, long *)       = (long)v;
                else if (corto >= 2) *__builtin_va_arg(args, signed char *)= (signed char)v;
                else if (corto == 1) *__builtin_va_arg(args, short *)      = (short)v;
                else                 *__builtin_va_arg(args, int *)        = (int)v;
                assegnate++;
            }
            break;
        }

        case 'p': {
            unsigned long long v;
            int neg;
            if (!scan_intero(&p, 16, larghezza, &v, &neg)) goto fine;
            if (!sopprimi) { *__builtin_va_arg(args, void **) = (void *)(uintptr_t)v; assegnate++; }
            break;
        }

        case 'f': case 'e': case 'E': case 'g': case 'G': case 'a': {
            /* Il numero si ritaglia in un buffer e si passa a strtod:
             * riscrivere qui la scansione dei decimali vorrebbe dire due
             * posti in cui sbagliare l'esponente. */
            char  num[64];
            int   n = 0;
            const char *q = p;

            if (larghezza > 0 && (*q == '+' || *q == '-') && n < 63) num[n++] = *q++;
            while (isdigit((unsigned char)*q) && n < 63 && n < larghezza) num[n++] = *q++;
            if (*q == '.' && n < 63 && n < larghezza) {
                num[n++] = *q++;
                while (isdigit((unsigned char)*q) && n < 63 && n < larghezza) num[n++] = *q++;
            }
            if ((*q == 'e' || *q == 'E') && n < 63 && n < larghezza) {
                const char *r = q + 1;
                int m = n;
                char tmp[8]; int tn = 0;
                tmp[tn++] = *q;
                if ((*r == '+' || *r == '-')) tmp[tn++] = *r++;
                if (isdigit((unsigned char)*r)) {
                    for (int k = 0; k < tn && n < 63; k++) num[n++] = tmp[k];
                    while (isdigit((unsigned char)*r) && n < 63) num[n++] = *r++;
                    q = r;
                } else {
                    n = m;      /* 'e' senza cifre: non fa parte del numero */
                }
            }
            num[n] = '\0';
            if (n == 0) goto fine;

            double v = strtod(num, NULL);
            p = q;
            if (!sopprimi) {
                if (lungo >= 2)      *__builtin_va_arg(args, long double *) = (long double)v;
                else if (lungo == 1) *__builtin_va_arg(args, double *)      = v;
                else                 *__builtin_va_arg(args, float *)       = (float)v;
                assegnate++;
            }
            break;
        }

        case 's': {
            char *dst = sopprimi ? NULL : __builtin_va_arg(args, char *);
            int   n = 0;

            while (*p && !isspace((unsigned char)*p) && n < larghezza) {
                if (dst) dst[n] = *p;
                p++; n++;
            }
            if (n == 0) goto fine;
            if (dst) { dst[n] = '\0'; assegnate++; }
            break;
        }

        case 'c': {
            int   quanti = (larghezza == 0x7FFFFFFF) ? 1 : larghezza;
            char *dst = sopprimi ? NULL : __builtin_va_arg(args, char *);
            int   n = 0;

            /* %c NON chiude con '\0': legge esattamente i caratteri
             * chiesti, spazi compresi. Chi vuole una stringa usa %s. */
            while (*p && n < quanti) {
                if (dst) dst[n] = *p;
                p++; n++;
            }
            if (n < quanti) goto fine;
            if (dst) assegnate++;
            break;
        }

        case 'n':
            /* Non e' una conversione: non conta nel valore di ritorno. */
            if (!sopprimi) *__builtin_va_arg(args, int *) = (int)(p - s);
            break;

        default:
            goto fine;      /* specificatore sconosciuto: si smette */
        }
    }

fine:
    if (fine_out != NULL) *fine_out = p;
    if (fmt_out != NULL) *fmt_out = fmt;
    return assegnate;
}

int vsscanf(const char *s, const char *fmt, __builtin_va_list args)
{
    return scan_stringa(s, fmt, args, NULL, NULL);
}

/* =============================================================================
 * fscanf — lo stesso scanner, con un flusso davanti
 *
 * COME FUNZIONA, e perche' non e' lo scanner riscritto. Si legge una
 * FINESTRA dal punto in cui sta il flusso, ci si passa sopra lo scanner
 * gia' collaudato, e poi si riporta il flusso esattamente dove la
 * scansione si e' fermata. Una seconda copia dello scanner, con una
 * sorgente a carattere invece che a stringa, sarebbe stata il doppio del
 * codice e il doppio dei difetti.
 *
 * ! NON SI LEGGE OLTRE LA FINESTRA. Una conversione che avrebbe bisogno
 * di piu' di SCANF_FINESTRA byte — un %s con dentro un valore lunghissimo,
 * un file senza spazi — si ferma li'. Sono 1024 byte: piu' di qualunque
 * riga di un file di testo che abbia senso leggere con fscanf, e va
 * DETTO invece di scoprirlo.
 *
 * ! SU UN FLUSSO NON POSIZIONABILE — la console — si legge una riga e si
 * scansiona quella, perche' non c'e' modo di rimettere indietro cio' che
 * non si e' consumato. Il resto della riga si perde. Per l'input
 * interattivo e' anche il comportamento che ci si aspetta; per un file
 * sarebbe sbagliato, ed e' per questo che i due casi sono separati.
 * ============================================================================= */
#define SCANF_FINESTRA 1024

/* ! A STREAM THAT CANNOT SEEK - a terminal, a pipe (14 December 2026, voce
 * 173): it read a whole line with fgets and lost the rest. FreeBASIC asks
 * the terminal ESC[6n and reads the answer ESC[row;colR with
 * scanf("%d;%dR"): no newline ever comes, and the program hung for good.
 * Now as glibc: one character at a time, as many as the conversion needs,
 * the one that ended it put back. The scanner works on a string, so it runs
 * again over what was read at each new character (a copy of the arguments
 * each time, the last run is the one that counts): it is done when it
 * stopped before the end of what was read, or when the format is over -
 * unless the format ended with white space, which wants the next
 * non-blank, as in glibc. No ceiling: the buffer grows. */
static int scan_flusso(FILE *f, const char *fmt, __builtin_va_list args)
{
    char       *buf = NULL;
    size_t      n = 0, posto = 0;
    int         r = EOF;

    flockfile(f);
    for (;;) {
        int         c = fgetc_unlocked(f);
        const char *fine, *fq;
        __builtin_va_list copia;

        if (c >= 0) {
            if (n + 2 > posto) {
                size_t nuovo = posto ? posto * 2 : 64;
                char  *b = (char *)realloc(buf, nuovo);
                if (!b) { c = -1; }
                else { buf = b; posto = nuovo; }
            }
            if (c >= 0) { buf[n++] = (char)c; buf[n] = '\0'; }
        }
        if (c < 0 && n == 0) break;                   /* nothing at all: EOF */
        if (c == '\0') {                              /* the scanner's end mark */
            r = 0; break;
        }

        __builtin_va_copy(copia, args);
        r = scan_stringa(buf, fmt, copia, &fine, &fq);
        __builtin_va_end(copia);
        if (c < 0) break;                             /* the stream is over */
        if (fine < buf + n) {                         /* stopped inside: put back */
            const char *q;
            for (q = buf + n; q > fine; q--)
                if (f->rimessi < 4) f->pila[f->rimessi++] = (unsigned char)q[-1];
            f->flag &= ~(unsigned)_F_EOF;
            break;
        }
        if (*fq == '\0' && (fq == fmt || !isspace((unsigned char)fq[-1]))) break;
    }
    funlockfile(f);
    free(buf);
    return r;
}

int vfscanf(FILE *f, const char *fmt, __builtin_va_list args)
{
    char        buf[SCANF_FINESTRA];
    const char *fine = buf;
    long        partenza;
    size_t      letti;
    int         n, finito;

    if (f == NULL || fmt == NULL) return EOF;

    flockfile(f);
    partenza = ftell(f);

    if (partenza < 0) {
        funlockfile(f);
        return scan_flusso(f, fmt, args);
    }

    letti = fread(buf, 1, sizeof(buf) - 1, f);
    if (letti == 0) { funlockfile(f); return EOF; }
    buf[letti] = '\0';
    finito = feof(f);

    n = scan_stringa(buf, fmt, args, &fine, NULL);
    /* EOF from the scanner: the window ran out before the first conversion,
     * so all it held was blanks, and they are consumed */
    if (n == EOF) fine = buf + letti;

    /* Il flusso torna dove la scansione si e' fermata: quello che lo
     * scanner non ha guardato deve restare da leggere. */
    fseek(f, partenza + (long)(fine - buf), SEEK_SET);
    /* ! fseek clears the end-of-file indicator, which fread had set: if the
     * scan used up the window and the window was the end of the file, the
     * file is at its end and feof must say so. InnoDB reads ib_buffer_pool
     * with `while (fscanf(f, "%u,%u", ...) == 2)` and takes !feof(f) after
     * the loop for a parse error (25 October 2026). */
    if (finito && fine == buf + letti) f->flag |= _F_EOF;
    funlockfile(f);
    return n;
}

int fscanf(FILE *f, const char *fmt, ...)
{
    __builtin_va_list args;
    int n;

    __builtin_va_start(args, fmt);
    n = vfscanf(f, fmt, args);
    __builtin_va_end(args);
    return n;
}

int scanf(const char *fmt, ...)
{
    __builtin_va_list args;
    int n;

    __builtin_va_start(args, fmt);
    n = vfscanf(stdin, fmt, args);
    __builtin_va_end(args);
    return n;
}

/* scanf con la lista di argomenti gia' pronta: e' vfscanf su stdin, e c'e'
 * perche' <cstdio> la dichiara. */
int vscanf(const char *fmt, __builtin_va_list args)
{
    return vfscanf(stdin, fmt, args);
}

int sscanf(const char *s, const char *fmt, ...)
{
    __builtin_va_list args;
    int n;

    __builtin_va_start(args, fmt);
    n = vsscanf(s, fmt, args);
    __builtin_va_end(args);
    return n;
}

/* =============================================================================
 * Stdlib
 * ============================================================================= */

int atoi(const char *s)
{
    int v = 0, neg = 0;
    while (*s == ' ') s++;
    if (*s == '-') { neg = 1; s++; }
    while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
    return neg ? -v : v;
}

/* =============================================================================
 * atexit — funzioni da chiamare all'uscita
 *
 * GCC e binutils la usano per ripulire i file temporanei: senza, un
 * compilatore che fallisce lascia dietro di se' i propri intermedi. Il
 * tetto e' 32 perche' lo standard ne pretende almeno 32 e nessuno dei
 * programmi che ci interessano ne registra piu' di due o tre.
 * ============================================================================= */
#define ATEXIT_MAX  32

static void (*g_atexit[ATEXIT_MAX])(void);
static int    g_atexit_n = 0;
static int    g_in_uscita = 0;

int atexit(void (*fn)(void))
{
    if (fn == NULL || g_atexit_n >= ATEXIT_MAX) return -1;
    g_atexit[g_atexit_n++] = fn;
    return 0;
}

/* Definita in fondo, accanto a _libc_start: qui serve solo il nome. */
void _libc_distruttori(void);

void exit(int code)
{
    /* All'indietro, come pretende lo standard: l'ultima registrata e' la
     * prima chiamata. La guardia serve a un handler che chiami exit() —
     * senza, sarebbe una ricorsione infinita invece di un'uscita. */
    if (!g_in_uscita) {
        g_in_uscita = 1;
        while (g_atexit_n > 0) g_atexit[--g_atexit_n]();

        /* ! I DISTRUTTORI GLOBALI DOPO gli atexit, non prima. Un
         * handler registrato con atexit() puo' usare un oggetto globale;
         * distruggerlo prima gli lascerebbe in mano un oggetto morto.
         * Vedi _libc_distruttori() in fondo al file. */
        /* ! QUELLO DEL PROGRAMMA SE C'E'. Vedi __libc_distruttori_registra():
         * dentro la libc condivisa, _libc_distruttori() qui sotto vedrebbe il
         * __fini_array della LIBRERIA invece che quello del programma. */
        if (g_distruttori_prog) {
            g_distruttori_prog();
        }
#if !defined(EXOS_LIBC_SO) && !defined(EXOS_LIBC_ELF)
        /* ! DENTRO LA LIBRERIA QUESTA RIGA NON C'E'. _libc_distruttori() sta in
         * libc_avvio.c, che la libreria non compila apposta (percorrerebbe il
         * __fini_array della LIBRERIA invece che quello del programma). Chi si
         * collega alla libc condivisa registra il suo qui sopra. */
        else {
            _libc_distruttori();
        }
#endif
    }

    /* I BUFFER VANNO SVUOTATI QUI, e non e' una cortesia: un programma che
     * scrive un file e poi esce senza fclose() troverebbe il file monco —
     * l'ultimo pezzo sarebbe ancora nel buffer di un processo che non
     * esiste piu'. E' la trappola classica dello stdio bufferizzato, e la
     * si chiude nell'unico punto da cui passano tutti. */
    fflush(NULL);

    _syscall1(SYS_EXIT, (uint32_t)code);
    for (;;) {}
}

/* Esce SENZA passare da niente: nessun handler di atexit, nessun buffer
 * svuotato. Non e' una versione spartana di exit() — e' l'uscita che si
 * usa quando si e' capito che lo stato del processo non e' piu'
 * attendibile, e far girare altro codice suo potrebbe peggiorare le cose.
 *
 * bfd.c la chiama esattamente cosi': quando un'asserzione interna
 * fallisce, esce con _exit() invece che con exit() per non far scrivere
 * niente a un programma che ha appena dichiarato di non capire piu' i
 * propri dati. ! Il rovescio e' che un file aperto in scrittura resta
 * monco: quello che era nel buffer non arriva sul disco. E' voluto. */
void _exit(int code)
{
    _syscall1(SYS_EXIT, (uint32_t)code);
    for (;;) {}
}

/* Lo stesso, con il nome del C99. */
void _Exit(int code)
{
    _syscall1(SYS_EXIT, (uint32_t)code);
    for (;;) {}
}

/* =============================================================================
 * quick_exit, at_quick_exit — la seconda lista
 *
 * ! LA LISTA E' SEPARATA DA QUELLA DI atexit, e deve restarlo: sono due
 * insiemi di funzioni con due scopi diversi. Chi si registra con atexit
 * conta di poter scrivere su un file; chi si registra qui sa che i flussi
 * NON verranno svuotati e deve limitarsi a cio' che si puo' fare in
 * fretta. Fonderle vorrebbe dire chiamare gli handler di atexit senza il
 * fflush che si aspettano.
 * ============================================================================= */
#define QUICK_EXIT_MAX 32
static void (*g_quick_exit[QUICK_EXIT_MAX])(void);
static int    g_quick_exit_n = 0;

int at_quick_exit(void (*fn)(void))
{
    if (fn == NULL || g_quick_exit_n >= QUICK_EXIT_MAX) return -1;
    g_quick_exit[g_quick_exit_n++] = fn;
    return 0;
}

void quick_exit(int code)
{
    /* All'indietro come atexit, e con la stessa guardia contro un handler
     * che richiami quick_exit. */
    static int dentro = 0;

    if (!dentro) {
        dentro = 1;
        while (g_quick_exit_n > 0) g_quick_exit[--g_quick_exit_n]();
    }

    /* ! NIENTE fflush: e' la differenza con exit(), ed e' il punto della
     * funzione. Un file aperto in scrittura resta monco, e chi chiama
     * quick_exit lo sa. */
    _Exit(code);
}

/* ! DEBOLE (30 settembre 2026): la libc.a e' un oggetto solo, quindi chi
 * ridefinisce abort — mozalloc di Firefox lo fa, per lasciare una traccia prima
 * di cadere — si scontrava con questa. Debole, vince la sua. */
/* the ports' libc has them (libc_gnu.c); the system's static one may not */
extern int  backtrace(void **buffer, int size) __attribute__((weak));
extern void backtrace_symbols_fd(void *const *buffer, int size, int fd) __attribute__((weak));
ssize_t write(int fd, const void *buf, size_t n);
int raise(int sig);
extern int dladdr(const void *indirizzo, void *info) __attribute__((weak));

__attribute__((weak, noinline)) void abort(void)
{
    /* ! IT DIED IN SILENCE (5 December 2026): ExOffice's Writer window ended
     * with 134 and not one word - no message, no handler, nothing to start
     * from. Now, as POSIX and glibc: who called it, on stderr, with the
     * stack when the libc has backtrace; then SIGABRT, unblocked, so the
     * program's own handler runs (LibreOffice and Gecko write their crash
     * report there); only if the process is still alive, the exit below. */
    static volatile int dentro;
    void *pila[24];
    int   n = 0;

    if (!dentro) {
        static const char t[] = "abort(): il programma si ferma da solo. Chi l'ha chiamata:\n";

        dentro = 1;
        write(2, t, sizeof(t) - 1);
        if (backtrace && backtrace_symbols_fd) n = backtrace(pila, 24);
        if (n > 0) {
            backtrace_symbols_fd(pila, n, 2);
        } else {
            /* no unwinder: at least the caller, by library and symbol */
            struct { const char *fname; void *fbase; const char *sname; void *saddr; } d;
            void *ip = __builtin_return_address(0);
            char  riga[600];
            int   l;

            if (dladdr && dladdr(ip, &d) && d.fname) {
                if (d.sname && d.saddr)
                    l = snprintf(riga, sizeof(riga), "  %s(%s+0x%lx) [%p]\n", d.fname, d.sname,
                                 (unsigned long)((char *)ip - (char *)d.saddr), ip);
                else
                    l = snprintf(riga, sizeof(riga), "  %s(+0x%lx) [%p]\n", d.fname,
                                 (unsigned long)((char *)ip - (char *)d.fbase), ip);
            } else {
                l = snprintf(riga, sizeof(riga), "  [%p]\n", ip);
            }
            if (l > (int)sizeof(riga) - 1) l = (int)sizeof(riga) - 1;
            write(2, riga, (size_t)(l > 0 ? l : 0));
        }
        {
            sigset_t m = 1u << SIGABRT;

            sigprocmask(SIG_UNBLOCK, &m, NULL);
            raise(SIGABRT);
        }
    }
    /* ! _exit, NOT exit (16 October 2026): abort ends the process at once,
     * without atexit handlers and global destructors (POSIX). With exit(),
     * a program that aborts while holding a lock - Rust aborting in a panic,
     * C++ in std::terminate - ran cleanup that waited on that same lock, and
     * the process stayed blocked for ever (seen in 64-bit EX-OS). 134 is the
     * code it always gave: 128 + SIGABRT. */
    _exit(134);
}

/* =============================================================================
 * ALLOCATORE — lista di blocchi con riuso e fusione
 *
 * ! COSA C'ERA PRIMA, e perche' andava rifatto (agosto 2026). L'allocatore
 * precedente chiamava sbrk() a OGNI malloc e aveva una free() vuota, con
 * un TODO in luogo dell'implementazione. Per i programmi di /bin non si
 * notava: allocano poche volte e poi escono, e il processo muore portandosi
 * via tutto. Non e' un difetto teorico:
 *
 *   - la memoria non tornava MAI indietro. Un programma che alloca e libera
 *     in ciclo — cioe' qualunque compilatore, qualunque parser, qualunque
 *     cosa lavori su una struttura ad albero — cresceva fino a esaurire lo
 *     spazio, e falliva senza aver mai tenuto in mano piu' di qualche KB.
 *   - realloc() copiava `size` byte dal vecchio blocco senza conoscerne la
 *     dimensione: ingrandire un blocco leggeva OLTRE la sua fine. Su un
 *     heap in crescita e' memoria non ancora scritta, quindi il difetto
 *     non si vedeva; su un heap con riuso sarebbe stato il dato di
 *     qualcun altro copiato dentro il proprio.
 *   - una syscall per allocazione, con il costo di un cambio di contesto
 *     su ogni malloc di otto byte.
 *
 * COME FUNZIONA ORA. Tutti i blocchi — usati e liberi — stanno in UNA lista
 * doppia in ordine di indirizzo. malloc cerca il primo libero abbastanza
 * grande e lo spezza se l'avanzo vale la pena; free lo marca libero e lo
 * FONDE con il vicino precedente e successivo se anche loro sono liberi.
 *
 * Perche' la lista e' in ordine di indirizzo e non "solo i liberi": la
 * fusione ha bisogno dei vicini FISICI, non del prossimo libero. Con una
 * lista dei soli liberi servirebbero i tag di confine (la dimensione
 * ripetuta in coda a ogni blocco) per risalire al precedente — stessa
 * memoria, piu' modi di sbagliare.
 *
 * E DALLA 0.157 LA MEMORIA TORNA ANCHE AL KERNEL. Fino ad allora free()
 * non chiamava mai sbrk con un incremento negativo: un blocco liberato
 * tornava disponibile per il processo ma non per il sistema, e un
 * programma che alloca a picchi teneva il picco massimo fino alla propria
 * uscita. Ora la coda dello heap si restituisce — solo la coda, perche'
 * sbrk sposta un confine e non sa bucare il mezzo. Vedi
 * heap_restituisci().
 *
 * IL PREZZO, dichiarato: l'intestazione e' di 16 byte per blocco, e la
 * ricerca e' lineare. Su un compilatore che alloca centinaia di migliaia
 * di oggetti piccoli l'intestazione pesa e la ricerca rallenta; il rimedio
 * (liste separate per taglia) si aggiunge sopra questa struttura senza
 * cambiarne il contratto, quando i numeri diranno che serve.
 * ============================================================================= */

/* ! SEDICI, NON OTTO (2 ottobre 2026, tappa 6 di Exilla). Su i386 il GCC di
 * EX-OS dice _Alignof(max_align_t) == 16 e __STDCPP_DEFAULT_NEW_ALIGNMENT__
 * == 16: un `operator new` semplice deve dare memoria allineata a 16, e un
 * tipo alignas(16) NON passa da memalign. Il codice che si fida (arene che
 * arrotondano il puntatore e poi riempiono il blocco fino in fondo) con un
 * blocco allineato a 8 scriveva fino a 8 byte oltre la fine: proprio
 * `prec` e `succ` dell'intestazione dopo. Gecko cadeva dentro malloc
 * seguendo un `succ` fatto di testo (0x6d2e7379, «ys.m»). Con
 * l'intestazione da 16 e il break a pagine intere, arrotondare le taglie a
 * 16 basta perche' ogni blocco cada su 16. */
#define HEAP_ALLINEA    16u
#define HEAP_MIN_SBRK   (64u * 1024u)   /* si chiede memoria a blocchi grossi */
#define HEAP_MIN_SPEZZA 32u             /* avanzo sotto il quale non si spezza */
#define HEAP_PAGINA     4096u           /* la pagina del bersaglio */
/* La coda libera che NON si restituisce mai, e la soglia sotto la quale
 * non vale la pena di una syscall. Vedi heap_restituisci(). */
#define HEAP_TRATTIENI  (64u * 1024u)
#define HEAP_MIN_RESO   (64u * 1024u)

/* sbrk() e' definita molto piu' in basso, insieme agli altri involucri
 * delle syscall, ma l'allocatore la usa: qui serve la dichiarazione, o il
 * compilatore ne inventa una che ritorna int e il puntatore arriva
 * troncato. */
void *sbrk(int incr);

typedef struct Blocco {
    struct Blocco *prec;    /* vicino precedente in ordine di INDIRIZZO */
    struct Blocco *succ;    /* vicino successivo                        */
    size_t         dim;     /* byte utili, esclusa questa intestazione  */
    size_t         libero;  /* 1 = disponibile */
} Blocco;

#define BLOCCO_HDR  (sizeof(Blocco))
typedef char heap_hdr_allineata[(sizeof(Blocco) % HEAP_ALLINEA) == 0 ? 1 : -1];
#define BLOCCO_DATI(b)  ((void *)((char *)(b) + BLOCCO_HDR))
#define DATI_BLOCCO(p)  ((Blocco *)((char *)(p) - BLOCCO_HDR))

/* Il controllo dello heap (EXOS_MALLOC_CONTROLLA) sta piu' in basso, coi
 * wrapper pubblici; heap_malloc lo chiama mentre scorre la lista. */
#ifdef EXOS_LIBC_PORTATI
static int  g_heap_controlla;
static void ctl_anello(struct Blocco *b);
static void mm_dice(const char *op, uint32_t a, uint32_t l, uint32_t x, int32_t r);
#else
#define mm_dice(op, a, l, x, r) ((void)0)
#endif

static Blocco *heap_primo = NULL;
static Blocco *heap_ultimo = NULL;

/* =============================================================================
 * I CASSETTI — le liste dei blocchi LIBERI per taglia (3 ottobre 2026, Exilla)
 *
 * ! malloc SCORREVA TUTTI I BLOCCHI, liberi e occupati, dal primo: con lo heap
 * di Firefox (centinaia di MB, centinaia di migliaia di blocchi) ogni malloc
 * ne visitava centinaia di migliaia tenendo il lucchetto, e gli altri fili
 * aspettavano. Sembrava un blocco: l'interfaccia di Firefox non finiva mai di
 * caricarsi, e campionando la CPU l'EIP stava nel ciclo di heap_malloc.
 *
 * La lista per indirizzo (prec/succ) resta com'era: serve alle fusioni. In
 * piu' ogni blocco libero sta in un CASSETTO secondo la sua taglia, e i due
 * puntatori del cassetto stanno nei SUOI dati (un blocco libero non ha dati
 * da tenere): niente memoria in piu'. Cassetti 0..63 = taglie esatte 16..1024
 * byte (tutto e' multiplo di HEAP_ALLINEA); dal 64 in su una potenza di due
 * ciascuno. malloc guarda il cassetto della taglia e quelli sopra: nei
 * piccoli ogni blocco va bene, nei grandi si cerca il primo che basta.
 *
 * ! REGOLA: un blocco libero sta in un cassetto se e solo se dim > 0 (il
 * pezzo di testa lasciato da memalign puo' avere dim 0, e li' non ci sono i
 * sedici byte dei due puntatori). Chi cambia dim a un blocco libero lo toglie
 * prima e lo rimette dopo.
 * ============================================================================= */
#define HEAP_CASSETTI   96
typedef struct Legami { struct Blocco *prima, *dopo; } Legami;
#define LEGAMI(b)       ((Legami *)BLOCCO_DATI(b))
static Blocco *g_cassetto[HEAP_CASSETTI];

static unsigned int cassetto_di(size_t dim)
{
    unsigned int k = 0;

    if (dim <= 1024u) return (unsigned int)((dim + 15u) / 16u) - (dim ? 1u : 0u);
    while ((dim >> k) > 1u) k++;            /* k = floor(log2(dim)), >= 10 */
    k = 64u + (k - 10u);
    return k < HEAP_CASSETTI ? k : HEAP_CASSETTI - 1u;
}

static void cassetto_metti(Blocco *b)
{
    unsigned int i;
    Legami      *l;

    if (b->dim == 0) return;
    i = cassetto_di(b->dim);
    l = LEGAMI(b);
    l->prima = NULL;
    l->dopo  = g_cassetto[i];
    if (g_cassetto[i]) LEGAMI(g_cassetto[i])->prima = b;
    g_cassetto[i] = b;
}

static void cassetto_togli(Blocco *b)
{
    Legami *l;

    if (b->dim == 0) return;
    l = LEGAMI(b);
    if (l->prima) LEGAMI(l->prima)->dopo = l->dopo;
    else          g_cassetto[cassetto_di(b->dim)] = l->dopo;
    if (l->dopo)  LEGAMI(l->dopo)->prima = l->prima;
}

/* Il primo blocco libero con dim >= utile, tolto dal suo cassetto; o NULL. */
static Blocco *cassetto_cerca(size_t utile)
{
    unsigned int i;
    Blocco      *b;

    for (i = cassetto_di(utile); i < HEAP_CASSETTI; i++) {
        for (b = g_cassetto[i]; b != NULL; b = LEGAMI(b)->dopo) {
            if (b->dim >= utile) {
                cassetto_togli(b);
                return b;
            }
            if (i < 64) break;              /* taglia esatta: o va o no */
        }
    }
    return NULL;
}

static size_t heap_allinea(size_t n)
{
    return (n + (HEAP_ALLINEA - 1u)) & ~(HEAP_ALLINEA - 1u);
}

/* Chiede memoria al kernel e la aggiunge in coda come un blocco libero.
 * Ritorna il blocco nuovo, o NULL se il kernel non ha piu' spazio. */
static Blocco *heap_estendi(size_t utile)
{
    size_t  quanto = heap_allinea(utile) + BLOCCO_HDR;
    Blocco *b;
    int32_t base;

    if (quanto < HEAP_MIN_SBRK) quanto = HEAP_MIN_SBRK;

    /* ! SI CHIEDE A PAGINE INTERE, e prima non si faceva.
     *
     * Il kernel non sposta il confine dei byte chiesti: sposta di PAGINE
     * INTERE (sys_sbrk fa ALIGN_UP). Chiedendo 2 MB + 16 byte, il confine
     * saliva di 2 MB + 4096 e la libc si segnava un blocco di 2 MB + 16:
     * gli ultimi 4080 byte esistevano, erano del processo, ed erano
     * INVISIBILI all'allocatore. Uno spreco fino a una pagina per ogni
     * estensione — che nessuno notava, perche' un blocco che non e' in
     * nessuna lista non fa danni, occupa e basta.
     *
     * Da quando c'e' heap_restituisci() il difetto smette di essere solo
     * uno spreco e diventa un impedimento: il controllo «questo blocco e'
     * davvero in cima al break?» non poteva mai riuscire, perche' fra la
     * fine del blocco e il confine c'era sempre quel residuo. La memoria
     * non tornava indietro mai, e senza dire perche'. */
    quanto = (quanto + (HEAP_PAGINA - 1u)) & ~(size_t)(HEAP_PAGINA - 1u);

    /* sbrk(0) ritorna la cima attuale; sbrk(n) la sposta e ritorna la
     * VECCHIA cima, che e' l'inizio della memoria appena ottenuta. */
    base = _syscall1(SYS_SBRK, (uint32_t)quanto);
    mm_dice("sbrk", (uint32_t)base, (uint32_t)quanto, 0, base);
    /* ! UN ERRORE E' -4095..-1, NON «<= 0»: lo heap puo' salire oltre i 2 GB
     * (heap_max arriva a ~0xB79BB000), e un indirizzo da li' in su, letto
     * come int, e' negativo — malloc avrebbe risposto NULL con la memoria
     * libera. Trovato dal banco di prova dell'allocatore (3 ottobre 2026). */
    if (base == 0 || (uint32_t)base >= 0xFFFFF001u) return NULL;

    b = (Blocco *)(uintptr_t)(uint32_t)base;    /* non il segno: sopra i 2 GB base e' negativo */
    b->dim    = quanto - BLOCCO_HDR;
    b->libero = 1;
    b->succ   = NULL;
    b->prec   = heap_ultimo;

    if (heap_ultimo) heap_ultimo->succ = b;
    else             heap_primo = b;
    heap_ultimo = b;

    /* Se la memoria appena ottenuta e' contigua all'ultimo blocco libero,
     * i due sono un blocco solo. Senza questa fusione, chiedere piu' volte
     * lascerebbe una scia di blocchi che nessuna allocazione grande puo'
     * usare pur essendo adiacenti. */
    if (b->prec && b->prec->libero &&
        (char *)b->prec + BLOCCO_HDR + b->prec->dim == (char *)b) {
        cassetto_togli(b->prec);
        b->prec->dim += BLOCCO_HDR + b->dim;
        b->prec->succ = NULL;
        heap_ultimo = b->prec;
        cassetto_metti(b->prec);
        return b->prec;
    }

    cassetto_metti(b);
    return b;
}

/* Spezza `b` lasciando `utile` byte, se l'avanzo e' abbastanza grande da
 * essere un blocco a sua volta. Un avanzo minuscolo resta attaccato: una
 * lista piena di frammenti da otto byte costa piu' memoria (in
 * intestazioni) di quanta ne recuperi. */
static void heap_fondi_con_succ(Blocco *b);
static void heap_spezza(Blocco *b, size_t utile)
{
    Blocco *resto;

    if (b->dim < utile + BLOCCO_HDR + HEAP_MIN_SPEZZA) return;

    resto = (Blocco *)((char *)b + BLOCCO_HDR + utile);
    resto->dim    = b->dim - utile - BLOCCO_HDR;
    resto->libero = 1;
    resto->prec   = b;
    resto->succ   = b->succ;

    if (b->succ) b->succ->prec = resto;
    else         heap_ultimo = resto;

    b->succ = resto;
    b->dim  = utile;
    cassetto_metti(resto);
    /* L'avanzo si unisce al vicino libero che lo segue: senza, restavano
     * blocchi liberi affiancati e mai fusi (136 su un milione di operazioni
     * del banco di prova), e lo heap non tornava mai indietro. */
    heap_fondi_con_succ(resto);
}

/* =============================================================================
 * MALLOC GRANDI CON mmap (kernel 0.395, D64 point 2)
 *
 * A block of HEAP_MMAP_SOGLIA or more is a mapping of its own: free gives
 * it back whole (munmap) whatever is around it, and its pages come at the
 * first touch, already zero (calloc does not clear them). Out of the
 * address list and of the drawers, marked libero = HEAP_MAPPATO.
 * ! ONLY ON A KERNEL THAT REUSES THE HOLES munmap LEAVES (0.395, buchi_* in
 * kernel/mm/zone.c): on an older one every freed block would leave its
 * address space empty for ever, and heap_max comes soon. The test: SYS_STATAT
 * of the same kernel says EINVAL to a size 0, an older kernel ENOSYS.
 * Not with EXOS_MALLOC_CONTROLLA (its red zones walk the list). The calls
 * are the kernel's own: mmap() and munmap() of the libc look in the tables
 * of shm_open and of the mapped files, with their locks, under the heap's.
 * ============================================================================= */
#define HEAP_MAPPATO      2u
#define HEAP_MMAP_SOGLIA  (256u * 1024u)

static int heap_mmap_si(void)
{
    static int si = -1;

#ifdef EXOS_LIBC_PORTATI
    if (g_heap_controlla > 0) return 0;
#endif
    if (si < 0) si = _syscall5(317 /* SYS_STATAT */, (uintptr_t)(long)-100, (uintptr_t)"", 0, 0, 0) != -38;
    return si;
}

static void *heap_mappa(size_t utile)
{
    size_t  tot = (utile + BLOCCO_HDR + HEAP_PAGINA - 1u) & ~(size_t)(HEAP_PAGINA - 1u);
    Blocco    *b;
    MmapParams p;
    int32_t    r;

    if (tot < utile || tot > 0xFFFFF000u) return NULL;
    p.addr   = 0;
    p.length = (uint32_t)tot;
    p.prot   = 3;                       /* PROT_READ | PROT_WRITE */
    p.flags  = 0x22;                    /* MAP_PRIVATE | MAP_ANONYMOUS */
    p.fd     = -1;
    p.offset = 0;
    r = _syscall1(SYS_MMAP, (uintptr_t)&p);
    mm_dice("mmap-malloc", 0, p.length, 0, r);
    if (r == 0 || (uint32_t)r >= 0xFFFFF001u) return NULL;
    b = (Blocco *)(uintptr_t)(uint32_t)r;
    b->prec   = NULL;
    b->succ   = NULL;
    b->dim    = tot - BLOCCO_HDR;
    b->libero = HEAP_MAPPATO;
    return BLOCCO_DATI(b);
}

static void *heap_malloc_da(size_t size, int mappa);
static void *heap_malloc(size_t size)
{
    return heap_malloc_da(size, 1);
}

static void *heap_malloc_da(size_t size, int mappa)
{
    Blocco *b;
    size_t  utile;

    /* heap_malloc(0) puo' ritornare NULL o un puntatore unico: si ritorna un
     * blocco vero, cosi' heap_free() su quel puntatore e' legittima e il
     * chiamante non deve distinguere il caso. */
    if (size == 0) size = 1;

    utile = heap_allinea(size);
    if (utile < size) return NULL;      /* overflow dell'arrotondamento */
    if (mappa && utile >= HEAP_MMAP_SOGLIA && heap_mmap_si()) {
        void *m = heap_mappa(utile);

        if (m != NULL) return m;        /* no mapping: the heap, as before */
    }

    b = cassetto_cerca(utile);
    if (b == NULL) {
        b = heap_estendi(utile);
        if (b == NULL) return NULL;
        cassetto_togli(b);
    }
#ifdef EXOS_LIBC_PORTATI
    if (g_heap_controlla > 0) { if (b->prec) ctl_anello(b->prec); ctl_anello(b); }
#endif
    b->libero = 0;
    heap_spezza(b, utile);
    return BLOCCO_DATI(b);
}

/* Fonde `b` con il successivo, se sono entrambi liberi E fisicamente
 * adiacenti. L'adiacenza va CONTROLLATA e non data per scontata: due
 * chiamate a sbrk possono restituire aree separate, e fondere un buco
 * consegnerebbe al chiamante memoria che non gli appartiene. */
/* Assorbe in `b` il vicino successivo, se e' libero e adiacente. NON
 * guarda se `b` stesso e' libero.
 *
 * ! ESISTE PERCHE' realloc DEVE POTER ALLUNGARE UN BLOCCO ALLOCATO, e
 * prima non poteva. Il ramo "il vicino e' libero, mi allungo sul posto
 * senza copiare" chiamava heap_fondi_con_succ(), che comincia rifiutando
 * i blocchi non liberi: quindi non fondeva niente, la heap_spezza()
 * successiva vedeva `dim` invariato e rinunciava anche lei, e realloc
 * restituiva il puntatore dichiarando una dimensione che il blocco non
 * aveva mai avuto.
 *
 * Il guasto non si vedeva li'. Il chiamante scriveva i byte che gli erano
 * stati promessi, sfondando nell'intestazione del blocco successivo, e il
 * danno usciva alla malloc DOPO — che seguiva un puntatore fatto dei dati
 * dell'utente. Su cc1 e' uscito come `succ == 3`; nella prova che ora sta
 * in libctest esce come un fault all'indirizzo 0xa7a6a5a4, che sono
 * esattamente i byte di riempimento del test.
 *
 * La separazione in due funzioni non e' cosmetica: il controllo su
 * `b->libero` SERVE agli altri chiamanti. heap_free() e heap_memalign() chiamano
 * heap_fondi_con_succ(b->prec) senza sapere se il predecessore sia
 * libero, e fondere un blocco allocato col suo vicino consegnerebbe due
 * volte la stessa memoria. Quel controllo resta nel guscio; qui sotto
 * c'e' solo la fusione, per chi ha gia' stabilito che si puo' fare. */
static void heap_assorbi_succ(Blocco *b)
{
    Blocco *s = b->succ;

    if (s == NULL || !s->libero) return;
    if ((char *)b + BLOCCO_HDR + b->dim != (char *)s) return;

    cassetto_togli(s);
    if (b->libero) cassetto_togli(b);
    b->dim += BLOCCO_HDR + s->dim;
    b->succ = s->succ;
    if (s->succ) s->succ->prec = b;
    else         heap_ultimo = b;
    if (b->libero) cassetto_metti(b);
}

/* Fonde due blocchi LIBERI e adiacenti. E' la versione da usare quando
 * non si sa in che stato sia `b` — cioe' quasi sempre. */
static void heap_fondi_con_succ(Blocco *b)
{
    if (!b->libero) return;
    heap_assorbi_succ(b);
}

/* =============================================================================
 * heap_restituisci — la memoria torna al kernel
 *
 * PERCHE' ESISTE. Fino ad agosto 2026 heap_free() non chiamava MAI sbrk con un
 * incremento negativo: la memoria tornava disponibile per il processo, ma
 * non per il sistema. Un programma che allocasse a picchi — cioe'
 * qualunque compilatore: un albero di sintassi per funzione, buttato e
 * ricostruito — teneva il picco massimo fino alla propria uscita. Con un
 * cc1 e un `as` che girano di seguito sulla stessa macchina, il primo
 * affamava il secondo pur avendo gia' finito.
 *
 * COME. Solo la CODA dello heap si puo' restituire, perche' sbrk sposta un
 * confine e non ha un modo di bucare il mezzo. Quindi: se l'ultimo blocco
 * della lista e' libero e abbastanza grande, se ne restituisce l'eccesso.
 *
 * ! TRE CONDIZIONI, E OGNUNA EVITA UN GUASTO DIVERSO:
 *
 *   1. SI ARROTONDA A PAGINE INTERE. Il kernel libera pagine, non byte, e
 *      un residuo restituirebbe la pagina che contiene il nuovo confine —
 *      cioe' byte ancora vivi. Dalla 0.157 il kernel arrotonda per difetto
 *      per conto suo, ma chi chiama non deve appoggiarsi a quello.
 *
 *   2. SI CONTROLLA CHE IL BLOCCO SIA DAVVERO IN CIMA AL break, con
 *      sbrk(0). heap_ultimo e' l'ultimo blocco DELLA NOSTRA LISTA, che non
 *      e' la stessa cosa: fra la sua fine e il confine puo' esserci roba
 *      di qualcun altro (una mmap, per esempio) e restituirla sarebbe
 *      buttare via memoria che non ci appartiene.
 *
 *   3. SI TIENE SEMPRE UNA CODA (HEAP_TRATTIENI) e non si scende sotto
 *      HEAP_MIN_RESO. Senza, un ciclo che alloca e libera la stessa
 *      dimensione farebbe due syscall a giro: restituire e richiedere,
 *      all'infinito. E' lo stesso motivo per cui glibc ha M_TRIM_THRESHOLD.
 *
 * ! IL CONTROLLO DI TAGLIA VIENE PRIMA DI sbrk(0), ed e' voluto: e'
 * aritmetica pura, quindi la heap_free() normale — quella che non restituisce
 * niente — non paga nessuna syscall. Rimettere il conto dopo la sbrk(0)
 * annullerebbe il guadagno che l'allocatore nuovo era andato a prendere.
 * ============================================================================= */
/* Diventa 1 alla prima pthread_create e non torna piu' a 0. */
static volatile int g_ci_sono_fili = 0;

static void heap_restituisci(void)
{
    Blocco *b = heap_ultimo;
    char   *cima;
    size_t  totale, quanto;

    /* =====================================================================
     * ! CON PIU' FILI LO HEAP NON SI ACCORCIA (1 ottobre 2026, Exilla).
     *
     * Sul kernel di EX-OS sbrk e mmap spostano LO STESSO confine
     * (heap_end): una mmap anonima si prende le pagine in cima, proprio dove
     * lo heap della malloc cresce. Restituire e' fatto di due passi — leggere
     * la cima con sbrk(0), poi abbassarla con sbrk(-n) — e se in mezzo un
     * altro filo fa una mmap (il garbage collector di SpiderMonkey mappa a
     * blocchi da un mega) la cima e' salita, e sbrk(-n) toglie le ultime
     * pagine della SUA mappatura. Gecko cadeva leggendo un mutex «appena
     * oltre heap_end». Il lucchetto della malloc non basta: mmap non ci passa.
     * Con un filo solo la gara non c'e' e la memoria torna come prima.
     * ===================================================================== */
    if (g_ci_sono_fili) return;

    if (b == NULL || !b->libero) return;

    totale = BLOCCO_HDR + b->dim;       /* i byte che il blocco occupa */
    if (totale <= HEAP_TRATTIENI) return;

    quanto  = totale - HEAP_TRATTIENI;
    quanto &= ~(size_t)(HEAP_PAGINA - 1u);
    if (quanto < HEAP_MIN_RESO) return;

    cima = (char *)sbrk(0);
    if (cima == (char *)-1) return;
    if ((char *)b + totale != cima) return;

    if (sbrk(-(int)quanto) == (void *)-1) return;

    /* L'intestazione resta dov'e' — sta SOTTO la parte restituita — e il
     * blocco continua a esistere, solo piu' corto. Sfilarlo dalla lista
     * avrebbe voluto dire scrivere in `b` dopo averlo smappato. */
    cassetto_togli(b);
    b->dim -= quanto;
    cassetto_metti(b);
}

/* D64 step 1 (the user, 17 December 2026: "prima la 1"): free() of a block
 * of HEAP_RENDI or more gives its whole pages back to the kernel at once
 * (SYS_SCARTA, madvise DONTNEED's call) - the heap is one range that sbrk
 * and the threads' mmaps share, so once a thread exists heap_restituisci
 * cannot lower the top, and Exilla's 200 MB stayed its own until exit.
 * The pages read zero at the next touch; the free-list links at the start
 * of the merged block are never inside the range. An older kernel: ENOSYS,
 * nothing given, as before. */
#define HEAP_RENDI      (128u * 1024u)

static void heap_rendi(uintptr_t o0, uintptr_t o1, Blocco *m)
{
    uintptr_t m0 = (uintptr_t)BLOCCO_DATI(m) + sizeof(Legami);
    uintptr_t m1 = (uintptr_t)BLOCCO_DATI(m) + m->dim;
    uintptr_t da = o0 & ~(uintptr_t)(HEAP_PAGINA - 1);
    uintptr_t a  = (o1 + HEAP_PAGINA - 1) & ~(uintptr_t)(HEAP_PAGINA - 1);

    /* the pages the freed block shared with its neighbours are whole now
     * only if the neighbours are free too, that is inside the merged block */
    if (da < m0) da = (m0 + HEAP_PAGINA - 1) & ~(uintptr_t)(HEAP_PAGINA - 1);
    if (a > m1)  a  = m1 & ~(uintptr_t)(HEAP_PAGINA - 1);
    if (a > da) _syscall2(300, da, a - da);
}

static void heap_free(void *ptr)
{
    Blocco   *b, *prima;
    uintptr_t o0, o1;

    if (ptr == NULL) return;            /* heap_free(NULL) e' legittima */

    b = DATI_BLOCCO(ptr);
    if (b->libero == HEAP_MAPPATO) {    /* a mapping of its own (0.395) */
        /* ! the size is read BEFORE: after munmap the header is gone, and
         * mm_dice reading b->dim faulted every free of a big block */
        uint32_t l = (uint32_t)(b->dim + BLOCCO_HDR);
        int32_t  r = _syscall2(SYS_MUNMAP, (uintptr_t)b, l);

        mm_dice("munmap-free", (uint32_t)(uintptr_t)b, l, 0, r);
        (void)r;
        return;
    }

    /* Una doppia free corromperebbe la lista fondendo due volte lo stesso
     * blocco. Qui si ignora invece di proseguire: e' un difetto del
     * chiamante, ma il danno resterebbe suo solo fino al momento in cui
     * l'heap comincia a consegnare due volte lo stesso indirizzo. */
    if (b->libero) return;

    o0    = (uintptr_t)ptr;
    o1    = o0 + b->dim;
    prima = b->prec;
    b->libero = 1;
    cassetto_metti(b);
    heap_fondi_con_succ(b);
    if (b->prec) heap_fondi_con_succ(b->prec);
    if (o1 - o0 >= HEAP_RENDI) {
        /* b's header is gone if it went into the block before */
        Blocco *m = (prima && prima->libero && (uintptr_t)BLOCCO_DATI(prima) + prima->dim >= o1)
                    ? prima : b;
        heap_rendi(o0, o1, m);
    }

    /* Si prova a restituire solo se questa free ha toccato la CODA: negli
     * altri casi non c'e' niente da restituire e il controllo sarebbe
     * lavoro sprecato a ogni free. Dopo le fusioni il blocco in coda puo'
     * essere `b` oppure il suo predecessore, se b ci si e' fuso dentro. */
    if (heap_ultimo != NULL && heap_ultimo->libero) heap_restituisci();
}

/* =============================================================================
 * malloc_usable_size — quanti byte si possono davvero usare
 *
 * ! NON E' UN LUSSO GNU: e' cio' che permette a un raccoglitore di memoria di
 * sapere quanto sta occupando. QuickJS lo chiede per contare la memoria viva e
 * decidere QUANDO raccogliere; senza, lo standard prevede che si risponda 0 —
 * e allora il motore conta solo le taglie che ha chiesto lui, sbagliando per
 * difetto di tutto l'arrotondamento.
 *
 * ! IL NUMERO E' VERO, non la taglia chiesta: e' `dim` dell'intestazione,
 * cioe' quello che malloc ha davvero riservato dopo l'allineamento a otto e
 * l'eventuale rifiuto di spezzare un avanzo troppo piccolo. Chi scrive fin
 * la' dentro non corrompe niente, ed e' esattamente la promessa che questa
 * funzione fa.
 *
 * ! SU UN PUNTATORE CHE NON VIENE DA malloc IL RISULTATO NON HA SENSO, come
 * per free: si legge un'intestazione che non c'e'. NULL invece si accetta e
 * rende 0, perche' e' il caso che capita davvero.
 * ============================================================================= */
static size_t heap_malloc_usable_size(void *ptr)
{
    Blocco *b;

    if (ptr == NULL) return 0;

    b = DATI_BLOCCO(ptr);
    return b->dim;
}

static void *heap_calloc(size_t nmemb, size_t size)
{
    size_t tot = nmemb * size;
    void  *p;

    /* La moltiplicazione puo' traboccare, e un tetto superato in silenzio
     * darebbe un blocco piu' piccolo di quanto il chiamante crede — cioe'
     * una scrittura fuori dai suoi confini che nessuno segnala. */
    if (nmemb != 0 && tot / nmemb != size) return NULL;

    p = heap_malloc(tot);
    /* a mapping of its own comes zero (0.395): its pages are not touched */
    if (p && DATI_BLOCCO(p)->libero != HEAP_MAPPATO) memset(p, 0, tot);
    return p;
}

static void *heap_realloc(void *ptr, size_t size)
{
    Blocco *b;
    void   *nuovo;
    size_t  copia;

    if (ptr == NULL)  return heap_malloc(size);
    if (size == 0)    { heap_free(ptr); return NULL; }

    b = DATI_BLOCCO(ptr);

    /* (0.395) a mapping of its own: kept if the size still fits it and it
     * is not more than twice as big, else moved (malloc, copy, munmap) */
    if (b->libero == HEAP_MAPPATO) {
        if (b->dim >= heap_allinea(size) && heap_allinea(size) >= b->dim / 2u) return ptr;
        nuovo = heap_malloc(size);
        if (nuovo == NULL) return b->dim >= size ? ptr : NULL;
        memcpy(nuovo, ptr, b->dim < size ? b->dim : size);
        heap_free(ptr);
        return nuovo;
    }

    /* Sta gia' dentro: si tiene il blocco com'e'. Rimpicciolire spezzando
     * e' possibile, e si fa: su un buffer che cresce a raddoppi il
     * recupero non e' trascurabile. */
    if (b->dim >= heap_allinea(size)) {
        heap_spezza(b, heap_allinea(size));
        if (b->succ && b->succ->libero) heap_fondi_con_succ(b->succ);
        return ptr;
    }

    /* Il vicino successivo e' libero e adiacente: si allunga sul posto,
     * senza copiare niente. E' il caso frequente di un buffer che cresce
     * mentre nessun altro alloca in mezzo. */
    if (b->succ && b->succ->libero &&
        (char *)b + BLOCCO_HDR + b->dim == (char *)b->succ &&
        b->dim + BLOCCO_HDR + b->succ->dim >= heap_allinea(size)) {
        /* heap_assorbi_succ e non heap_fondi_con_succ: `b` e' ALLOCATO, e
         * la versione con guscio rifiuterebbe di fondere lasciando il
         * blocco della dimensione di prima. Vedi il commento esteso su
         * heap_assorbi_succ. */
        heap_assorbi_succ(b);
        heap_spezza(b, heap_allinea(size));
        return ptr;
    }

    nuovo = heap_malloc(size);
    if (nuovo == NULL) return NULL;     /* l'originale resta valido */

    /* Si copia il MINIMO fra vecchia e nuova dimensione. La versione
     * precedente copiava sempre `size`, cioe' leggeva oltre la fine del
     * blocco vecchio quando si ingrandiva. */
    copia = (b->dim < size) ? b->dim : size;
    memcpy(nuovo, ptr, copia);
    heap_free(ptr);
    return nuovo;
}

/* =============================================================================
 * ALLOCAZIONE ALLINEATA — memalign, aligned_alloc, posix_memalign
 *
 * CHI LE CHIEDE: la libstdc++. Dal C++17 un tipo con allineamento
 * superiore a quello naturale non passa piu' per `operator new(size_t)`
 * ma per `operator new(size_t, align_val_t)`, e l'implementazione di
 * quella nella libreria standard e' un involucro attorno a heap_memalign()
 * (libsupc++/new_opa.cc). Se memalign non c'e', la libstdc++ ne mette una
 * che ignora l'allineamento richiesto.
 *
 * COME SI FA CON QUESTO HEAP, dove i blocchi sono allineati a otto e
 * l'intestazione ne occupa sedici. Il trucco e' UNO SOLO: si chiede a
 * malloc un blocco abbastanza grande da contenere il risultato ovunque
 * cada l'allineamento, poi lo si SPEZZA IN DUE mettendo una vera
 * intestazione subito prima dell'indirizzo allineato.
 *
 *   prima:   [hdr b][........... dati grezzi ...........]
 *   dopo:    [hdr b][avanzo][hdr n][ dati allineati ....]
 *              ^libero              ^ e' questo che si restituisce
 *
 * ! LA CONSEGUENZA CHE CONTA: il puntatore restituito ha davanti a se'
 * un'intestazione normale, agganciata alla lista in ordine di indirizzo
 * come tutte. Quindi heap_free() lo tratta come un blocco qualunque, e la
 * fusione con i vicini funziona senza sapere nulla di tutto questo. Non
 * serve una `aligned_free`, e chi passa il puntatore a una heap_free() ignara
 * — per esempio codice di terzi — non rompe niente.
 *
 * La testa resta come blocco LIBERO invece di essere sprecata: su una
 * richiesta con allineamento 4096 sono fino a quattro KB che tornano
 * disponibili invece di restare in ostaggio del blocco allineato.
 * ============================================================================= */

static void *heap_memalign(size_t allineamento, size_t size)
{
    Blocco   *b, *nuovo;
    void     *grezzo;
    uintptr_t indirizzo;
    size_t    utile, offset, dim_orig;

    /* Deve essere una potenza di due: e' cio' che dicono sia POSIX sia il
     * C11, ed e' anche l'unica ipotesi sotto cui la maschera qui sotto
     * ha senso. */
    if (allineamento == 0 || (allineamento & (allineamento - 1u)) != 0) {
        errno = EINVAL;
        return NULL;
    }

    /* Fino a HEAP_ALLINEA byte non c'e' niente da fare: malloc gia' li garantisce. */
    if (allineamento <= HEAP_ALLINEA) return heap_malloc(size);

    if (size == 0) size = 1;
    utile = heap_allinea(size);
    if (utile < size) return NULL;              /* trabocco */

    /* Il margine e' `allineamento` (quanto al piu' si deve avanzare) piu'
     * un'intestazione (quella che va messa davanti al risultato). */
    if (utile + allineamento + BLOCCO_HDR < utile) return NULL;
    grezzo = heap_malloc_da(utile + allineamento + BLOCCO_HDR, 0);   /* split below: on the heap */
    if (grezzo == NULL) return NULL;

    if (((uintptr_t)grezzo & (allineamento - 1u)) == 0) {
        /* Gia' allineato per caso: succede spesso con allineamenti di 16
         * su un heap allineato a 8. Non si spezza niente. */
        return grezzo;
    }

    b        = DATI_BLOCCO(grezzo);
    dim_orig = b->dim;

    /* Il primo indirizzo allineato che lasci spazio a un'intestazione. */
    indirizzo = ((uintptr_t)grezzo + BLOCCO_HDR + allineamento - 1u)
                & ~(uintptr_t)(allineamento - 1u);

    nuovo  = (Blocco *)(indirizzo - BLOCCO_HDR);
    offset = (size_t)((char *)nuovo - (char *)grezzo);

    nuovo->dim    = dim_orig - offset - BLOCCO_HDR;
    nuovo->libero = 0;
    nuovo->prec   = b;
    nuovo->succ   = b->succ;

    if (b->succ) b->succ->prec = nuovo;
    else         heap_ultimo = nuovo;

    b->succ   = nuovo;
    b->dim    = offset;
    b->libero = 1;
    cassetto_metti(b);
    if (b->prec) heap_fondi_con_succ(b->prec);

    /* La coda in eccesso torna all'heap, se ne vale la pena. */
    heap_spezza(nuovo, utile);

    return BLOCCO_DATI(nuovo);
}

/* Il C11 pretende che `size` sia un multiplo di `allineamento`. Qui non si
 * fa rispettare: rifiutare renderebbe la funzione inutilizzabile come
 * ripiego di memalign, che e' l'uso che ne fa la libstdc++, e concedere in
 * piu' non rompe nessun programma corretto. */
/* ! NON IMPOSTA errno E NON RITORNA -1: posix_memalign e' l'eccezione
 * che RITORNA il codice di errore. Trattarla come le altre e' l'errore
 * classico su questa funzione. */
static int heap_posix_memalign(void **risultato, size_t allineamento, size_t size)
{
    void *p;

    if (risultato == NULL) return EINVAL;

    /* In piu' rispetto a memalign: POSIX chiede che l'allineamento sia
     * anche un multiplo di sizeof(void *). */
    if (allineamento < sizeof(void *) ||
        (allineamento & (allineamento - 1u)) != 0) {
        return EINVAL;
    }

    p = heap_memalign(allineamento, size);
    if (p == NULL) return ENOMEM;

    *risultato = p;
    return 0;
}

/* =============================================================================
 * ! LO HEAP HA UN LUCCHETTO (1 ottobre 2026, tappa 6 di Exilla).
 *
 * Non l'aveva: la lista dei blocchi si scorreva e si cuciva senza protezione,
 * e bastava che due fili allocassero insieme per rovinarla. Finche' i fili li
 * usavano pochi programmi di casa non si vedeva; Gecko alloca da decine di
 * fili e cadeva dentro malloc, scrivendo a un «indirizzo» che era un pezzo di
 * testo (0x72657377, «wser»).
 *
 * Le funzioni heap_* qui sopra sono quelle di prima, senza lucchetto, e si
 * chiamano fra loro (realloc usa malloc e free): il lucchetto lo prendono solo
 * queste, una volta per chiamata. E' mutex_prendi, il futex a tre stati: senza
 * contesa nessuna chiamata di sistema.
 * ============================================================================= */
void mutex_prendi(volatile int *m);
void mutex_lascia(volatile int *m);
static volatile int g_heap_lucchetto = 0;

/* =============================================================================
 * IL CONTROLLO DELLO HEAP (EXOS_MALLOC_CONTROLLA=1, 2 ottobre 2026)
 *
 * Per scoprire CHI scrive oltre la fine di un blocco. Gecko cadeva dentro
 * malloc seguendo un `succ` fatto di testo: il danno si vede lontano da dove
 * e' stato fatto, e senza strumenti il colpevole non ha nome.
 *
 * Con la variabile d'ambiente a 1 (letta alla prima allocazione, e da li'
 * non cambia: environ e' pronto prima dei costruttori, vedi libc_avvio.c)
 * ogni blocco ha in coda una ZONA ROSSA e una targhetta:
 *
 *   [hdr][byte chiesti][zona rossa 0xFD, almeno 16][targhetta]
 *   targhetta = magia, byte chiesti, quattro indirizzi di ritorno
 *
 * free e realloc controllano la zona rossa del blocco; malloc, mentre
 * scorre la lista, controlla che ogni `succ` punti dentro lo heap e indietro.
 * Al primo guasto stampa sullo stderr il blocco, chi lo aveva chiesto (i
 * ritorni si risolvono con addr2line o col nm del programma) e i byte attorno,
 * poi abort(). malloc_usable_size dice i byte chiesti, non `dim`: chi scrive
 * fino al numero che riceve non deve toccare la zona rossa.
 *
 * ! LA CATENA DEI CHIAMANTI SEGUE I FRAME POINTER: vale per il codice
 * compilato con -fno-omit-frame-pointer (Gecko lo e'); dove manca, si ferma
 * al primo anello che non sembra un frame dello stesso stack.
 *
 * ! SOLO NELLA libc.a DELLA TOOLCHAIN CROSS (EXOS_LIBC_PORTATI, vedi
 * tools/gcc-exos/prepara-cross.sh). Nella libc del Makefile ogni programma
 * del floppy che chiama malloc se lo sarebbe portato dentro, e il floppy non
 * si chiudeva piu'. Li' le ctl_* sono gusci vuoti e spariscono.
 * ============================================================================= */
#ifdef EXOS_LIBC_PORTATI
#define CTL_ZONA     16u
#define CTL_RITORNI  4
#define CTL_TARGA    (8u + (unsigned)sizeof(uintptr_t) * CTL_RITORNI)
#define CTL_EXTRA    (CTL_ZONA + CTL_TARGA)
/* the size asked plus the red zone; a size that would wrap becomes one no
 * allocation can give (voce 180 L: it wrapped to a few bytes, and ctl_marca
 * wrote the red zone past the block) */
#define CTL_PIU(n)   ((n) > (size_t)-1 - CTL_EXTRA ? (size_t)-1 : (n) + CTL_EXTRA)
#define CTL_MAGIA    0xC0DE5AFEu
#define CTL_ROSSO    0xFDu

typedef struct {
    uint32_t magia;
    uint32_t chiesti;
    uintptr_t ritorni[CTL_RITORNI];  /* uintptr_t (voce 180 L): 64-bit frames */
} CtlTarga;

static int g_heap_controlla = -1;           /* -1 = non ancora deciso */
ssize_t write(int fd, const void *buf, size_t n);

static int ctl_attivo(void)
{
    if (g_heap_controlla < 0) {
        const char *v = getenv("EXOS_MALLOC_CONTROLLA");
        g_heap_controlla = (v != NULL && v[0] == '1') ? 1 : 0;
    }
    return g_heap_controlla;
}

static CtlTarga *ctl_targa(Blocco *b)
{
    return (CtlTarga *)((char *)BLOCCO_DATI(b) + b->dim - CTL_TARGA);
}

static void ctl_scrivi(const char *s)
{
    write(2, s, strlen(s));
}

static void ctl_hex(const char *etichetta, uint32_t v)
{
    char buf[12];
    int  i;

    ctl_scrivi(etichetta);
    buf[0] = '0'; buf[1] = 'x';
    for (i = 0; i < 8; i++) buf[2 + i] = "0123456789abcdef"[(v >> (28 - 4 * i)) & 15u];
    buf[10] = ' '; buf[11] = 0;
    ctl_scrivi(buf);
}

/* `n` byte da `p` in esadecimale e come testo, sedici per riga. */
static void ctl_byte(const unsigned char *p, size_t n)
{
    size_t i, j;
    char   riga[80];

    for (i = 0; i < n; i += 16) {
        int k = 0;
        ctl_hex("\n  ", (uint32_t)(uintptr_t)(p + i));
        for (j = 0; j < 16 && i + j < n; j++) {
            riga[k++] = "0123456789abcdef"[p[i + j] >> 4];
            riga[k++] = "0123456789abcdef"[p[i + j] & 15u];
            riga[k++] = ' ';
        }
        riga[k++] = ' ';
        for (j = 0; j < 16 && i + j < n; j++)
            riga[k++] = (p[i + j] >= 32 && p[i + j] < 127) ? (char)p[i + j] : '.';
        riga[k] = 0;
        ctl_scrivi(riga);
    }
}

static void ctl_racconta(const char *cosa, Blocco *b)
{
    CtlTarga *t;
    int       i;

    ctl_scrivi("\n[MALLOC] ");
    ctl_scrivi(cosa);
    ctl_hex("\n  blocco ", (uint32_t)(uintptr_t)b);
    ctl_hex("dati ", (uint32_t)(uintptr_t)BLOCCO_DATI(b));
    ctl_hex("dim ", (uint32_t)b->dim);
    ctl_hex("libero ", (uint32_t)b->libero);
    ctl_hex("prec ", (uint32_t)(uintptr_t)b->prec);
    ctl_hex("succ ", (uint32_t)(uintptr_t)b->succ);
    if (!b->libero && b->dim >= CTL_EXTRA && b->dim < 0x40000000u) {
        t = ctl_targa(b);
        ctl_hex("\n  targhetta: magia ", t->magia);
        ctl_hex("chiesti ", t->chiesti);
        ctl_scrivi("\n  chiesto da:");
        for (i = 0; i < CTL_RITORNI; i++) ctl_hex(" ", (uint32_t)t->ritorni[i]);
        ctl_scrivi("\n  fine dei dati e zona rossa:");
        if (t->chiesti <= b->dim) {
            size_t da = t->chiesti > 48 ? t->chiesti - 48 : 0;
            ctl_byte((unsigned char *)BLOCCO_DATI(b) + da, b->dim - da);
        }
    }
    ctl_scrivi("\n");
}

/* Marca un blocco appena dato: zona rossa, targhetta, chiamanti. */
static void *ctl_marca(void *p, size_t chiesti, void *cornice)
{
    Blocco        *b;
    CtlTarga      *t;
    unsigned char *z;
    /* ! A FRAME IS TWO WORDS OF THE MACHINE (voce 180 L): with uint32_t
     * the 64-bit walk read half of the saved frame pointer as the return
     * address and stopped at the first frame */
    uintptr_t     *fp = (uintptr_t *)cornice;
    int            i;

    if (p == NULL) return NULL;
    b = DATI_BLOCCO(p);
    t = ctl_targa(b);
    z = (unsigned char *)p + chiesti;
    memset(z, CTL_ROSSO, (size_t)((unsigned char *)t - z));
    t->magia   = CTL_MAGIA;
    t->chiesti = (uint32_t)chiesti;
    for (i = 0; i < CTL_RITORNI; i++) {
        uintptr_t *succ;
        if (fp == NULL || ((uintptr_t)fp & (sizeof(uintptr_t) - 1u)) != 0) { t->ritorni[i] = 0; continue; }
        t->ritorni[i] = fp[1];
        succ = (uintptr_t *)fp[0];
        if (fp[1] == 0 || succ <= fp || (uintptr_t)succ - (uintptr_t)fp > 0x100000u) fp = NULL;
        else fp = succ;
    }
    return p;
}

/* Controlla zona rossa e targhetta di un blocco che sta per essere liberato o
 * spostato. Al guasto racconta e abortisce. */
static void ctl_verifica(void *p, const char *chi)
{
    Blocco        *b = DATI_BLOCCO(p);
    CtlTarga      *t;
    unsigned char *z;

    if (b->libero) { ctl_racconta(chi, b); ctl_scrivi("  (blocco gia' libero)\n"); abort(); }
    if (b->dim < CTL_EXTRA) { ctl_racconta(chi, b); abort(); }
    t = ctl_targa(b);
    if (t->magia != CTL_MAGIA || t->chiesti > b->dim - CTL_EXTRA) {
        ctl_racconta("targhetta rovinata: scritto oltre la zona rossa", b);
        abort();
    }
    for (z = (unsigned char *)p + t->chiesti; z < (unsigned char *)t; z++) {
        if (*z != CTL_ROSSO) {
            ctl_racconta("zona rossa scritta: qualcuno e' andato oltre i byte chiesti", b);
            abort();
        }
    }
}

/* Dentro heap_malloc, per ogni blocco della lista: `succ` deve stare nello
 * heap, dopo `b`, e puntare indietro a `b`. */
static void ctl_anello(Blocco *b)
{
    Blocco *s = b->succ;

    if (s == NULL) return;
    if (((uintptr_t)s & (HEAP_ALLINEA - 1u)) != 0 || s <= b || s > heap_ultimo ||
        s->prec != b) {
        ctl_racconta("intestazione rovinata (succ non valido)", b);
        if (b->prec) {
            ctl_racconta("il blocco prima, il probabile colpevole:", b->prec);
        }
        ctl_scrivi("  byte attorno all'intestazione:");
        ctl_byte((unsigned char *)b - 48, 48 + BLOCCO_HDR);
        ctl_scrivi("\n");
        abort();
    }
}
/* EXOS_MMAP_DICE=1: ogni sbrk, mmap, munmap e mprotect su stderr, una riga
 * ciascuno (indirizzo, byte, prot|flag<<8, risultato). Per scoprire chi ha
 * tolto la scrittura a una pagina che la malloc credeva sua. */
static void mm_dice(const char *op, uint32_t a, uint32_t l, uint32_t x, int32_t r)
{
    static int dice = -1;

    if (dice < 0) {
        const char *v = getenv("EXOS_MMAP_DICE");
        dice = (v != NULL && v[0] == '1');
    }
    if (!dice) return;
    ctl_scrivi("[MM] ");
    ctl_scrivi(op);
    ctl_hex(" ", a);
    ctl_hex("", l);
    ctl_hex("", x);
    ctl_hex("-> ", (uint32_t)r);
    ctl_scrivi("\n");
}

#else  /* il controllo e' solo nella libc.a del software portato: vedi prepara-cross.sh */
#define CTL_EXTRA 0u
#define CTL_PIU(n) (n)
typedef struct { uint32_t chiesti; } CtlTarga;
static int       ctl_attivo(void) { return 0; }
static CtlTarga *ctl_targa(Blocco *b) { (void)b; return NULL; }
static void     *ctl_marca(void *p, size_t n, void *c) { (void)n; (void)c; return p; }
static void      ctl_verifica(void *p, const char *c) { (void)p; (void)c; }
#endif

void *malloc(size_t size)
{
    void *p;
    mutex_prendi(&g_heap_lucchetto);
    if (ctl_attivo())
        p = ctl_marca(heap_malloc(CTL_PIU(size)), size, __builtin_frame_address(0));
    else
        p = heap_malloc(size);
    mutex_lascia(&g_heap_lucchetto);
    return p;
}

void free(void *ptr)
{
    if (ptr == NULL) return;
    mutex_prendi(&g_heap_lucchetto);
    if (ctl_attivo()) ctl_verifica(ptr, "free");
    heap_free(ptr);
    mutex_lascia(&g_heap_lucchetto);
}

void *calloc(size_t nmemb, size_t size)
{
    void  *p;
    size_t tot = nmemb * size;

    if (nmemb != 0 && tot / nmemb != size) return NULL;
    mutex_prendi(&g_heap_lucchetto);
    if (ctl_attivo()) {
        p = ctl_marca(heap_malloc(CTL_PIU(tot)), tot, __builtin_frame_address(0));
        if (p) memset(p, 0, tot);
    } else {
        p = heap_calloc(nmemb, size);
    }
    mutex_lascia(&g_heap_lucchetto);
    return p;
}

void *realloc(void *ptr, size_t size)
{
    void *p;
    mutex_prendi(&g_heap_lucchetto);
    if (ctl_attivo() && ptr != NULL && size != 0) {
        /* Sempre spostato: la zona rossa va rifatta comunque. */
        uint32_t vecchi;
        ctl_verifica(ptr, "realloc");
        vecchi = ctl_targa(DATI_BLOCCO(ptr))->chiesti;
        p = ctl_marca(heap_malloc(CTL_PIU(size)), size, __builtin_frame_address(0));
        if (p) {
            memcpy(p, ptr, vecchi < size ? vecchi : size);
            heap_free(ptr);
        }
    } else if (ctl_attivo() && ptr == NULL) {
        p = ctl_marca(heap_malloc(CTL_PIU(size)), size, __builtin_frame_address(0));
    } else if (ctl_attivo()) {
        ctl_verifica(ptr, "realloc a zero");
        heap_free(ptr);
        p = NULL;
    } else {
        p = heap_realloc(ptr, size);
    }
    mutex_lascia(&g_heap_lucchetto);
    return p;
}

void *memalign(size_t allineamento, size_t size)
{
    void *p;
    mutex_prendi(&g_heap_lucchetto);
    if (ctl_attivo())
        p = ctl_marca(heap_memalign(allineamento, CTL_PIU(size)), size,
                      __builtin_frame_address(0));
    else
        p = heap_memalign(allineamento, size);
    mutex_lascia(&g_heap_lucchetto);
    return p;
}

void *aligned_alloc(size_t allineamento, size_t size)
{
    return memalign(allineamento, size);
}

int posix_memalign(void **risultato, size_t allineamento, size_t size)
{
    int r;
    mutex_prendi(&g_heap_lucchetto);
    if (ctl_attivo()) {
        r = heap_posix_memalign(risultato, allineamento, CTL_PIU(size));
        if (r == 0) ctl_marca(*risultato, size, __builtin_frame_address(0));
    } else {
        r = heap_posix_memalign(risultato, allineamento, size);
    }
    mutex_lascia(&g_heap_lucchetto);
    return r;
}

size_t malloc_usable_size(void *ptr)
{
    size_t n;
    mutex_prendi(&g_heap_lucchetto);
    if (ctl_attivo() && ptr != NULL) n = ctl_targa(DATI_BLOCCO(ptr))->chiesti;
    else                             n = heap_malloc_usable_size(ptr);
    mutex_lascia(&g_heap_lucchetto);
    return n;
}

/* =============================================================================
 * Funzioni di utilità aggiuntive
 * ============================================================================= */

/* Il ritorno di una funzione POSIX: il codice va in errno, il chiamante
 * riceve -1. E' il punto in cui si applica la regola dichiarata in testa al
 * file — chi vuole il numero usa errno, chi vuole un messaggio strerror().
 *
 * ! SOLO PER LE FUNZIONI CON UN NOME POSIX. Le nostre continuano a
 * ritornare -errno: vedi il commento in testa al file. */
static int32_t err_posix(int32_t r)
{
    if (r < 0) { errno = -r; return -1; }
    return r;
}

/* Variadica come su POSIX, e non per gusto della compatibilita': ogni
 * programma che crea un file scrive open(path, O_CREAT|O_WRONLY, 0644), e
 * con un prototipo a due argomenti quella riga non compila. Il terzo
 * argomento — i permessi — EX-OS lo IGNORA, perche' non ha proprietari
 * ne' permessi sui file; leggerlo lo stesso e' l'unico modo di non
 * lasciare un argomento sullo stack che nessuno toglie. */
/* Directory descriptors only in the libc of ports (the cross toolchain's
 * libc.a and ld-exos.so): in the Makefile's libc, open() would drag
 * realpath, malloc and a lock into every program of the floppy and of
 * rdboot, ~11 KB each - the 1.44 MB boot image of exos64.iso stopped
 * closing (1/12/2026), as backtrace did before. */
#if defined(EXOS_LIBC_PORTATI) && !defined(EXOS_LIBC_SO)
#define EXOS_DIRFD 1
#endif
#ifdef EXOS_DIRFD
static int dirfd_dopo_open(int fd, const char *path, int flags);   /* below */
#endif
int open(const char *path, int flags, ...)
{
    unsigned int modo = 0;          /* kernel 0.388: the mode, the umask is the kernel's */

    if (flags & O_CREAT) {
        __builtin_va_list args;
        __builtin_va_start(args, flags);
        modo = 0xE0D00000u | ((unsigned int)__builtin_va_arg(args, int) & 07777u);  /* EXOS_MODO_DATO */
        __builtin_va_end(args);
    }
    /* O_NOCTTY: vedi libc.h. Il kernel non lo conosce.
     * O_CLOEXEC goes through: the kernel keeps it since 0.349;
     * O_NOFOLLOW too since 0.382 (ELOOP on a link; older kernels ignore it) */
    /* O_DIRECTORY (0x10000) is the libc's: see DIRECTORY DESCRIPTORS */
#ifdef EXOS_DIRFD
    return dirfd_dopo_open(err_posix(_syscall3(SYS_OPEN, (uintptr_t)path,
                                     (uint32_t)(flags & ~(0x100 | 0x10000)), modo)),
                           path, flags);
#else
    flags &= ~(0x100 | 0x10000);
    return err_posix(_syscall3(SYS_OPEN, (uintptr_t)path, (uint32_t)flags, modo));
#endif
}

int creat(const char *path, mode_t mode)
{
    return open(path, O_WRONLY | O_CREAT | O_TRUNC, mode);
}

/* =============================================================================
 * THE DESCRIPTORS THE LIBC SERVES: sockets, epoll sets, shm zones (0.281)
 *
 * The kernel does not run them - ip.drv does, or the shm code below - but
 * since kernel 0.281 it GIVES THEIR NUMBERS (SYS_FD_RISERVA): the lowest
 * free one, among files and pipes, as POSIX wants, and as many as the
 * program's RLIMIT_NOFILE (the user's choice, 27 October 2026: no ceiling
 * in the code, only in a configuration that can be changed). Until 0.280
 * they lived in fixed ranges of the libc - sockets 1024-2047, shm
 * 2048-3071, epoll 3072-3135 - and a server could not hold a 1025th client.
 *
 * Here the libc remembers WHAT each number is: a table indexed by the
 * descriptor, in blocks that are added as numbers grow and never move (a
 * thread reading it while another adds a block is safe; an old directory is
 * never freed, like in the kernel's FdTabella).
 *
 * ! WITH A KERNEL BEFORE 0.281 (SYS_FD_RISERVA answers ENOSYS) the numbers
 * come from the old ranges, so a program built today still runs on a
 * system that has not been updated yet.
 * ============================================================================= */
#define SYS_FD_RISERVA  256
#define SYS_FD_LIMITE   257
#define FDL_PRESA       1               /* = FD_SERV_PRESA in the kernel */
#define FDL_EPOLL       2               /* = FD_SERV_EPOLL */
#define FDL_SHM         3               /* = FD_SERV_SHM */
#ifdef EXOS_LIBC_SO
#define E_PRESA(fd)     0               /* nella libc.so i socket non ci sono */
#define E_SHMFD(fd)     0
#define E_EPFD(fd)      0
#else
#define FDL_BLOCCO      256
typedef struct { unsigned char tipo; void *ogg; } FdLibc;
typedef struct FdlIndice {
    struct FdlIndice *prima;            /* the directory this one replaced */
    unsigned int      posti;
    FdLibc           *blocco[];
} FdlIndice;
static FdlIndice    *g_fdl;
static volatile int  g_fdl_m;
static int           g_fdl_vecchio;     /* 1: kernel before 0.281, old ranges */

static FdLibc *fdl_voce(int fd)
{
    FdlIndice   *ind = __atomic_load_n(&g_fdl, __ATOMIC_ACQUIRE);
    unsigned int b;
    FdLibc      *blk;

    if (fd < 0 || ind == NULL) return NULL;
    b = (unsigned int)fd / FDL_BLOCCO;
    if (b >= ind->posti) return NULL;
    blk = __atomic_load_n(&ind->blocco[b], __ATOMIC_ACQUIRE);
    return blk ? &blk[(unsigned int)fd % FDL_BLOCCO] : NULL;
}
static int fdl_tipo(int fd)
{
    FdLibc *v = fdl_voce(fd);
    return v ? __atomic_load_n(&v->tipo, __ATOMIC_ACQUIRE) : 0;
}
static void *fdl_ogg(int fd, int tipo)
{
    FdLibc *v = fdl_voce(fd);
    return (v && __atomic_load_n(&v->tipo, __ATOMIC_ACQUIRE) == tipo) ? v->ogg : NULL;
}
#define E_PRESA(fd)     (fdl_tipo(fd) == FDL_PRESA)
#define E_SHMFD(fd)     (fdl_tipo(fd) == FDL_SHM)
#define E_EPFD(fd)      (fdl_tipo(fd) == FDL_EPOLL)

/* Writes number fd as `tipo`/`ogg`; the caller holds g_fdl_m. */
static int fdl_metti(int fd, int tipo, void *ogg)
{
    unsigned int b = (unsigned int)fd / FDL_BLOCCO, i;
    FdlIndice   *ind = g_fdl;
    FdLibc      *v;

    if (ind == NULL || b >= ind->posti) {
        unsigned int posti = ind ? ind->posti * 2u : 8u;
        FdlIndice   *n;

        while (posti <= b) posti *= 2u;
        n = (FdlIndice *)calloc(1, sizeof(FdlIndice) + posti * sizeof(FdLibc *));
        if (n == NULL) return -12;                          /* ENOMEM */
        n->posti = posti;
        for (i = 0; ind && i < ind->posti; i++) n->blocco[i] = ind->blocco[i];
        n->prima = ind;                                     /* never freed */
        __atomic_store_n(&g_fdl, n, __ATOMIC_RELEASE);
        ind = n;
    }
    if (ind->blocco[b] == NULL) {
        FdLibc *blk = (FdLibc *)calloc(FDL_BLOCCO, sizeof(FdLibc));
        if (blk == NULL) return -12;
        __atomic_store_n(&ind->blocco[b], blk, __ATOMIC_RELEASE);
    }
    v = &ind->blocco[b][(unsigned int)fd % FDL_BLOCCO];
    v->ogg = ogg;
    __atomic_store_n(&v->tipo, (unsigned char)tipo, __ATOMIC_RELEASE);
    return 0;
}

/* A number for a new socket/epoll set/shm zone: from the kernel, or with an
 * old kernel from the old range of its kind. -errno on failure. */
static int fdl_prendi(int tipo, void *ogg)
{
    int fd = -1, r;

    if (!g_fdl_vecchio) {
        fd = (int)_syscall3(SYS_FD_RISERVA, (uint32_t)tipo, 0, 0);
        if (fd == -38 /* ENOSYS */) g_fdl_vecchio = 1;
        else if (fd < 0) return fd;
    }
    mutex_prendi(&g_fdl_m);
    if (g_fdl_vecchio) {
        int da = tipo == FDL_PRESA ? 1024 : tipo == FDL_SHM ? 2048 : 3072;
        int a  = tipo == FDL_PRESA ? 2048 : tipo == FDL_SHM ? 3072 : 3136;

        for (fd = da; fd < a && fdl_tipo(fd) != 0; fd++) ;
        if (fd == a) { mutex_lascia(&g_fdl_m); return -24; }      /* EMFILE */
    }
    r = fdl_metti(fd, tipo, ogg);
    mutex_lascia(&g_fdl_m);
    if (r < 0) {
        if (!g_fdl_vecchio) _syscall1(SYS_CLOSE, (uint32_t)fd);
        return r;
    }
    return fd;
}

/* Forgets number fd and gives it back to the kernel. ! The table first: the
 * kernel may give the number to another thread at once, and its fdl_metti
 * must not be undone by this one. */
static void fdl_lascia(int fd)
{
    FdLibc *v;

    mutex_prendi(&g_fdl_m);
    v = fdl_voce(fd);
    if (v) { __atomic_store_n(&v->tipo, 0, __ATOMIC_RELEASE); v->ogg = NULL; }
    mutex_lascia(&g_fdl_m);
    if (!g_fdl_vecchio) _syscall1(SYS_CLOSE, (uint32_t)fd);
}

/* ! THROUGH POINTERS THAT ONLY shm_open FILLS, and not direct calls. close,
 * fstat, mmap and munmap are in every program; naming the shm functions from
 * them made the linker pull the whole of shm into every program that closes
 * a file — and the floppy lost 4 KB to it. A program that never calls
 * shm_open now pays four null pointers. */
struct stat;
static int  (*g_shm_chiudi)(int fd);
static int  (*g_shm_fstat)(int fd, struct stat *st);
static long (*g_shm_mmap)(size_t lung, int fd, long off);
static int  (*g_shm_munmap)(void *addr);
static int  (*g_shm_dup)(int fd);
static int  (*g_shm_dup2)(int vecchio, int nuovo);
/* shm_open's zone of number fd, +1 (0 = not a zone) */
#define SHMFD_ZONA(fd)  ((int)(uintptr_t)fdl_ogg((fd), FDL_SHM))
#endif

/* The sockets and epoll sets across fork (kernel 0.313): set by the first
 * socket() or epoll_create; fork calls g_prese_padre in the parent (with the
 * child's pid) and g_prese_figlio in the child. Pointers, as the shm ones
 * above: a program that forks and has no sockets does not pull the socket
 * code in. See prese_al_figlio. */
static void (*g_prese_figlio)(void);
static void (*g_prese_padre)(int figlio);
#ifndef EXOS_LIBC_SO
static int     presa_chiudi(int fd);
static int     presa_fcntl(int fd, int cmd, unsigned int arg);
static int     presa_ioctl(int fd, unsigned int req, void *arg);
static int     epoll_chiudi(int fd);
#else
#define epoll_chiudi(fd)            (-1)
#define presa_chiudi(fd)            (-1)
#define presa_fcntl(fd, cmd, arg)   (-1)
#define presa_ioctl(fd, req, arg)   (-1)
#define poll_misto(f, n, t, m)      (-1)
#endif
ssize_t        send(int fd, const void *buf, size_t n, int flag);
ssize_t        recv(int fd, void *buf, size_t n, int flag);

#ifdef EXOS_DIRFD
/* =============================================================================
 * DIRECTORY DESCRIPTORS (1 December 2026, the user's choice: in the libc, by
 * path; LibreOffice's boost filesystem, CPython, coreutils)
 *
 * The kernel opens a directory read-only since 0.279 (fstat, fsync, a
 * descriptor like any other), but cannot say which path a descriptor has.
 * So the libc remembers it when a directory is opened - open with
 * O_DIRECTORY, or a read-only open that turns out to be one (Python's
 * shutil.rmtree does open(dir, O_RDONLY)) - and openat, fstatat, unlinkat,
 * mkdirat, renameat, readlinkat, fchownat, fchmodat, faccessat, utimensat,
 * fchdir, fdopendir join it with the relative name. dup, dup2, fcntl's
 * F_DUPFD carry it, close forgets it; fork copies the whole libc, so the
 * child has it too.
 *
 * ! A DIRECTORY RENAMED WHILE OPEN KEEPS ITS OLD NAME HERE; Linux follows
 * the directory itself. Accepted with the choice; the kernel could do it on
 * the inode one day.
 * ! No ceiling: the table doubles with the highest descriptor seen.
 * ============================================================================= */
char *realpath(const char *path, char *resolved);    /* below */
int   fstat(int fd, struct stat *st);                 /* below */
static char        **g_dirfd_perc;     /* by descriptor: its absolute path, or 0 */
static int           g_dirfd_posti;
static volatile int  g_dirfd_m;

/* takes `abs` (malloc'd), frees it on failure */
static int dirfd_metti(int fd, char *abs)
{
    if (fd < 0 || !abs) { free(abs); return -1; }
    mutex_prendi(&g_dirfd_m);
    if (fd >= g_dirfd_posti) {
        int    posti = g_dirfd_posti ? g_dirfd_posti : 16, i;
        char **n;

        while (posti <= fd) posti *= 2;
        n = (char **)realloc(g_dirfd_perc, (size_t)posti * sizeof(char *));
        if (!n) { mutex_lascia(&g_dirfd_m); free(abs); errno = ENOMEM; return -1; }
        for (i = g_dirfd_posti; i < posti; i++) n[i] = 0;
        g_dirfd_perc = n;
        g_dirfd_posti = posti;
    }
    free(g_dirfd_perc[fd]);
    g_dirfd_perc[fd] = abs;
    mutex_lascia(&g_dirfd_m);
    return 0;
}

static void dirfd_togli(int fd)
{
    char *v = 0;

    if (fd < 0 || fd >= g_dirfd_posti) return;
    mutex_prendi(&g_dirfd_m);
    if (fd < g_dirfd_posti) { v = g_dirfd_perc[fd]; g_dirfd_perc[fd] = 0; }
    mutex_lascia(&g_dirfd_m);
    free(v);
}

/* a malloc'd copy of fd's path, 0 if fd is not a directory we know */
static char *dirfd_copia(int fd)
{
    char *c = 0;

    if (fd < 0 || fd >= g_dirfd_posti) return 0;
    mutex_prendi(&g_dirfd_m);
    if (fd < g_dirfd_posti && g_dirfd_perc[fd]) {
        size_t l = strlen(g_dirfd_perc[fd]) + 1;
        c = (char *)malloc(l);
        if (c) memcpy(c, g_dirfd_perc[fd], l);
    }
    mutex_lascia(&g_dirfd_m);
    return c;
}

/* after dup and company: the copy is the same directory */
static void dirfd_copia_su(int da, int a)
{
    if (a < 0 || da == a) return;
    if (a < g_dirfd_posti) dirfd_togli(a);
    if (da >= 0 && da < g_dirfd_posti) {
        char *c = dirfd_copia(da);
        if (c) dirfd_metti(a, c);
    }
}

/* after a successful open: O_DIRECTORY must be a directory (else ENOTDIR,
 * the descriptor closed); a directory opened read-only is remembered.
 * Returns fd, or -1 with errno. */
static int dirfd_dopo_open(int fd, const char *path, int flags)
{
    struct stat st;

    if (fd < 0) return fd;
    if (!(flags & 0x10000 /* O_DIRECTORY */) &&
        ((flags & 3) != 0 /* O_RDONLY */ || (flags & 0x40 /* O_CREAT */))) return fd;
    if (fstat(fd, &st) != 0 || !S_ISDIR(st.st_mode)) {
        if (flags & 0x10000) {
            _syscall1(SYS_CLOSE, (uint32_t)fd);
            errno = ENOTDIR;
            return -1;
        }
        return fd;
    }
    dirfd_metti(fd, realpath(path, NULL));
    return fd;
}

/* The path an *at function works on: absolute or with AT_FDCWD as given,
 * otherwise dirfd's directory joined with it. malloc'd; 0 and errno:
 * EBADF for a descriptor not open, ENOTDIR for one that is not a directory,
 * ENOSYS for a directory the libc did not see opened (inherited at exec). */
static char *at_percorso(int dirfd, const char *path)
{
    char  *base, *r;
    size_t lb, lp;

    if (!path) { errno = EFAULT; return 0; }
    lp = strlen(path);
    if (path[0] == '/' || dirfd == -100 /* AT_FDCWD */) {
        r = (char *)malloc(lp + 1);
        if (!r) { errno = ENOMEM; return 0; }
        memcpy(r, path, lp + 1);
        return r;
    }
    base = dirfd_copia(dirfd);
    if (!base) {
        struct stat st;
        if (fstat(dirfd, &st) != 0) { errno = EBADF; return 0; }
        errno = S_ISDIR(st.st_mode) ? ENOSYS : ENOTDIR;
        return 0;
    }
    if (lp == 0) return base;                    /* AT_EMPTY_PATH: the directory */
    lb = strlen(base);
    r = (char *)malloc(lb + 1 + lp + 1);
    if (!r) { free(base); errno = ENOMEM; return 0; }
    memcpy(r, base, lb);
    if (lb == 0 || base[lb - 1] != '/') r[lb++] = '/';
    memcpy(r + lb, path, lp + 1);
    free(base);
    return r;
}
#endif /* EXOS_DIRFD: directory descriptors */

int close(int fd)
{
    if (E_PRESA(fd)) return presa_chiudi(fd);
    if (E_EPFD(fd))  return epoll_chiudi(fd);
#ifndef EXOS_LIBC_SO
    if (E_SHMFD(fd) && g_shm_chiudi) return g_shm_chiudi(fd);
#endif
#ifdef EXOS_DIRFD
    dirfd_togli(fd);
#endif
    return err_posix(_syscall1(SYS_CLOSE, (uint32_t)fd));
}

/* dup/dup2/fcntl — vedi il commento esteso in kernel/syscall/syscall_impl.c.
 *
 * ! I due descrittori condividono il FILE, non la POSIZIONE: ognuno si
 * ricorda per conto suo dove era arrivato, mentre su POSIX una read() da
 * uno dei due sposta anche l'altro. Chi legge da un fd duplicato faccia
 * una lseek() esplicita invece di dare per scontato di ripartire da capo. */
#ifndef EXOS_LIBC_SO
static int presa_dup(int fd);
#endif
int dup(int fd)
{
#ifndef EXOS_LIBC_SO
    if (E_PRESA(fd)) return presa_dup(fd);         /* voce 35 */
#endif
#ifndef EXOS_LIBC_SO
    if (E_SHMFD(fd)) {
        if (g_shm_dup) return g_shm_dup(fd);
        errno = EBADF;
        return -1;
    }
#endif
#ifdef EXOS_DIRFD
    {
        int n = (int)err_posix(_syscall1(SYS_DUP, (uint32_t)fd));
        dirfd_copia_su(fd, n);
        return n;
    }
#else
    return (int)err_posix(_syscall1(SYS_DUP, (uint32_t)fd));
#endif
}

#ifndef EXOS_LIBC_SO
static int fdl_dup2(int vecchio, int nuovo);
#endif
int dup2(int vecchio, int nuovo)
{
#ifndef EXOS_LIBC_SO
    /* A socket or a shm zone on either side (22/12/2026): it was EOPNOTSUPP,
     * and vsftpd's child, writing its greeting on the socket it had put on
     * descriptor 0, got EBADF and every client hung up on a silent server. */
    if (E_PRESA(vecchio) || E_PRESA(nuovo) || E_SHMFD(vecchio) || E_SHMFD(nuovo))
        return fdl_dup2(vecchio, nuovo);
#endif
#ifdef EXOS_DIRFD
    {
        int n = (int)err_posix(_syscall2(SYS_DUP2, (uint32_t)vecchio, (uint32_t)nuovo));
        dirfd_copia_su(vecchio, n);
        return n;
    }
#else
    return (int)err_posix(_syscall2(SYS_DUP2, (uint32_t)vecchio, (uint32_t)nuovo));
#endif
}

/* A lock as the kernel wants it (KFlock in kernel/include/syscall.h): the
 * offset from the start of the file and a length that is not negative. It is
 * done here because struct flock has two shapes at 32 bit, by the size of
 * off_t, and fcntl and fcntl64 fill this one from theirs. */
typedef struct {
    int32_t tipo;
    int32_t pid;
    long long inizio;
    long long lung;
} KFlock;

long lseek(int fd, long off, int da);

static int luc_chiedi(int fd, int cmd, int come, KFlock *k)
{
    long long base = 0;

    if (E_PRESA(fd)) { k->tipo = 2 /* F_UNLCK */; return 0; }
#ifndef EXOS_LIBC_SO
    if (E_SHMFD(fd)) { k->tipo = 2 /* F_UNLCK */; return 0; }
#endif
    if (come == 1 /* SEEK_CUR */) {
        base = (long long)lseek(fd, 0, 1);
    } else if (come == 2 /* SEEK_END */) {
        long qui = lseek(fd, 0, 1);

        base = (long long)lseek(fd, 0, 2);
        (void)lseek(fd, qui, 0);
    } else if (come != 0) {
        errno = EINVAL;
        return -1;
    }
    k->inizio += base;
    /* POSIX: a negative length is the bytes before the start */
    if (k->lung < 0) { k->inizio += k->lung; k->lung = -k->lung; }
    if (k->inizio < 0) { errno = EINVAL; return -1; }
    if (cmd == 7 /* F_SETLKW: a cancellation point (0.349) */) {
        void   *pf = punto_entra();
        int32_t r  = punto_eintr(_syscall3(pn(SYS_FCNTL), (uint32_t)fd, (uint32_t)cmd, (uintptr_t)k));

        punto_esci(pf);
        return (int)err_posix(r);
    }
    return (int)err_posix(_syscall3(SYS_FCNTL, (uint32_t)fd, (uint32_t)cmd, (uintptr_t)k));
}

/* struct flock is in <fcntl.h>, which this file does not include */
struct flock_exos {
    short l_type;
    short l_whence;
    long  l_start;
    long  l_len;
    int   l_pid;
};

#ifndef __x86_64__
/* ! AT 32 BIT THE SHAPE OF struct flock DEPENDS ON THE PROGRAM. SQLite compiles
 * itself with _FILE_OFFSET_BITS=64 and gets here by the name fcntl64 (EXOS_LFS
 * in libc.h). A program built before that name existed calls fcntl with the
 * long struct: it reads l_len from the high half of l_start, 0, and locks up to
 * the end of the file: more than it asked, never less. */
struct flock64_exos {
    short     l_type;
    short     l_whence;
    long long l_start;
    long long l_len;
    int       l_pid;
};
#endif

int fcntl(int fd, int cmd, ...)
{
    __builtin_va_list ap;
    uint32_t          arg;
    uintptr_t         puntatore;

    /* Il terzo argomento c'e' solo per F_DUPFD e F_SETFD/F_SETFL. Leggerlo
     * sempre e' innocuo — cdecl mette tutto sullo stack e il kernel lo
     * ignora dove non serve — ed evita tre rami che direbbero la stessa
     * cosa. */
    __builtin_va_start(ap, cmd);
    puntatore = __builtin_va_arg(ap, uintptr_t);
    __builtin_va_end(ap);
    arg = (uint32_t)puntatore;

    if (cmd >= 5 && cmd <= 7) {
        struct flock_exos *l = (struct flock_exos *)puntatore;
        KFlock        k;
        int           r;

        k.tipo = l->l_type; k.pid = 0; k.inizio = l->l_start; k.lung = l->l_len;
        r = luc_chiedi(fd, cmd, l->l_whence, &k);
        if (r == 0 && cmd == 5 /* F_GETLK */) {
            l->l_type = (short)k.tipo;
            if (k.tipo != 2) {
                l->l_whence = 0; l->l_start = (long)k.inizio;
                l->l_len = (long)k.lung; l->l_pid = k.pid;
            }
        }
        return r;
    }

    if (E_PRESA(fd)) return presa_fcntl(fd, cmd, arg);
    /* (kernel 0.394) a group's owner is negative: asked as glibc asks it */
    if (cmd == 9 /* F_GETOWN */) {
        int32_t o[2], r = _syscall3(SYS_FCNTL, (uint32_t)fd, 16 /* F_GETOWN_EX */, (uintptr_t)o);
        if (r == -EINVAL) return (int)err_posix(_syscall3(SYS_FCNTL, (uint32_t)fd, 9, 0));
        if (r < 0) { errno = -r; return -1; }
        return o[0] == 2 ? -o[1] : o[1];
    }
#ifndef EXOS_LIBC_SO
    /* Una zona di shm_open: F_DUPFD e' dup, il resto (close-on-exec, flag)
     * non ha niente da cambiare — EX-OS non ha exec che erediti descrittori
     * di memoria condivisa — e si risponde che va bene. */
    /* ! F_DUPFD_CLOEXEC IS A COPY TOO (23/11/2026, voce 113). Only F_DUPFD
     * was one here, and every other command got 0 "fine": Gecko clones a
     * handle with fcntl(fd, F_DUPFD_CLOEXEC, 0) and took that 0 as the copy.
     * fstat of stdin said the wrong size and Firefox closed itself ("Shared
     * memory PlatformHandle is not safe to map"), and closing the "copy"
     * closed stdin. Measured on the test PC with tools/prove/shmfili.c. */
    if (E_SHMFD(fd)) {
        if (cmd == 0 /* F_DUPFD */ || cmd == 1030 /* F_DUPFD_CLOEXEC */) return dup(fd);
        if (!g_shm_dup || SHMFD_ZONA(fd) == 0) { errno = EBADF; return -1; }
        /* a named zone is no memfd: it cannot be sealed, as on Linux */
        if (cmd == 1033 /* F_ADD_SEALS */ || cmd == 1034 /* F_GET_SEALS */) { errno = EINVAL; return -1; }
        return (cmd == 3 /* F_GETFL */) ? 2 /* O_RDWR */ : 0;
    }
#endif
#ifdef EXOS_DIRFD
    if (cmd == 0 /* F_DUPFD */ || cmd == 1030 /* F_DUPFD_CLOEXEC */) {
        int n = (int)err_posix(_syscall3(SYS_FCNTL, (uint32_t)fd, (uint32_t)cmd, arg));
        dirfd_copia_su(fd, n);
        return n;
    }
#endif
    return (int)err_posix(_syscall3(SYS_FCNTL, (uint32_t)fd, (uint32_t)cmd, arg));
}

#ifndef __x86_64__
int fcntl64(int fd, int cmd, ...)
{
    __builtin_va_list ap;
    uintptr_t         arg;

    __builtin_va_start(ap, cmd);
    arg = __builtin_va_arg(ap, uintptr_t);
    __builtin_va_end(ap);

    if (cmd >= 5 && cmd <= 7) {
        struct flock64_exos *l = (struct flock64_exos *)arg;
        KFlock               k;
        int                  r;

        k.tipo = l->l_type; k.pid = 0; k.inizio = l->l_start; k.lung = l->l_len;
        r = luc_chiedi(fd, cmd, l->l_whence, &k);
        if (r == 0 && cmd == 5 /* F_GETLK */) {
            l->l_type = (short)k.tipo;
            if (k.tipo != 2) {
                l->l_whence = 0; l->l_start = k.inizio;
                l->l_len = k.lung; l->l_pid = k.pid;
            }
        }
        return r;
    }
    return fcntl(fd, cmd, arg);
}
#else
int fcntl64(int fd, int cmd, ...)
{
    __builtin_va_list ap;
    uintptr_t         arg;

    __builtin_va_start(ap, cmd);
    arg = __builtin_va_arg(ap, uintptr_t);
    __builtin_va_end(ap);
    return fcntl(fd, cmd, arg);
}
#endif

ssize_t read(int fd, void *buf, size_t n)
{
    void   *pf;
    int32_t r;

    if (E_PRESA(fd)) return recv(fd, buf, n, 0);
    pf = punto_entra();                 /* a cancellation point (0.349) */
    r  = punto_eintr(_syscall3(pn(SYS_READ), (uint32_t)fd, (uintptr_t)buf, n));
    punto_esci(pf);
    return err_posix(r);
}

ssize_t write(int fd, const void *buf, size_t n)
{
    void   *pf;
    int32_t r;

    if (E_PRESA(fd)) return send(fd, buf, n, 0);
    pf = punto_entra();
    r  = punto_eintr(_syscall3(pn(SYS_WRITE), (uint32_t)fd, (uintptr_t)buf, n));
    punto_esci(pf);
    return err_posix(r);
}

/* Il programma a cui appartiene `pid` (0 = chi chiama): il pid del capogruppo.
 * Vedi SYS_PROC_GRUPPO in kernel/include/syscall.h. */
int proc_gruppo(int pid)
{
    return (int)err_posix(_syscall1(SYS_PROC_GRUPPO, (uint32_t)pid));
}

#define SYS_BIGLIETTO   325             /* kernel/include/biglietto.h */
int biglietto_stato(unsigned int id)
{
    return (int)_syscall2(SYS_BIGLIETTO, 2 /* STATO */, (uint32_t)id);
}

/* ! getpid() E' IL PROCESSO, filo_id() IL FILO (1 ottobre 2026, Exilla).
 * Per il kernel ogni filo e' un processo del gruppo del capogruppo, e
 * SYS_GETPID risponde quello del filo. POSIX invece vuole lo STESSO getpid()
 * in tutti i fili: Gecko ricorda il processo che ha creato un canale e lo
 * confronta dal filo che lo usa, e con due numeri diversi si fermava
 * (MOZ_RELEASE_ASSERT in Endpoint::Bind). getpid() ora e' il capogruppo, e si
 * ricorda: non cambia per tutta la vita del processo. Quello che dentro la
 * libc vuole davvero il filo (il tid dei pthread, il padrone di un mutex, lo
 * scaffale IPC) chiama filo_id(). */
static int filo_id(void)
{
    return _syscall1(SYS_GETPID, 0);
}

static int g_mio_pid = 0;

int getpid(void)
{
    if (g_mio_pid == 0) {
        int io = filo_id();
        int capo = _syscall1(SYS_PROC_GRUPPO, (uint32_t)io);

        g_mio_pid = capo > 0 ? capo : io;
    }
    return g_mio_pid;
}

/* =============================================================================
 * ioctl — comandi al terminale. Vedi i TTY_IOCTL_* in lib/include/libc.h.
 *
 * 'arg' è un puntatore per TTY_IOCTL_GETSIZE e un VALORE per gli altri:
 * è la convenzione dell'ioctl di Unix, dove il terzo argomento è
 * genericamente una parola e ogni comando decide come leggerla.
 * ============================================================================= */
int ioctl(int fd, unsigned long req, ...)
{
    __builtin_va_list ap;
    void *arg;
    unsigned int request = (unsigned int)req;   /* the kernel's numbers are 32-bit */

    __builtin_va_start(ap, req);
    arg = __builtin_va_arg(ap, void *);
    __builtin_va_end(ap);
    if (E_PRESA(fd)) return presa_ioctl(fd, request, arg);
    /* ! -1 AND errno, AS POSIX SAYS (25 October 2026). Until termios this gave
     * the kernel's -ENOTTY as it was, and errno stayed whatever it was: every
     * caller only looked at «< 0», but tcgetattr must say ENOTTY. */
    return err_posix(_syscall3(SYS_IOCTL, (uint32_t)fd, request, (uintptr_t)arg));
}

int tty_getsize(TtyWinSize *ws)
{
    return ioctl(1, TTY_IOCTL_GETSIZE, ws);
}

int tty_raw(int on)
{
    return ioctl(1, on ? TTY_IOCTL_SETRAW : TTY_IOCTL_SETCOOKED, (void *)0);
}

int tty_clear(void)
{
    return ioctl(1, TTY_IOCTL_CLEAR, (void *)0);
}

int chdir(const char *path)
{
    return err_posix(_syscall1(SYS_CHDIR, (uintptr_t)path));
}

char *getcwd(char *buf, size_t size)
{
    int r = _syscall2(SYS_GETCWD, (uintptr_t)buf, size);
    if (r < 0) { errno = -r; return NULL; }     /* unset until 0.400: a stale errno said why */
    return buf;
}

/* =============================================================================
 * realpath — il percorso in forma canonica
 *
 * Rende assoluto (contro la directory corrente), toglie i "." e i ".." e
 * i doppioni di '/', e verifica che il file ESISTA — che e' cio' che
 * distingue realpath da una normalizzazione di stringhe qualunque.
 *
 * ! NON SEGUE NESSUN COLLEGAMENTO SIMBOLICO, e non e' una
 * semplificazione: EX-OS non ne ha (vedi <sys/stat.h>), quindi non c'e'
 * niente da seguire. Su un Unix questa e' la parte difficile della
 * funzione; qui non esiste il problema.
 *
 * ! IL ".." SI RISOLVE SULLA STRINGA, non sul filesystem. Senza
 * collegamenti le due cose coincidono sempre; il giorno che ci fossero,
 * questa riga diventerebbe sbagliata.
 *
 * PERCHE' SERVIVA. `lrealpath` di libiberty prova quattro strade e, se il
 * sistema non ne offre nessuna, **cade in fondo alla funzione senza
 * ritornare niente** — non e' un errore che si vede, e' un valore di
 * ritorno che vale quel che resta in EAX. `ld` la usa per confrontare il
 * file di uscita con quelli di ingresso, e con due valori casuali uguali
 * rifiutava di collegare:
 *
 *     ld: input file '/prova.o' is the same as output file
 *
 * Con `resolved` a NULL il risultato e' allocato con malloc, come
 * consente POSIX 2008: chi lo riceve lo libera.
 * ============================================================================= */
char *realpath(const char *path, char *resolved)
{
    char        assoluto[PERCORSO_MAX];
    char        uscita[PERCORSO_MAX];
    struct stat st;
    size_t      n = 0;
    const char *p;
    int         salti = 0;

    if (path == NULL || path[0] == '\0') { errno = EINVAL; return NULL; }

    /* 1. Rendilo assoluto. */
    if (path[0] == '/') {
        if (strlen(path) >= sizeof(assoluto)) { errno = ENAMETOOLONG; return NULL; }
        strcpy(assoluto, path);
    } else {
        size_t l;
        if (getcwd(assoluto, sizeof(assoluto)) == NULL) return NULL;
        l = strlen(assoluto);
        if (l == 0 || assoluto[l - 1] != '/') {
            if (l + 1 >= sizeof(assoluto)) { errno = ENAMETOOLONG; return NULL; }
            assoluto[l++] = '/';
            assoluto[l] = '\0';
        }
        if (l + strlen(path) >= sizeof(assoluto)) { errno = ENAMETOOLONG; return NULL; }
        strcpy(assoluto + l, path);
    }

    /* 2. Componente per componente. `n` e' la lunghezza di cio' che si e'
     * gia' accettato, e resta SEMPRE senza '/' finale tranne che per la
     * radice — cosi' il ".." non deve distinguere i due casi.
     * (0.382) A component that is a symbolic link is replaced by its target
     * and the walk goes on through it: absolute from the root, relative from
     * the link's folder. Up to 40, then ELOOP, as Linux. */
    uscita[0] = '/';
    uscita[1] = '\0';
    n = 1;

    p = assoluto;
    while (*p) {
        const char *fine;
        size_t      len;

        while (*p == '/') p++;
        if (*p == '\0') break;

        fine = p;
        while (*fine && *fine != '/') fine++;
        len = (size_t)(fine - p);

        if (len == 1 && p[0] == '.') {
            /* "." non aggiunge niente */
        } else if (len == 2 && p[0] == '.' && p[1] == '.') {
            /* Torna indietro di un componente. Sulla radice il ".." e' la
             * radice stessa: e' cosi' su ogni sistema, e non e' un errore. */
            while (n > 1 && uscita[n - 1] != '/') n--;
            if (n > 1) n--;             /* togli anche lo '/' */
            uscita[n ? n : 1] = '\0';
            if (n == 0) { uscita[0] = '/'; uscita[1] = '\0'; n = 1; }
        } else {
            if (n > 1) {
                if (n + 1 >= sizeof(uscita)) { errno = ENAMETOOLONG; return NULL; }
                uscita[n++] = '/';
            }
            if (n + len >= sizeof(uscita)) { errno = ENAMETOOLONG; return NULL; }
            memcpy(uscita + n, p, len);
            n += len;
            uscita[n] = '\0';
            {
                char    t[PERCORSO_MAX], nuovo[PERCORSO_MAX];
                ssize_t l = readlink(uscita, t, sizeof(t) - 1);
                size_t  k;

                if (l > 0) {
                    if (++salti > 40) { errno = ELOOP; return NULL; }
                    t[l] = '\0';
                    if ((size_t)l + strlen(fine) >= sizeof(nuovo)) { errno = ENAMETOOLONG; return NULL; }
                    memcpy(nuovo, t, (size_t)l);
                    strcpy(nuovo + l, fine);
                    if (t[0] == '/') { n = 1; uscita[1] = '\0'; }
                    else {                       /* back to the link's folder */
                        while (n > 1 && uscita[n - 1] != '/') n--;
                        if (n > 1) n--;
                        uscita[n] = '\0';
                    }
                    for (k = 0; nuovo[k]; k++) assoluto[k] = nuovo[k];
                    assoluto[k] = '\0';
                    p = assoluto;
                    continue;
                }
            }
        }

        p = fine;
    }

    /* 3. Deve esistere: e' la differenza fra realpath e una pulizia di
     * stringa. Chi vuole il nome di un file da CREARE canonicalizza la
     * directory che lo conterra', non il file. */
    if (stat(uscita, &st) != 0) { errno = ENOENT; return NULL; }

    if (resolved == NULL) {
        char *copia = (char *)malloc(n + 1);
        if (copia == NULL) { errno = ENOMEM; return NULL; }
        memcpy(copia, uscita, n + 1);
        return copia;
    }

    memcpy(resolved, uscita, n + 1);
    return resolved;
}

int listdir_from(const char *path, DirEntry *buf, int max, int start)
{
    return _syscall4(SYS_READDIR, (uintptr_t)path, (uintptr_t)buf,
                     (uint32_t)max, (uint32_t)start);
}

int listdir(const char *path, DirEntry *buf, int max)
{
    return listdir_from(path, buf, max, 0);
}

/* =============================================================================
 * PROCESSI: spawn, redirezioni, attesa
 *
 * Non c'e' fork(), e non e' una mancanza da colmare: fork duplica uno
 * spazio di indirizzamento per poi buttarlo via alla exec successiva, e su
 * un sistema senza copy-on-write sarebbe la cosa piu' costosa che si possa
 * fare. Un driver di compilatore non fa altro che "lancia questo e
 * aspettalo", ed e' esattamente cio' che spawn fa in un colpo solo.
 *
 * La redirezione e' per PERCORSO, non per descrittore gia' aperto: il
 * figlio apre il proprio file. Vedi kernel/include/syscall.h per il
 * perche' — in due parole, due processi sullo stesso handle VFS vorrebbero
 * un conteggio di riferimenti che non c'e'.
 * ============================================================================= */
int spawn(const char *path, char *const argv[])
{
    return spawn_ex(path, argv, environ, NULL, 0);
}

/* =============================================================================
 * pipe — le tre regole stanno in lib/include/libc.h, qui c'e' la chiamata.
 *
 * ! IL KERNEL SCRIVE I DUE NUMERI NELL'ARRAY, non li ritorna: il valore
 * di ritorno e' solo riuscito/fallito. Chi si aspetta il descrittore come
 * da open() legge zero e crede di aver ricevuto stdin.
 * ============================================================================= */
int pipe(int fd[2])
{
    int32_t r;

    if (fd == NULL) { errno = EFAULT; return -1; }

    r = _syscall1(SYS_PIPE, (uintptr_t)fd);
    if (r < 0) { errno = -r; return -1; }
    return 0;
}

/* =============================================================================
 * LA RICERCA NEL PATH — perche' sta qui e non nella shell
 *
 * ! UN NOME SENZA BARRE SI CERCA NEL PATH, come fa execvp() su Unix. Fino
 * ad agosto 2026 non succedeva: spawn("as", ...) chiedeva al kernel il
 * file "/as", che non esiste, e l'errore diceva proprio quello — un
 * percorso che nessuno aveva scritto.
 *
 * L'ha fatto entrare fbc, il compilatore FreeBASIC, che lancia
 * l'assemblatore chiamandolo "as" e basta; ma la regola vale per ogni
 * programma di terzi portato qui — il driver di GCC fa lo stesso, e
 * anche `make`. La shell la sua ricerca ce l'aveva gia', per conto suo:
 * il punto e' che un PROGRAMMA non ha una shell dietro, e non deve
 * doversene scrivere una.
 *
 * ! SOLO SE NON C'E' NEMMENO UNA BARRA. "./prog" e "/bin/prog" restano
 * percorsi e si usano come sono: e' la regola di execvp, ed evita che un
 * "bin/prog" relativo venga cercato in giro per il sistema.
 * ============================================================================= */
static int spawn_cerca_path(const char *nome, char *dst, size_t dim)
{
    const char *p = getenv("PATH");
    size_t      i;

    if (p == NULL || *p == '\0') p = "/bin";

    while (*p) {
        i = 0;
        while (*p && *p != ':' && i + 1 < dim) dst[i++] = *p++;
        while (*p && *p != ':') p++;            /* voce troppo lunga: si scarta */
        if (*p == ':') p++;
        if (i == 0) continue;

        if (dst[i - 1] != '/' && i + 1 < dim) dst[i++] = '/';
        {
            size_t j = 0;
            while (nome[j] && i + 1 < dim) dst[i++] = nome[j++];
        }
        dst[i] = '\0';

        /* X_OK: il file dev'esserci ed essere eseguibile. Su EX-OS i
         * permessi sono una finzione (vedi <sys/stat.h>), quindi in
         * pratica risponde «c'e' ed e' un file»: e' comunque il controllo
         * giusto da scrivere, e diventera' vero da solo il giorno che i
         * permessi ci saranno. */
        if (access(dst, X_OK) == 0) return 0;
    }

    return -1;
}

/* Il corpo unico: `console` < 0 = quella del padre, `uid` == NULL = l'identita'
 * del padre. Le tre forme pubbliche qui sotto sono tre modi di chiamarlo. */
static int spawn_completo(const char *path, char *const argv[],
                          char *const envp[], const SpawnRedir *redir,
                          int n_redir, int console,
                          const unsigned int *uid, const unsigned int *gid)
{
    SpawnExtra ex;
    char       trovato[PERCORSO_MAX];
    int        argc = 0, i;

    if (path == NULL) { errno = EINVAL; return -1; }

    if (strchr(path, '/') == NULL) {
        if (spawn_cerca_path(path, trovato, sizeof trovato) != 0) {
            errno = ENOENT;
            return -1;
        }
        path = trovato;
    }

    if (argv != NULL) while (argv[argc] != NULL) argc++;

    /* ! IL BLOCCO SI AZZERA PRIMA DI RIEMPIRLO. Da quando ha un campo
     * `flag`, lasciarlo come capita sullo stack vuol dire chiedere per caso
     * una console che non si voleva — e il kernel guarda quel flag. */
    memset(&ex, 0, sizeof(ex));
    ex.magia    = SPAWN_EXTRA_MAGIA;
    ex.envp     = (char **)envp;
    ex.n_azioni = 0;

    if (n_redir < 0) n_redir = 0;
    if (n_redir > SPAWN_MAX_AZIONI) n_redir = SPAWN_MAX_AZIONI;

    for (i = 0; i < n_redir; i++) {
        size_t j;

        ex.azioni[i].fd       = (unsigned)redir[i].fd;
        ex.azioni[i].flags    = (unsigned)redir[i].flags;
        ex.azioni[i].fd_padre = redir[i].fd_padre;

        /* `percorso` NULL vuol dire «passa il mio descrittore», ed e' il
         * modo in cui si costruisce una pipe fra due processi. Vedi il
         * commento su SpawnRedir in lib/include/libc.h. */
        if (redir[i].percorso == NULL) {
            ex.azioni[i].tipo        = SPAWN_AZ_FD;
            ex.azioni[i].percorso[0] = '\0';
        } else {
            ex.azioni[i].tipo = SPAWN_AZ_FILE;
            for (j = 0; j + 1 < SPAWN_RED_PATH_MAX && redir[i].percorso[j]; j++)
                ex.azioni[i].percorso[j] = redir[i].percorso[j];
            ex.azioni[i].percorso[j] = '\0';
        }
        ex.n_azioni++;
    }

    /* ! IL FLAG SI ACCENDE SOLO SE UNA CONSOLE E' STATA CHIESTA DAVVERO.
     * Un console < 0 vuol dire «quella del padre», che e' il comportamento
     * di sempre e quello che vuole chiunque non ci stia pensando. */
    if (console >= 0) {
        ex.flag    |= SPAWN_F_CONSOLE;
        ex.console  = (unsigned int)console;
    }

    /* Stessa regola della console: il flag si accende solo se l'identita' e'
     * stata chiesta davvero. Un uid 0 lasciato in una struttura azzerata
     * vorrebbe dire «figlio di root», cioe' il contrario di cio' che serve. */
    if (uid != NULL) {
        ex.flag |= SPAWN_F_UTENTE;
        ex.uid   = *uid;
        ex.gid   = (gid != NULL) ? *gid : *uid;
    }

    return err_posix(_syscall4(SYS_SPAWN, (uintptr_t)path, (uint32_t)argc,
                             (uintptr_t)argv, (uintptr_t)&ex));
}

int spawn_su_console(const char *path, char *const argv[], char *const envp[],
                     const SpawnRedir *redir, int n_redir, int console)
{
    return spawn_completo(path, argv, envp, redir, n_redir, console, NULL, NULL);
}

int spawn_ex(const char *path, char *const argv[], char *const envp[],
             const SpawnRedir *redir, int n_redir)
{
    return spawn_completo(path, argv, envp, redir, n_redir, -1, NULL, NULL);
}

/* =============================================================================
 * spawn_utente — un figlio che e' qualcun altro
 *
 * ! LA PUO' CHIAMARE SOLO root, e chi non lo e' prende EPERM senza che parta
 * niente. Il perche' sta in lib/include/spawn_abi.h: e' la stessa regola di
 * setuid(), spostata dal processo che chiama al processo che nasce.
 * ============================================================================= */
int spawn_utente(const char *path, char *const argv[], char *const envp[],
                 unsigned int uid, unsigned int gid)
{
    return spawn_completo(path, argv, envp, NULL, 0, -1, &uid, &gid);
}

/* ! THE STATUS AS UNIX ENCODES IT (D44, 9 December 2026): exit code << 8,
 * or the signal number - what WIFSIGNALED and friends read. Until now the
 * kernel wrote the bare code (or 128 + signal) and the macros said "nobody
 * ever dies of a signal": Java said exitValue 0 for a SIGSEGV'd child, make
 * and Python could not tell a crash. SYS_ATTENDI_UNIX gives the new form; an
 * older kernel (ENOSYS) gives the old one, turned here into an exit. */
static int g_attendi_unix;      /* 0 = not known yet, 1 = the kernel has it, -1 = no */

/* the OLD symbol, for code compiled before (libc.h sends new code to
 * __exos_waitpid_u): the old status, the bare code */
int waitpid(int pid, int *stato, int opzioni)
{
    void   *pf = punto_entra();
    int32_t r  = punto_eintr(_syscall3(pn(SYS_WAITPID), (uint32_t)pid,
                                       (uintptr_t)stato, (uint32_t)opzioni));

    punto_esci(pf);
    return err_posix(r);
}

int __exos_waitpid_u(int pid, int *stato, int opzioni)
{
    void   *pf = punto_entra();         /* a cancellation point (0.349) */
    int32_t r  = -ENOSYS;

    if (g_attendi_unix >= 0) {
        r = punto_eintr(_syscall3(pn(SYS_ATTENDI_UNIX), (uint32_t)pid,
                                  (uintptr_t)stato, (uint32_t)opzioni));
        if (r == -ENOSYS) g_attendi_unix = -1; else g_attendi_unix = 1;
    }
    if (g_attendi_unix < 0) {
        r = punto_eintr(_syscall3(pn(SYS_WAITPID), (uint32_t)pid,
                                  (uintptr_t)stato, (uint32_t)opzioni));
        if (r > 0 && stato) *stato = (*stato & 0xFF) << 8;
    }
    punto_esci(pf);
    return err_posix(r);
}

/* =============================================================================
 * I FILI
 * ============================================================================= */
static void errno_posto_lascia(void);   /* piu' avanti, accanto a __errno_dove */

int thread_crea(void (*fn)(void *), void *arg)
{
    return err_posix(_syscall2(SYS_THREAD_CREA, (uintptr_t)fn, (uintptr_t)arg));
}

#ifndef EXOS_LIBC_SO
void dl_tls_lascia(void);       /* lib/libc_dl.c: the thread's dlopen'ed TLS blocks */
#endif

void thread_esci(int codice)
{
    errno_posto_lascia();
#ifndef EXOS_LIBC_SO
    dl_tls_lascia();
#endif
    _syscall1(SYS_THREAD_ESCI, (uint32_t)codice);
    for (;;) { }                /* non ci si arriva */
}

int thread_attendi(int tid, int *codice)
{
    return err_posix(_syscall2(SYS_THREAD_ATTENDI, (uint32_t)tid,
                               (uintptr_t)codice));
}

/* -----------------------------------------------------------------------------
 * LA CANCELLAZIONE ORDINATA — si chiede, e la risposta la da' il filo
 *
 * ! NON C'E' NIENTE DA FARE QUI DENTRO, ed e' il punto: sono due chiamate di
 * sistema secche. Il messaggio sta nel PCB perche' e' la' che lo puo' mettere
 * chi chiede senza sapere niente di dove sia arrivato il filo, e perche' il
 * kernel e' l'unico che possa scrollare chi dorme. Il perche' delle due parole
 * sta in kernel/include/sched.h.
 *
 * ! E NON ESISTE UN «FERMATI ADESSO», apposta: un filo interrotto dove capita
 * lascia i lucchetti presi e le strutture a meta', e dentro un processo solo
 * quelle sono le strutture di tutti. Chi vuole davvero uccidere un filo puo'
 * ancora farlo con kill — il tid e' un pid — e si prende quel che ne viene.
 * --------------------------------------------------------------------------- */
int thread_ferma(int tid)
{
    return err_posix(_syscall1(SYS_THREAD_FERMA, (uint32_t)tid));
}

int thread_devo_fermarmi(void)
{
    return (int)_syscall1(SYS_THREAD_FERMARSI, 0);
}

/* -----------------------------------------------------------------------------
 * IL LUCCHETTO
 *
 * ! `xchg` E' ATOMICO SENZA `lock`, ed e' l'unica istruzione x86 che lo sia
 * per costruzione: scambiando con la memoria il processore alza il segnale di
 * blocco da solo. Su una macchina a un processore basterebbe anche meno, ma
 * scriverlo giusto ora costa una riga e il giorno che i processori saranno due
 * non ci sara' niente da rileggere.
 *
 * ! E CHI ASPETTA CEDE LA CPU, non gira a vuoto. Con un processore solo, un
 * ciclo che gira senza cedere aspetta chi ha il lucchetto senza mai lasciarlo
 * lavorare: si sbloccherebbe solo allo scadere del quanto. `sched_yield()`
 * trasforma un'attesa di dieci millisecondi in una di pochi microsecondi.
 * --------------------------------------------------------------------------- */
int sched_yield(void);         /* piu' avanti in questo file */

static int mutex_xchg(volatile int *dove, int valore)
{
    __asm__ __volatile__("xchgl %0, %1"
                         : "+r"(valore), "+m"(*dove)
                         :
                         : "memory");
    return valore;
}

/* ! `cmpxchg` VUOLE IL PREFISSO `lock`, a differenza di `xchg` che lo ha per
 * costruzione. Su una macchina a un processore non cambierebbe niente;
 * scriverlo giusto adesso costa un prefisso. */
static int mutex_cmpxchg(volatile int *dove, int atteso, int nuovo)
{
    __asm__ __volatile__("lock cmpxchgl %2, %1"
                         : "+a"(atteso), "+m"(*dove)
                         : "r"(nuovo)
                         : "memory");
    return atteso;
}

int attesa_dormi(volatile int *dove, int atteso, unsigned int ms)
{
    return err_posix(_syscall3(SYS_ATTESA_DORMI, (uintptr_t)dove,
                               (uint32_t)atteso, ms));
}

int attesa_sveglia(volatile int *dove, int quanti)
{
    return err_posix(_syscall2(SYS_ATTESA_SVEGLIA, (uintptr_t)dove,
                               (uint32_t)quanti));
}

/* ! THE LOCKS DO NOT TOUCH errno (8 November 2026). attesa_dormi answers
 * EAGAIN when the word changed before the sleep, and through err_posix that
 * went into errno: pthread_mutex_lock, pthread_cond_wait and sem_wait
 * changed the caller's errno while succeeding. With one processor it almost
 * never happened; with two threads really at once (kernel 0.321) it is the
 * rule - tools/prova_moltifili.sh found 377 errno of 382 changed. glibc does
 * not touch it, and programs count on it: they keep errno after a failed
 * call and print it under a lock. The public attesa_dormi/attesa_sveglia
 * keep setting errno as before; the libc's own waits use these. */
static void futex_dormi(volatile int *dove, int atteso, unsigned int ms)
{
    (void)_syscall3(SYS_ATTESA_DORMI, (uintptr_t)dove, (uint32_t)atteso, ms);
}

static void futex_sveglia(volatile int *dove, int quanti)
{
    (void)_syscall2(SYS_ATTESA_SVEGLIA, (uintptr_t)dove, (uint32_t)quanti);
}

int mutex_prova(volatile int *m)
{
    return mutex_cmpxchg(m, 0, 1) == 0;
}

/* -----------------------------------------------------------------------------
 * IL LUCCHETTO CHE DORME — tre stati, e nessuna chiamata di sistema quando non
 * c'e' contesa
 *
 *   0 = libero
 *   1 = preso, e nessuno sta aspettando
 *   2 = preso, e c'e' ALMENO UNO che dorme
 *
 * ! IL TERZO STATO ESISTE PER CHI LASCIA, non per chi prende: senza, chi
 * lascia dovrebbe chiamare la sveglia ogni volta per il dubbio che qualcuno
 * dorma — cioe' una chiamata di sistema a ogni sblocco, anche quando il
 * lucchetto non l'ha mai voluto nessuno. Con il 2, chi lasciando si ritrova in
 * mano un 1 sa che non c'e' nessuno e non chiama niente.
 *
 * ! E CHI SI ADDORMENTA METTE 2 PRIMA DI DORMIRE, sempre, anche se era 1: e'
 * la promessa che chi lascia trovera' il 2 e chiamera' la sveglia. Metterlo
 * solo «se serve» e' il modo classico di perdere un risveglio.
 * --------------------------------------------------------------------------- */
void mutex_prendi(volatile int *m)
{
    int v = mutex_cmpxchg(m, 0, 1);

    if (v == 0) return;                 /* libero: preso senza chiedere niente */

    if (v != 2) v = mutex_xchg(m, 2);
    while (v != 0) {
        futex_dormi(m, 2, 0);
        v = mutex_xchg(m, 2);
    }
}

void mutex_lascia(volatile int *m)
{
    if (mutex_xchg(m, 0) == 2) futex_sveglia(m, 1);
}

/* ! IL PREFISSO `lock` SERVE ANCHE PER UN INCREMENTO, e non solo il giorno che
 * i processori saranno due: leggi-modifica-scrivi e' fatto di tre passi, e due
 * fili che segnalano insieme, interrotti in mezzo, conterebbero un segnale
 * solo. Un segnale perso e' un filo che non si sveglia piu'. */
static void atomico_piu_uno(volatile int *dove)
{
    __asm__ __volatile__("lock incl %0" : "+m"(*dove) : : "memory");
}

/* -----------------------------------------------------------------------------
 * LE VARIABILI DI CONDIZIONE — «lascia il lucchetto, dormi, riprendilo»
 *
 * La condizione E' un contatore di segnali, e non ha altro stato: si dorme su
 * quel contatore, e segnalare vuol dire cambiarlo.
 *
 * ! IL CONTATORE SI LEGGE PRIMA DI LASCIARE IL LUCCHETTO, ed e' l'unica riga
 * che conta davvero. Fra il «lascia» e il «dormi» c'e' una finestra in cui chi
 * segnala puo' passare: senza il valore atteso, quel segnale arriverebbe prima
 * che ci sia qualcuno da svegliare e il filo dormirebbe per sempre. Avendolo
 * letto prima, se qualcuno segnala li' in mezzo il contatore non e' piu' quello
 * e attesa_dormi non dorme affatto — torna subito, e la condizione si
 * ricontrolla. La finestra non si chiude: si rende innocua.
 *
 * ! PERCIO' SI ASPETTA DENTRO UN `while`, MAI DENTRO UN `if`. Il risveglio
 * dice «guarda di nuovo», non «adesso c'e'»: puo' tornare per un segnale, per
 * la scadenza, o perche' il contatore era gia' cambiato. Chi controlla una
 * volta sola prima o poi prosegue senza che la condizione sia vera.
 *
 * ! E IL LUCCHETTO TORNA IN MANO A CHI ESCE, sempre, anche quando non si e'
 * dormito: chi chiama continua a leggere lo stato protetto come se non fosse
 * successo niente, che e' tutto il senso di questa funzione.
 *
 * ! LA SCADENZA NON SI DISTINGUE DAL RISVEGLIO, perche' il kernel non lo dice
 * (sys_attesa_dormi rende 0 in tutti e due i casi). Non e' un problema per chi
 * usa il `while`: e' una rete, non un esito. Distinguerla vorrebbe una riga
 * dentro sys_attesa_dormi che confronti g_ticks con block_until.
 * --------------------------------------------------------------------------- */
void condizione_aspetta_ms(volatile int *c, volatile int *m, unsigned int ms)
{
    int visto = *c;             /* PRIMA di lasciare: e' tutta qui la corsa */

    mutex_lascia(m);
    futex_dormi(c, visto, ms);
    mutex_prendi(m);
}

void condizione_aspetta(volatile int *c, volatile int *m)
{
    condizione_aspetta_ms(c, m, 0);
}

void condizione_segnala(volatile int *c)
{
    atomico_piu_uno(c);
    futex_sveglia(c, 1);
}

void condizione_segnala_tutti(volatile int *c)
{
    atomico_piu_uno(c);
    futex_sveglia(c, 0);
}

/* -----------------------------------------------------------------------------
 * I SEMAFORI — un contatore, piu' l'attesa
 *
 * Prendere = se e' maggiore di zero, decrementalo; se e' zero, dormici sopra.
 * Lasciare = incrementalo e sveglia uno.
 *
 * ! IL VALORE ATTESO E' ZERO, e chiude la stessa finestra di sempre: fra il
 * momento in cui si vede il contatore a zero e quello in cui ci si addormenta,
 * chi lascia puo' averlo portato a uno. Il kernel lo rilegge a interruzioni
 * spente, vede che non e' piu' zero e non fa dormire nessuno; il giro dopo il
 * cmpxchg riesce.
 *
 * ! SI RIPROVA IN CERCHIO E NON UNA VOLTA SOLA, perche' fra il risveglio e il
 * cmpxchg un altro filo puo' essersi preso il posto: svegliarsi non e' avere.
 *
 * ! CHI LASCIA CHIAMA LA SVEGLIA SEMPRE, anche quando non dorme nessuno — cioe'
 * una chiamata di sistema per ogni `lascia`. Il lucchetto quella spesa la evita
 * col terzo stato, ma li' il numero E' lo stato del lucchetto e ci sta dentro
 * anche il «c'e' chi dorme»; qui il contatore e' un conto di posti e non ha
 * dove metterlo. La via, il giorno che qualcuno la misuri, e' un secondo campo
 * «dormienti» incrementato con `lock` prima di addormentarsi e guardato da chi
 * lascia dopo aver incrementato: due `lock` che si fanno da barriera a vicenda,
 * cosi' almeno uno dei due vede l'altro. E' una struttura al posto di un
 * intero, cioe' un tipo nuovo nell'ABI: non si fa prima di avere il numero.
 * --------------------------------------------------------------------------- */
int semaforo_prova(volatile int *s)
{
    int v = *s;

    while (v > 0) {
        if (mutex_cmpxchg(s, v, v - 1) == v) return 1;
        v = *s;                 /* qualcuno ci e' arrivato prima: rileggi */
    }
    return 0;
}

void semaforo_prendi(volatile int *s)
{
    for (;;) {
        if (semaforo_prova(s)) return;
        futex_dormi(s, 0, 0);
    }
}

int semaforo_prendi_ms(volatile int *s, unsigned int ms)
{
    unsigned int fine = uptime_ms() + ms;

    for (;;) {
        unsigned int ora;

        if (semaforo_prova(s)) return 0;

        /* ! LA DIFFERENZA SI GUARDA COL SEGNO, non i due numeri fra loro:
         * uptime_ms() gira dopo quarantanove giorni, e `ora > fine` di la'
         * direbbe il contrario di quel che e'. */
        ora = uptime_ms();
        if ((int)(ora - fine) >= 0) { errno = ETIMEDOUT; return -1; }
        futex_dormi(s, 0, fine - ora);
    }
}

void semaforo_lascia(volatile int *s)
{
    atomico_piu_uno(s);
    futex_sveglia(s, 1);
}

/* =============================================================================
 * I THREAD POSIX (@PTHREAD, 28 settembre 2026 — tappa 1 di Exilla)
 *
 * L'interfaccia di lib/include/pthread.h sopra i fili di qui sopra: il perche'
 * di ogni scelta sta la'. Qui l'aritmetica.
 *
 * ! LE STRUTTURE SONO RIPETUTE, come tutto in questo file: libc.c non include
 * il proprio header (vedi in cima). DEVONO COINCIDERE con pthread.h e
 * semaphore.h campo per campo — un campo in piu' da una parte sola sposta
 * tutti quelli dopo, e i lucchetti di chi ha compilato con l'header
 * diventerebbero i contatori di chi ha compilato con la libc.
 *
 * ! IL DESCRITTORE DI UN FILO STA IN UNA TABELLA FISSA, trovata dal thread
 * pointer (`%gs:0`) come errno: ogni filo ha il suo TCB, e il suo indirizzo e'
 * una chiave buona. Fissa perche' la dimensione e' quella dei fili possibili
 * (FILI_MAX_PER_PROCESSO, con margine), e perche' pthread_self dev'essere
 * chiamabile anche prima che malloc sia pronta.
 * ============================================================================= */
#define EDEADLK       35
/* ! NOT A CEILING SINCE 28 OCTOBER 2026 (kernel 0.282 has no FILO_MAX):
 * the table is a chain of blocks; the first is static (pthread_self works
 * before malloc), the others come from an anonymous mmap when it fills. */
#define PTHREAD_FILI  128     /* descriptors per block */
#define P_CHIAVI      128
#define P_ITERAZIONI  4

typedef struct {
    int     staccato;
    size_t  pila;
    void   *pila_base;
    size_t  pila_misura;
} pthread_attr_t;
typedef struct { volatile int m; int tipo; volatile int padrone; int conta; } pthread_mutex_t;
typedef struct { int tipo; } pthread_mutexattr_t;
typedef struct { volatile int c; int orologio; } pthread_cond_t;
typedef struct { int orologio; } pthread_condattr_t;
typedef struct {
    pthread_mutex_t m;
    pthread_cond_t  c;
    int lettori, scrittore, scrittori_attesa;
} pthread_rwlock_t;
typedef struct { int nulla; } pthread_rwlockattr_t;
typedef unsigned long pthread_t;
typedef unsigned int  pthread_key_t;
struct sched_param { int sched_priority; };
typedef struct { volatile int s; } sem_t;

void thread_esci(int codice);
int  thread_attendi(int tid, int *codice);
int  thread_crea(void (*fn)(void *), void *arg);
void mutex_prendi(volatile int *m);
int  mutex_prova(volatile int *m);
void mutex_lascia(volatile int *m);
void condizione_aspetta(volatile int *c, volatile int *m);
void condizione_aspetta_ms(volatile int *c, volatile int *m, unsigned int ms);
void condizione_segnala(volatile int *c);
void condizione_segnala_tutti(volatile int *c);
void semaforo_prendi(volatile int *s);
int  semaforo_prendi_ms(volatile int *s, unsigned int ms);
int  semaforo_prova(volatile int *s);
void semaforo_lascia(volatile int *s);
int  getpid(void);
int  raise(int sig);
int  nanosleep(const struct timespec *req, struct timespec *rem);
int sched_yield(void);

/* Come in lib/include/pthread.h: DEVONO COINCIDERE. */
#define PTHREAD_CANCELED            ((void *)-1)
#define PTHREAD_CANCEL_ENABLE       0
#define PTHREAD_CANCEL_DISABLE      1
#define PTHREAD_CANCEL_DEFERRED     0
#define PTHREAD_CANCEL_ASYNCHRONOUS 1

/* Come in lib/include/pthread.h: i due DEVONO COINCIDERE. */
struct exos_pulizia {
    void (*fn)(void *);
    void *arg;
    struct exos_pulizia *prec;
};

typedef struct {
    volatile int usato;
    volatile int tp;            /* il thread pointer del filo: la chiave */
    int          tid;
    void      *(*fn)(void *);
    void        *arg;
    void        *ris;
    volatile int finito;
    volatile int staccato;
    char         nome[16];
    void        *chiavi[P_CHIAVI];
    struct exos_pulizia *pulizie;   /* pthread_cleanup_push, l'ultima in cima */
    int          annulla_no;        /* pthread_setcancelstate: 1 = DISABLE */
    int          annulla_tipo;      /* pthread_setcanceltype (vedi pthread_cancel) */
    int          nel_punto;         /* inside a cancellation point (0.349) */
    unsigned int gen;               /* which use of the place (voce 180 D) */
} Filo;

typedef struct FiliBlocco {
    struct FiliBlocco *volatile succ;
    Filo               f[PTHREAD_FILI];
} FiliBlocco;

static FiliBlocco   g_fili;
static volatile int g_fili_m = 0;                  /* Mutex della tabella */

/* Pages for a table that grows: straight from SYS_MMAP, without errno (the
 * errno table itself uses it) and without malloc. Zeroed by the kernel. */
static void *pagine_tabella(size_t byte)
{
    MmapParams p;
    int32_t    r;

    p.addr   = 0;
    p.length = (uint32_t)byte;
    p.prot   = PROT_READ | PROT_WRITE;
    p.flags  = MAP_PRIVATE | MAP_ANONYMOUS;
    p.fd     = -1;
    p.offset = 0;
    r = _syscall1(SYS_MMAP, (uintptr_t)&p);
    if (r == 0 || (uint32_t)r >= 0xFFFFF001u) return NULL;
    return (void *)(uintptr_t)(uint32_t)r;
}
static volatile int g_chiavi_usate[P_CHIAVI];
static void       (*g_chiavi_distr[P_CHIAVI])(void *);

static unsigned int tp_mio(void)
{
    unsigned int tp;
    TP_LEGGI(tp);
    return tp;
}

static unsigned int g_fili_gen = 0;     /* under g_fili_m; Filo.gen */

static Filo *filo_libero(void)
{
    FiliBlocco *b, *ultimo = NULL;
    int         i;

    mutex_prendi(&g_fili_m);
    if (++g_fili_gen == 0) g_fili_gen = 1;
    for (b = &g_fili; b; ultimo = b, b = b->succ)
        for (i = 0; i < PTHREAD_FILI; i++)
            if (!b->f[i].usato) {
                memset(&b->f[i], 0, sizeof(Filo));
                b->f[i].usato = 1;
                b->f[i].gen   = g_fili_gen;
                mutex_lascia(&g_fili_m);
                return &b->f[i];
            }
    /* all taken: one more block, written before it is linked */
    b = (FiliBlocco *)pagine_tabella(sizeof(FiliBlocco));
    if (b) {
        int k, j;

        for (k = 0; k < P_CHIAVI; k++)      /* keys created before the block */
            if (g_chiavi_usate[k])
                for (j = 0; j < PTHREAD_FILI; j++) b->f[j].chiavi[k] = NULL;
        b->f[0].usato = 1;
        b->f[0].gen   = g_fili_gen;
        ultimo->succ = b;
        mutex_lascia(&g_fili_m);
        return &b->f[0];
    }
    mutex_lascia(&g_fili_m);
    return NULL;
}

static void filo_rilascia(Filo *f)
{
    TcbExos *t = tcb_mio();

    /* the thread itself letting it go (detached): its TCB must not keep a
     * descriptor somebody else gets next. Another thread's TCB is gone. */
    if (t && t->filo == f && (unsigned int)f->tp == tp_mio()) t->filo = 0;
    mutex_prendi(&g_fili_m);
    f->usato = 0;
    f->tp    = 0;
    mutex_lascia(&g_fili_m);
}

/* ! IL FILO PRINCIPALE (e ogni filo nato con thread_crea invece che con
 * pthread_create) NON HA UN DESCRITTORE finche' non lo chiede: se ne fa uno
 * alla prima domanda. Staccato, perche' nessuno lo aspettera' con join. */
pthread_t pthread_self(void)
{
    unsigned int tp = tp_mio();
    TcbExos     *t  = tcb_mio();
    Filo        *f;
    FiliBlocco  *b;
    int          i;

    if (t && t->filo) return (pthread_t)t->filo;      /* voce 180 J */
    if (!t)
    for (b = &g_fili; b; b = b->succ)
        for (i = 0; i < PTHREAD_FILI; i++)
            if (b->f[i].usato && (unsigned int)b->f[i].tp == tp && tp != 0)
                return (pthread_t)&b->f[i];

    f = filo_libero();
    if (!f) return 0;
    f->tp       = (int)tp;
    f->tid      = filo_id();
    f->staccato = 1;
    if (t) t->filo = f;
    return (pthread_t)f;
}

int pthread_equal(pthread_t a, pthread_t b) { return a == b; }

static void chiavi_distruggi(Filo *f)
{
    int giro, k, ancora;

    for (giro = 0; giro < P_ITERAZIONI; giro++) {
        ancora = 0;
        for (k = 0; k < P_CHIAVI; k++) {
            void *v = f->chiavi[k];

            if (v && g_chiavi_usate[k] && g_chiavi_distr[k]) {
                f->chiavi[k] = NULL;
                g_chiavi_distr[k](v);
                ancora = 1;
            }
        }
        if (!ancora) break;
    }
}

void exos_pulizia_metti(struct exos_pulizia *p)
{
    Filo *f = (Filo *)pthread_self();

    if (!f || !p) return;
    p->prec    = f->pulizie;
    f->pulizie = p;
}

void exos_pulizia_togli(struct exos_pulizia *p, int esegui)
{
    Filo *f = (Filo *)pthread_self();

    if (!p) return;
    if (f && f->pulizie == p) f->pulizie = p->prec;
    if (esegui && p->fn) p->fn(p->arg);
}

void pthread_exit(void *ris)
{
    Filo *f = (Filo *)pthread_self();

    if (f) {
        /* POSIX: prima i gestori di pthread_cleanup_push, dall'ultimo, poi i
         * distruttori delle chiavi. */
        while (f->pulizie) {
            struct exos_pulizia *p = f->pulizie;
            f->pulizie = p->prec;
            if (p->fn) p->fn(p->arg);
        }
        chiavi_distruggi(f);
        f->ris    = ris;
        f->finito = 1;
        /* Staccato: nessuno verra' a prendere il risultato, il posto torna
         * libero subito. Il PCB del filo lo raccoglie il reaper di init: il
         * kernel lo sa da SYS_THREAD_STACCA (kernel 0.222). */
        if (f->staccato) filo_rilascia(f);
    }
    thread_esci(0);
    for (;;) { }
}

/* Il primo codice di ogni filo nato qui: si fa riconoscere, poi chiama.
 *
 * ! force_align_arg_pointer: la pila che il kernel da' al filo non e'
 * allineata a 16, e il codice SSE di Firefox (PremultiplyRow_SSE2, un movdqa
 * su una variabile locale) cadeva con #GP sul filo di WebRender (3 ottobre
 * 2026). GCC riallinea qui, e da qui in giu' l'ABI e' rispettata. */
__attribute__((force_align_arg_pointer, noinline))
static void filo_trampolino(void *arg)
{
    Filo    *f = (Filo *)arg;
    TcbExos *t = tcb_mio();

    f->tp  = (int)tp_mio();
    if (t) t->filo = f;
    f->tid = filo_id();             /* before anything: see pthread_create */
    pthread_exit(f->fn(f->arg));
}

int pthread_create(pthread_t *t, const pthread_attr_t *a,
                   void *(*fn)(void *), void *arg)
{
    Filo        *f;
    int          tid, staccato;
    unsigned int gen;

    if (!t || !fn) return EINVAL;
    g_ci_sono_fili = 1;                 /* vedi heap_restituisci */
    f = filo_libero();
    if (!f) return EAGAIN;
    f->fn       = fn;
    f->arg      = arg;
    f->staccato = staccato = a ? a->staccato : 0;
    gen         = f->gen;

    tid = thread_crea(filo_trampolino, f);
    if (tid < 0) {
        int e = errno;
        filo_rilascia(f);
        return e ? e : EAGAIN;
    }
    /* ! A DETACHED THREAD MAY BE OVER ALREADY (voce 180 D): it freed its
     * place in pthread_exit, another pthread_create took it, and writing our
     * tid there gave that thread a dead one (pthread_kill, join, the names
     * went to the wrong thread). The trampoline writes its own tid first
     * thing; here only while the place is still this use of it. */
    mutex_prendi(&g_fili_m);
    if (f->usato && f->gen == gen) f->tid = tid;
    mutex_lascia(&g_fili_m);
    *t = (pthread_t)f;
    /* ! IL KERNEL LO SA DOPO, e va bene: se il filo e' gia' finito il kernel
     * lo trova zombie e lo passa a init lo stesso. Il descrittore qui non si
     * tocca piu': un filo staccato lo libera da se' in pthread_exit. */
    if (staccato) _syscall1(SYS_THREAD_STACCA, (uint32_t)tid);
    return 0;
}

/* =============================================================================
 * pthread_cancel (5 November 2026, Valkey): deferred cancellation over the
 * kernel's request to stop (SYS_THREAD_FERMA, sched.h: `ferma` stays,
 * `scuoti` wakes a thread asleep on a lock or a condition).
 *
 * The cancellation points: pthread_testcancel, pthread_cond_wait and
 * pthread_cond_timedwait (woken by the request, the mutex taken again, as
 * POSIX wants: the cleanup handler is the one that unlocks it) and
 * pthread_join. The thread ends with pthread_exit(PTHREAD_CANCELED): the
 * handlers of pthread_cleanup_push run, then the destructors of the keys.
 *
 * ! PTHREAD_CANCEL_ASYNCHRONOUS IS ACCEPTED AND ACTS AS DEFERRED: stopping a
 * thread at any instruction needs the kernel to send it somewhere on its way
 * back to ring 3, and the one user seen so far (Valkey's crash report, which
 * cancels the main thread before a memory test) only needs it to stop at the
 * next point. A blocking read or poll is not a point here: the request does
 * not cut short a wait in the kernel (only a lock, a condition).
 * ============================================================================= */
static void annulla_se_chiesto(void)
{
    Filo *f;

    if (!thread_devo_fermarmi()) return;
    f = (Filo *)pthread_self();
    if (!f || f->annulla_no) return;
    f->annulla_no = 1;                  /* once: the handlers may wait too */
    pthread_exit(PTHREAD_CANCELED);
}

/* =============================================================================
 * THE CANCELLATION POINTS THAT SLEEP (kernel 0.349, voce 105)
 *
 * ! UNTIL 0.348 A THREAD ASLEEP IN read OR poll WAS NOT CANCELLED: the
 * request does not cut a wait in the kernel, said the comment above, and
 * VLC's threads live in poll. Now the public functions POSIX names points
 * (read, write, poll, select, recv, send, accept, connect, epoll_wait,
 * nanosleep, sleep, usleep, sem_wait, waitpid, sigsuspend, pause, sigwait,
 * fcntl F_SETLKW) mark the thread `nel_punto`, and their syscalls that may
 * sleep carry SYS_PUNTO: the kernel ends that wait with EINTR when the
 * thread is asked to stop, or answers EINTR at once when it already was,
 * and punto_eintr ends the thread. The same wait anywhere else - a lock
 * inside the libc, a point with cancellation disabled - is not cut.
 *
 * ! A KERNEL BEFORE 0.349 ANSWERS ENOSYS TO THE BIT: asked once, with a
 * harmless call, and then never set (cancellation as it was).
 * ============================================================================= */
static int g_punto_noto = 0;            /* 1 the kernel knows SYS_PUNTO, -1 not */

static Filo *filo_mio(void)             /* pthread_self without making one */
{
    unsigned int tp = tp_mio();
    TcbExos     *t  = tcb_mio();
    FiliBlocco  *b;
    int          i;

    if (t) return (Filo *)t->filo;      /* voce 180 J */
    if (tp == 0) return NULL;
    for (b = &g_fili; b; b = b->succ)
        for (i = 0; i < PTHREAD_FILI; i++)
            if (b->f[i].usato && (unsigned int)b->f[i].tp == tp) return &b->f[i];
    return NULL;
}

static uint32_t pn(uint32_t n)
{
    Filo *f;

    if (!g_ci_sono_fili) return n;      /* one thread: nobody can cancel it */
    f = filo_mio();
    if (!f || f->nel_punto <= 0 || f->annulla_no) return n;
    if (g_punto_noto == 0)
        g_punto_noto = _syscall1(SYS_THREAD_FERMARSI | SYS_PUNTO, 0) == -ENOSYS ? -1 : 1;
    return g_punto_noto > 0 ? (n | SYS_PUNTO) : n;
}

static void *punto_entra(void)
{
    Filo *f;

    if (!g_ci_sono_fili) return NULL;
    f = filo_mio();
    if (f) f->nel_punto++;
    return f;
}

static void punto_esci(void *pf)
{
    if (pf) ((Filo *)pf)->nel_punto--;
}

static int32_t punto_eintr(int32_t r)
{
    if (r == -EINTR && g_ci_sono_fili) annulla_se_chiesto();
    return r;
}

/* ! THE SOCKETS END THE THREAD ONLY ON THE WAY OUT, with their locks given
 * back: the wait in the kernel carries SYS_PUNTO deep inside (ipc_scegli_su),
 * where the libc may still hold a socket's lock. */
static long punto_fine(void *pf, long r)
{
    punto_esci(pf);
    if (r < 0 && errno == EINTR && g_ci_sono_fili) annulla_se_chiesto();
    return r;
}

int pthread_cancel(pthread_t t)
{
    Filo *f = (Filo *)t;

    if (!f || !f->usato || f->finito) return ESRCH;
    if (thread_ferma(f->tid) != 0) return errno ? errno : ESRCH;
    return 0;
}

void pthread_testcancel(void) { annulla_se_chiesto(); }

int pthread_setcancelstate(int stato, int *prima)
{
    Filo *f = (Filo *)pthread_self();

    if (stato != PTHREAD_CANCEL_ENABLE && stato != PTHREAD_CANCEL_DISABLE) return EINVAL;
    if (!f) return ENOMEM;
    if (prima) *prima = f->annulla_no ? PTHREAD_CANCEL_DISABLE : PTHREAD_CANCEL_ENABLE;
    f->annulla_no = stato == PTHREAD_CANCEL_DISABLE;
    return 0;
}

int pthread_setcanceltype(int tipo, int *prima)
{
    Filo *f = (Filo *)pthread_self();

    if (tipo != PTHREAD_CANCEL_DEFERRED && tipo != PTHREAD_CANCEL_ASYNCHRONOUS) return EINVAL;
    if (!f) return ENOMEM;
    if (prima) *prima = f->annulla_tipo;
    f->annulla_tipo = tipo;
    return 0;
}

int pthread_join(pthread_t t, void **ris)
{
    Filo *f = (Filo *)t;

    annulla_se_chiesto();

    if (!f || !f->usato) return ESRCH;
    if (f->staccato) return EINVAL;
    if (f->tp != 0 && (unsigned int)f->tp == tp_mio()) return EDEADLK;
    if (thread_attendi(f->tid, NULL) != 0) return errno ? errno : ESRCH;
    if (ris) *ris = f->ris;
    filo_rilascia(f);
    return 0;
}

/* pthread_atfork: see fork(), near the end of the file (kernel 0.313). */

int pthread_detach(pthread_t t)
{
    Filo *f = (Filo *)t;

    if (!f || !f->usato) return ESRCH;
    if (f->staccato) return EINVAL;
    f->staccato = 1;
    _syscall1(SYS_THREAD_STACCA, (uint32_t)f->tid);
    if (f->finito) filo_rilascia(f);
    return 0;
}

int pthread_yield(void) { sched_yield(); return 0; }

/* <sched.h>: uno scheduler con una priorita' sola per i fili. Solo in
 * libc.a (il floppy e' pieno). */
#ifndef EXOS_LIBC_SO
int sched_get_priority_min(int politica) { (void)politica; return 0; }
int sched_get_priority_max(int politica) { (void)politica; return 0; }
#endif

#ifdef EXOS_LIBC_SO
/* I segnali di EX-OS sono del processo e si consegnano dentro (raise): a se
 * stessi si puo', a un altro filo no, e lo si dice. */
int pthread_kill(pthread_t t, int segnale)
{
    if (t != pthread_self()) return ENOSYS;
    if (segnale == 0) return 0;
    return raise(segnale) == 0 ? 0 : EINVAL;
}

int pthread_sigmask(int come, const sigset_t *nuovo, sigset_t *vecchio)
{
    (void)come; (void)nuovo; (void)vecchio;
    return 0;
}
#else
/* Kernel 0.227: the signal goes to that thread (its tid is a pid). The
 * thread that calls is 0, which is also how the main thread — whose Filo
 * may have no tid — names itself. */
int pthread_kill(pthread_t t, int segnale)
{
    Filo   *f = (Filo *)t;
    int32_t r;

    if (!f) return ESRCH;
    r = _syscall2(SYS_SEG_MANDA,
                  (t == pthread_self()) ? 0u : (uint32_t)f->tid,
                  (uint32_t)segnale);
    return (r < 0) ? -r : 0;
}

int pthread_sigmask(int come, const sigset_t *nuovo, sigset_t *vecchio)
{
    return sigprocmask(come, nuovo, vecchio) < 0 ? errno : 0;
}
#endif

int pthread_setname_np(pthread_t t, const char *nome)
{
    Filo *f = (Filo *)t;

    if (!f || !nome) return EINVAL;
    strncpy(f->nome, nome, sizeof(f->nome) - 1);
    f->nome[sizeof(f->nome) - 1] = '\0';
    return 0;
}

int pthread_getname_np(pthread_t t, char *nome, size_t max)
{
    Filo *f = (Filo *)t;

    if (!f || !nome || max == 0) return EINVAL;
    strncpy(nome, f->nome, max - 1);
    nome[max - 1] = '\0';
    return 0;
}

/* ! I LIMITI DELLA PILA LI DICE IL KERNEL (SYS_THREAD_PILA, kernel 0.222):
 * e' lui che l'ha piazzata. Chi misura la pila con questi numeri
 * (SpiderMonkey) su un numero inventato scriverebbe fuori. La base e' il
 * fondo, come in POSIX; la misura arriva fino alla cima utile. */
int pthread_getattr_np(pthread_t t, pthread_attr_t *a)
{
    Filo        *f = (Filo *)t;
    unsigned int pila[2];
    int          r;

    if (!a || !f) return EINVAL;
    memset(a, 0, sizeof(*a));
    r = (int)_syscall2(SYS_THREAD_PILA, (uint32_t)f->tid, (uintptr_t)pila);
    if (r < 0) return -r;
    a->staccato    = f->staccato;
    a->pila_base   = (void *)(uintptr_t)pila[0];
    a->pila_misura = pila[1] - pila[0];
    a->pila        = a->pila_misura;
    return 0;
}

int pthread_setschedparam(pthread_t t, int politica, const struct sched_param *p)
{ (void)t; (void)politica; (void)p; return 0; }
int pthread_getschedparam(pthread_t t, int *politica, struct sched_param *p)
{ (void)t; if (politica) *politica = 0; if (p) p->sched_priority = 0; return 0; }

/* --- gli attributi ---------------------------------------------------------- */
int pthread_attr_init(pthread_attr_t *a)
{ if (!a) return EINVAL; memset(a, 0, sizeof(*a)); a->pila = 2u * 1024u * 1024u; return 0; }
int pthread_attr_destroy(pthread_attr_t *a) { (void)a; return 0; }
int pthread_attr_setdetachstate(pthread_attr_t *a, int s)
{ if (!a || (s != 0 && s != 1)) return EINVAL; a->staccato = s; return 0; }
int pthread_attr_getdetachstate(const pthread_attr_t *a, int *s)
{ if (!a || !s) return EINVAL; *s = a->staccato; return 0; }
int pthread_attr_setstacksize(pthread_attr_t *a, size_t m)
{ if (!a || m < 16384) return EINVAL; a->pila = m; return 0; }
int pthread_attr_getstacksize(const pthread_attr_t *a, size_t *m)
{ if (!a || !m) return EINVAL; *m = a->pila; return 0; }
int pthread_attr_getstack(const pthread_attr_t *a, void **b, size_t *m)
{ if (!a || !b || !m) return EINVAL; *b = a->pila_base; *m = a->pila_misura; return 0; }
/* ! THE GUARD IS THE KERNEL'S (1 December 2026, CPython's stack limits):
 * every thread slot is FILO_STACK_SIZE plus one page, and that page, unmapped,
 * lies BELOW the stack SYS_THREAD_PILA reports (sched.c, proc_thread_crea).
 * So: an attribute pthread_getattr_np filled has a guard of 0 inside the
 * reported stack (all of it is usable: SpiderMonkey and backtrace rely on
 * that base, and CPython adds the guard to it, glibc's way); a new one says
 * the page a thread will get. setguardsize is accepted and changes nothing,
 * as setstacksize: the kernel places the slot. No field in pthread_attr_t:
 * the programs already built have the old size. */
int pthread_attr_setguardsize(pthread_attr_t *a, size_t m)
{ if (!a) return EINVAL; (void)m; return 0; }
int pthread_attr_getguardsize(const pthread_attr_t *a, size_t *m)
{ if (!a || !m) return EINVAL; *m = a->pila_base ? 0 : 4096; return 0; }
int pthread_attr_setscope(pthread_attr_t *a, int x) { (void)a; (void)x; return 0; }
int pthread_attr_setinheritsched(pthread_attr_t *a, int x) { (void)a; (void)x; return 0; }
int pthread_attr_setschedpolicy(pthread_attr_t *a, int x) { (void)a; (void)x; return 0; }
int pthread_attr_getschedpolicy(const pthread_attr_t *a, int *x)
{ (void)a; if (x) *x = 0; return 0; }
int pthread_attr_setschedparam(pthread_attr_t *a, const struct sched_param *p)
{ (void)a; (void)p; return 0; }
int pthread_attr_getschedparam(const pthread_attr_t *a, struct sched_param *p)
{ (void)a; if (p) p->sched_priority = 0; return 0; }

/* --- i lucchetti ---------------------------------------------------------------
 * ! IL PADRONE SI SEGNA SOLO DOVE SERVE, cioe' nei ricorsivi e in quelli col
 * controllo: getpid() e' una chiamata di sistema, e un lucchetto normale non
 * deve pagarla a ogni presa. */
int pthread_mutex_init(pthread_mutex_t *m, const pthread_mutexattr_t *a)
{
    if (!m) return EINVAL;
    m->m = 0; m->padrone = 0; m->conta = 0;
    m->tipo = a ? a->tipo : 0;
    return 0;
}
int pthread_mutex_destroy(pthread_mutex_t *m) { return (m && m->m) ? EBUSY : 0; }

int pthread_mutex_lock(pthread_mutex_t *m)
{
    int io;

    if (!m) return EINVAL;
    if (m->tipo == 0) { mutex_prendi(&m->m); return 0; }
    io = filo_id();
    if (m->padrone == io) {
        if (m->tipo == 1) { m->conta++; return 0; }
        return EDEADLK;
    }
    mutex_prendi(&m->m);
    m->padrone = io;
    m->conta   = 1;
    return 0;
}

int pthread_mutex_trylock(pthread_mutex_t *m)
{
    int io;

    if (!m) return EINVAL;
    if (m->tipo == 0) return mutex_prova(&m->m) ? 0 : EBUSY;
    io = filo_id();
    if (m->padrone == io) {
        if (m->tipo == 1) { m->conta++; return 0; }
        return EBUSY;
    }
    if (!mutex_prova(&m->m)) return EBUSY;
    m->padrone = io;
    m->conta   = 1;
    return 0;
}

int pthread_mutex_unlock(pthread_mutex_t *m)
{
    if (!m) return EINVAL;
    if (m->tipo != 0) {
        if (m->padrone != filo_id()) return EPERM;
        if (--m->conta > 0) return 0;
        m->padrone = 0;
    }
    mutex_lascia(&m->m);
    return 0;
}

/* Quanti millisecondi mancano a `quando` sull'orologio `orologio`: 0 se e'
 * gia' passato. */
int clock_gettime(int orologio, struct timespec *ts);
static unsigned int ms_a(const struct timespec *quando, int orologio)
{
    struct timespec ora;
    long long diff;
    long secondi, ms;

    /* ! A 32 BIT, NON A 64: la divisione di un long long vuole __divdi3, che
     * libc.so non porta con se'. Si tagliano i secondi a ventiquattro giorni —
     * oltre, i millisecondi non stanno comunque in un int. La sottrazione dei
     * time_t si fa a 64 (non divide) e si taglia prima di scendere a 32. */
    if (clock_gettime(orologio, &ora) != 0) return 0;
    diff = quando->tv_sec - ora.tv_sec;
    if (diff < 0) return 0;
    secondi = diff > 2000000 ? 2000000 : (long)diff;
    ms = secondi * 1000 + (quando->tv_nsec - ora.tv_nsec) / 1000000;
    return ms > 0 ? (unsigned int)ms : 0;
}

/* ! THE THREE-STATE LOCK WITH A DEADLINE (voce 180 I): it tried again every
 * 10 ms (a tick), so a thread waiting with a timeout got the lock up to 10 ms
 * after it was free, and spun in nanosleep meanwhile. Now it sleeps on the
 * word as mutex_prendi does, until the owner wakes it or the deadline
 * passes (CLOCK_REALTIME, as POSIX). Errorcheck held by the caller: EDEADLK;
 * a bad tv_nsec: EINVAL, as glibc - both only once the lock is busy. NULL
 * waits for ever (glibc would fault). */
int pthread_mutex_timedlock(pthread_mutex_t *m, const struct timespec *quando)
{
    int r = pthread_mutex_trylock(m);

    if (r != EBUSY) return r;
    if (quando && (quando->tv_nsec < 0 || quando->tv_nsec >= 1000000000L)) return EINVAL;
    if (m->tipo == 2 && m->padrone == filo_id()) return EDEADLK;
    while (mutex_xchg(&m->m, 2) != 0) {
        unsigned int resta = 0;

        if (quando && (resta = ms_a(quando, 0)) == 0) return ETIMEDOUT;
        futex_dormi(&m->m, 2, resta);
    }
    if (m->tipo != 0) { m->padrone = filo_id(); m->conta = 1; }
    return 0;
}

int pthread_mutexattr_init(pthread_mutexattr_t *a) { if (!a) return EINVAL; a->tipo = 0; return 0; }
int pthread_mutexattr_destroy(pthread_mutexattr_t *a) { (void)a; return 0; }
int pthread_mutexattr_settype(pthread_mutexattr_t *a, int t)
{ if (!a || t < 0 || t > 2) return EINVAL; a->tipo = t; return 0; }
int pthread_mutexattr_gettype(const pthread_mutexattr_t *a, int *t)
{ if (!a || !t) return EINVAL; *t = a->tipo; return 0; }

/* --- le condizioni ---------------------------------------------------------------
 * ! UN LUCCHETTO RICORSIVO SI LASCIA TUTTO E SI RIPRENDE TUTTO: condizione_
 * aspetta lascia il Mutex di sotto, e il conteggio va rimesso com'era dopo. */
int pthread_cond_init(pthread_cond_t *c, const pthread_condattr_t *a)
{ if (!c) return EINVAL; c->c = 0; c->orologio = a ? a->orologio : 0; return 0; }
int pthread_cond_destroy(pthread_cond_t *c) { (void)c; return 0; }

static int cond_aspetta(pthread_cond_t *c, pthread_mutex_t *m, int con_scadenza,
                        unsigned int ms)
{
    int padrone = m->padrone, conta = m->conta;

    if (m->tipo != 0) { m->padrone = 0; m->conta = 0; }
    if (con_scadenza) condizione_aspetta_ms(&c->c, &m->m, ms ? ms : 1);
    else              condizione_aspetta(&c->c, &m->m);
    if (m->tipo != 0) { m->padrone = padrone; m->conta = conta; }
    return 0;
}

int pthread_cond_wait(pthread_cond_t *c, pthread_mutex_t *m)
{
    int r;

    if (!c || !m) return EINVAL;
    r = cond_aspetta(c, m, 0, 0);
    annulla_se_chiesto();               /* a cancellation point (pthread_cancel) */
    return r;
}

int pthread_cond_timedwait(pthread_cond_t *c, pthread_mutex_t *m,
                           const struct timespec *quando)
{
    unsigned int ms;

    if (!c || !m || !quando) return EINVAL;
    ms = ms_a(quando, c->orologio);
    if (ms == 0) return ETIMEDOUT;
    cond_aspetta(c, m, 1, ms);
    annulla_se_chiesto();               /* a cancellation point (pthread_cancel) */
    /* condizione_aspetta_ms non dice se e' scaduta: lo dice l'orologio. */
    return ms_a(quando, c->orologio) == 0 ? ETIMEDOUT : 0;
}

int pthread_cond_signal(pthread_cond_t *c)    { if (!c) return EINVAL; condizione_segnala(&c->c); return 0; }
int pthread_cond_broadcast(pthread_cond_t *c) { if (!c) return EINVAL; condizione_segnala_tutti(&c->c); return 0; }
int pthread_condattr_init(pthread_condattr_t *a) { if (!a) return EINVAL; a->orologio = 0; return 0; }

/* ! PTHREAD_PROCESS_SHARED SI ACCETTA E NON CAMBIA NIENTE: il lucchetto e'
 * un futex nella memoria del chiamante, e funziona fra processi solo se
 * quella memoria e' condivisa — cosa che il lucchetto non puo' sapere. Gecko
 * lo chiede per i lucchetti fra processi, e su EX-OS gira in un processo solo.
 * Solo in libc.a. */
#ifndef EXOS_LIBC_SO
int pthread_mutexattr_setpshared(pthread_mutexattr_t *a, int p) { return (a && (p == 0 || p == 1)) ? 0 : EINVAL; }
int pthread_mutexattr_getpshared(const pthread_mutexattr_t *a, int *p) { if (!a || !p) return EINVAL; *p = 0; return 0; }
int pthread_condattr_setpshared(pthread_condattr_t *a, int p) { return (a && (p == 0 || p == 1)) ? 0 : EINVAL; }
int pthread_condattr_getpshared(const pthread_condattr_t *a, int *p) { if (!a || !p) return EINVAL; *p = 0; return 0; }
#endif
int pthread_condattr_destroy(pthread_condattr_t *a) { (void)a; return 0; }
int pthread_condattr_setclock(pthread_condattr_t *a, int o)
{ if (!a || (o != 0 && o != 1)) return EINVAL; a->orologio = o; return 0; }
int pthread_condattr_getclock(const pthread_condattr_t *a, int *o)
{ if (!a || !o) return EINVAL; *o = a->orologio; return 0; }

/* --- lettori e scrittori -------------------------------------------------------------
 * ! CHI ASPETTA DI SCRIVERE PASSA DAVANTI ai lettori nuovi: altrimenti un
 * flusso continuo di letture lo farebbe aspettare per sempre. */
int pthread_rwlock_init(pthread_rwlock_t *l, const pthread_rwlockattr_t *a)
{
    (void)a;
    if (!l) return EINVAL;
    memset(l, 0, sizeof(*l));
    return 0;
}
int pthread_rwlock_destroy(pthread_rwlock_t *l) { (void)l; return 0; }

int pthread_rwlock_rdlock(pthread_rwlock_t *l)
{
    pthread_mutex_lock(&l->m);
    while (l->scrittore || l->scrittori_attesa) pthread_cond_wait(&l->c, &l->m);
    l->lettori++;
    pthread_mutex_unlock(&l->m);
    return 0;
}

int pthread_rwlock_tryrdlock(pthread_rwlock_t *l)
{
    int r = EBUSY;

    pthread_mutex_lock(&l->m);
    if (!l->scrittore && !l->scrittori_attesa) { l->lettori++; r = 0; }
    pthread_mutex_unlock(&l->m);
    return r;
}

int pthread_rwlock_wrlock(pthread_rwlock_t *l)
{
    pthread_mutex_lock(&l->m);
    l->scrittori_attesa++;
    while (l->scrittore || l->lettori) pthread_cond_wait(&l->c, &l->m);
    l->scrittori_attesa--;
    l->scrittore = 1;
    pthread_mutex_unlock(&l->m);
    return 0;
}

int pthread_rwlock_trywrlock(pthread_rwlock_t *l)
{
    int r = EBUSY;

    pthread_mutex_lock(&l->m);
    if (!l->scrittore && !l->lettori) { l->scrittore = 1; r = 0; }
    pthread_mutex_unlock(&l->m);
    return r;
}

int pthread_rwlock_unlock(pthread_rwlock_t *l)
{
    pthread_mutex_lock(&l->m);
    if (l->scrittore) l->scrittore = 0;
    else if (l->lettori > 0) l->lettori--;
    pthread_cond_broadcast(&l->c);
    pthread_mutex_unlock(&l->m);
    return 0;
}

/* --- una volta sola ---------------------------------------------------------------------
 * 0 = mai, 1 = in corso, 2 = fatto. ! Chi arriva mentre e' in corso ASPETTA
 * che finisca: tornare subito vorrebbe dire usare quel che non e' ancora
 * pronto. */
static volatile int g_una_m = 0;
static volatile int g_una_c = 0;

int pthread_once(volatile int *o, void (*fn)(void))
{
    if (!o || !fn) return EINVAL;
    if (*o == 2) return 0;
    mutex_prendi(&g_una_m);
    if (*o == 0) {
        *o = 1;
        mutex_lascia(&g_una_m);
        fn();
        mutex_prendi(&g_una_m);
        *o = 2;
        condizione_segnala_tutti(&g_una_c);
    } else {
        while (*o != 2) condizione_aspetta(&g_una_c, &g_una_m);
    }
    mutex_lascia(&g_una_m);
    return 0;
}

/* --- le chiavi ----------------------------------------------------------------------------- */
int pthread_key_create(pthread_key_t *k, void (*distr)(void *))
{
    int i;

    if (!k) return EINVAL;
    mutex_prendi(&g_fili_m);
    for (i = 0; i < P_CHIAVI; i++)
        if (!g_chiavi_usate[i]) {
            FiliBlocco *b;
            int         j;
            g_chiavi_usate[i] = 1;
            g_chiavi_distr[i] = distr;
            for (b = &g_fili; b; b = b->succ)
                for (j = 0; j < PTHREAD_FILI; j++) b->f[j].chiavi[i] = NULL;
            mutex_lascia(&g_fili_m);
            *k = (pthread_key_t)i;
            return 0;
        }
    mutex_lascia(&g_fili_m);
    return EAGAIN;
}

int pthread_key_delete(pthread_key_t k)
{
    if (k >= P_CHIAVI || !g_chiavi_usate[k]) return EINVAL;
    g_chiavi_usate[k] = 0;
    g_chiavi_distr[k] = NULL;
    return 0;
}

void *pthread_getspecific(pthread_key_t k)
{
    Filo *f;

    if (k >= P_CHIAVI) return NULL;
    f = (Filo *)pthread_self();
    return f ? f->chiavi[k] : NULL;
}

int pthread_setspecific(pthread_key_t k, const void *v)
{
    Filo *f;

    if (k >= P_CHIAVI || !g_chiavi_usate[k]) return EINVAL;
    f = (Filo *)pthread_self();
    if (!f) return ENOMEM;
    f->chiavi[k] = (void *)v;
    return 0;
}

/* --- i semafori POSIX ------------------------------------------------------------------------
 * (0.373) BETWEEN PROCESSES TOO: sem_init with pshared, sem_open. sem_t stays
 * one int (programs already built have it so): bit 30 says "shared", the
 * count is the 30 bits below (SEM_VALUE_MAX). A shared one sleeps and wakes
 * with SYS_ATTESA_DORMI_COMUNE / _SVEGLIA_COMUNE, keyed by the physical
 * address; on memory no other process shares the kernel says EINVAL and it
 * waits as a private one - nobody else can reach it there anyway. */
#define SEM_COMUNE  0x40000000
#define SEM_CONTA   0x3FFFFFFF
#define SYS_ATTESA_DORMI_COMUNE   287
#define SYS_ATTESA_SVEGLIA_COMUNE 288

static int sem_prova(volatile int *s)
{
    int v = *s;

    while ((v & SEM_CONTA) > 0) {
        if (mutex_cmpxchg(s, v, v - 1) == v) return 1;
        v = *s;
    }
    return 0;
}

/* one sleep while the count is 0: 0, or -errno (-EINTR, -EAGAIN) */
static int sem_dormi(volatile int *s, unsigned int ms)
{
    int v = *s;

    if (v & SEM_CONTA) return 0;
    if (v & SEM_COMUNE) {
        int32_t r = punto_eintr(_syscall3(pn(SYS_ATTESA_DORMI_COMUNE), (uintptr_t)s, (uint32_t)v, ms));

        if (r != -EINVAL) return r;
    }
    return punto_eintr(_syscall3(pn(SYS_ATTESA_DORMI), (uintptr_t)s, (uint32_t)v, ms));
}

int sem_init(sem_t *s, int pshared, unsigned int v)
{
    if (!s || v > SEM_CONTA) { errno = EINVAL; return -1; }
    if (pshared) {
        /* a kernel before 0.373 cannot wait between processes: ENOSYS, as before */
        s->s = (int)v | SEM_COMUNE;
        if (_syscall2(SYS_ATTESA_SVEGLIA_COMUNE, (uintptr_t)&s->s, 0) == -ENOSYS) {
            s->s = 0;
            errno = ENOSYS;
            return -1;
        }
        return 0;
    }
    s->s = (int)v;
    return 0;
}
int sem_destroy(sem_t *s) { (void)s; return 0; }
/* sem_wait and sem_timedwait are cancellation points (0.349) */
int sem_wait(sem_t *s)
{
    void *pf = punto_entra();

    while (!sem_prova(&s->s)) sem_dormi(&s->s, 0);
    punto_esci(pf);
    return 0;
}
int sem_trywait(sem_t *s)
{
    if (sem_prova(&s->s)) return 0;
    errno = EAGAIN;
    return -1;
}
int sem_timedwait(sem_t *s, const struct timespec *quando)
{
    unsigned int ms = ms_a(quando, 0);

    if (sem_prova(&s->s)) return 0;
    if (ms == 0) { errno = ETIMEDOUT; return -1; }
    {
        unsigned int fine = uptime_ms() + ms;
        void        *pf   = punto_entra();

        for (;;) {
            unsigned int ora;

            if (sem_prova(&s->s)) { punto_esci(pf); return 0; }
            ora = uptime_ms();
            if ((int)(ora - fine) >= 0) { punto_esci(pf); errno = ETIMEDOUT; return -1; }
            sem_dormi(&s->s, fine - ora);
        }
    }
}
int sem_post(sem_t *s)
{
    int v = s->s;

    for (;;) {
        if ((v & SEM_CONTA) == SEM_CONTA) { errno = EOVERFLOW; return -1; }
        if (mutex_cmpxchg(&s->s, v, v + 1) == v) break;
        v = s->s;
    }
    if (!(v & SEM_COMUNE) ||
        _syscall2(SYS_ATTESA_SVEGLIA_COMUNE, (uintptr_t)&s->s, 1) == -EINVAL)
        futex_sveglia(&s->s, 1);
    return 0;
}
int sem_getvalue(sem_t *s, int *v) { *v = s->s & SEM_CONTA; return 0; }

int wait(int *stato)
{
    return waitpid(-1, stato, 0);
}
int __exos_wait_u(int *stato)   /* D44: the new symbol */
{
    return __exos_waitpid_u(-1, stato, 0);
}

/* waitid (18/11/2026, kernel 0.348): waitpid with the answer in a siginfo_t.
 * The numbers are the ones of lib/include/libc.h. */
int waitid(unsigned int tipo, unsigned int id, siginfo_t *info, int opzioni)  /* idtype_t: an unsigned enum for GCC */
{
    int pid, stato = 0, r;

    if (!info) { errno = EFAULT; return -1; }
    /* WEXITED, WSTOPPED, WCONTINUED, WNOHANG, WNOWAIT and nothing else */
    if ((opzioni & ~(0x0002 | 0x0004 | 0x0008 | 0x0001 | 0x01000000)) != 0
        || (opzioni & (0x0002 | 0x0004 | 0x0008)) == 0) { errno = EINVAL; return -1; }
    switch (tipo) {
        case 0 /* P_ALL */:  pid = -1; break;
        case 1 /* P_PID */:  if ((int)id <= 0) { errno = EINVAL; return -1; }
                             pid = (int)id; break;
        case 2 /* P_PGID */: pid = -1; break;    /* every child is in our group */
        default:             errno = EINVAL; return -1;
    }
    memset(info, 0, sizeof(*info));
    /* ! NOTHING STOPS ON EX-OS: without WEXITED there is never an answer,
     * and blocking would be for ever */
    if (!(opzioni & 0x0004)) {
        if (opzioni & 0x0001) return 0;
        errno = ECHILD; return -1;
    }
    r = __exos_waitpid_u(pid, &stato, opzioni & (0x0001 | 0x01000000));
    if (r < 0) return -1;
    if (r == 0) return 0;               /* WNOHANG, nobody ended: si_pid 0 */
    info->si_signo = 17;                /* SIGCHLD */
    info->_campi._mandato.si_pid = r;
    if ((stato & 0x7F) != 0 && (stato & 0x7F) != 0x7F) {   /* WIFSIGNALED (D44): libc.h is not in here */
        info->si_code = 2;              /* CLD_KILLED */
        info->_campi._mandato.si_status = stato & 0x7F;
    } else {
        info->si_code = 1;              /* CLD_EXITED, see libc.h */
        info->_campi._mandato.si_status = (stato >> 8) & 0xFF;
    }
    return 0;
}

/* =============================================================================
 * DIRECTORY nella forma POSIX
 *
 * Sopra listdir_from(), che e' paginata: DIR tiene una pagina di voci e la
 * riempie quando finisce. Il buffer e' nella struttura e non condiviso,
 * cosi' due directory aperte insieme non si disturbano — che e' proprio
 * cio' che fa chi cerca un file dentro una catena di percorsi.
 * ============================================================================= */
/* kernel 0.395, D57: the struct stat and the directory entries from the
 * kernel in the caller's own layout (stat_kernel, readdir) */
#define SYS_STATAT      317
#define SYS_GETDENTS64  318

struct __dir {
    char     *percorso;     /* malloc'd: no ceiling on the length (1/12/2026) */
    /* (0.395, D57) the directory open in the kernel: readdir reads it with
     * getdents64, dirfd gives it, closedir closes it. -1 = an older kernel
     * that does not open directories: listdir_from by path */
    int       fd;
    int       gd;           /* 1 getdents64 answers, 0 not tried yet, -1 ENOSYS */
    int       gd_n, gd_i;   /* bytes in the buffer, next record */
    union {                 /* one or the other, never both */
        DirEntry voci[LISTDIR_MAX_BATCH];
        char     gd_buf[2048];
    } u;
    int       n;            /* voci valide nel buffer */
    int       i;            /* prossima da consegnare */
    int       start;        /* offset della prossima pagina */
    int       finito;
    struct dirent corrente;
};

DIR *opendir(const char *path)
{
    DIR *d;
    size_t i;

    if (path == NULL) { errno = EINVAL; return NULL; }

    /* Che il percorso ESISTA e sia una directory va verificato qui: se no
     * l'errore comparirebbe alla prima readdir(), dove chi chiama lo
     * legge come "directory vuota". */
    {
        struct stat st;
        if (stat(path, &st) != 0) return NULL;
        if (!S_ISDIR(st.st_mode)) { errno = ENOTDIR; return NULL; }
    }

    d = (DIR *)malloc(sizeof(DIR));
    if (d == NULL) { errno = ENOMEM; return NULL; }

    i = strlen(path);
    d->percorso = (char *)malloc(i + 1);
    if (d->percorso == NULL) { free(d); errno = ENOMEM; return NULL; }
    memcpy(d->percorso, path, i + 1);
    /* O_DIRECTORY | O_CLOEXEC, as glibc's opendir */
    d->fd = open(path, 0x10000 | 0x80000);
    d->gd = d->gd_n = d->gd_i = 0;

    d->n = d->i = d->start = d->finito = 0;
    return d;
}

struct dirent *readdir(DIR *d)
{
    if (d == NULL) { errno = EBADF; return NULL; }

    /* (0.395) from the descriptor: getdents64, Linux's records */
    if (d->fd >= 0 && d->gd >= 0) {
        const unsigned char *r;
        unsigned int         rec, ino;
        size_t               k;

        if (d->gd_i >= d->gd_n) {
            int n;

            if (d->finito) return NULL;
            n = (int)_syscall3(SYS_GETDENTS64, (uint32_t)d->fd, (uintptr_t)d->u.gd_buf,
                               (uint32_t)sizeof(d->u.gd_buf));
            if (n == -38 && d->gd == 0) { d->gd = -1; goto per_nome; }
            if (n <= 0) {
                d->finito = 1;
                if (n < 0) errno = -n;
                return NULL;
            }
            d->gd = 1; d->gd_n = n; d->gd_i = 0;
        }
        r   = (const unsigned char *)d->u.gd_buf + d->gd_i;
        rec = (unsigned int)r[16] | ((unsigned int)r[17] << 8);
        ino = (unsigned int)r[0] | ((unsigned int)r[1] << 8) |
              ((unsigned int)r[2] << 16) | ((unsigned int)r[3] << 24);
        d->gd_i += rec ? (int)rec : d->gd_n;
        for (k = 0; k + 1 < sizeof(d->corrente.d_name) && r[19 + k]; k++)
            d->corrente.d_name[k] = (char)r[19 + k];
        d->corrente.d_name[k] = '\0';
        d->corrente.d_ino  = ino;           /* the identity, as st_ino */
        d->corrente.d_type = r[18];         /* DT_REG, DT_DIR, DT_LNK */
        return &d->corrente;
    }
per_nome:
    if (d->i >= d->n) {
        int n;

        if (d->finito) return NULL;

        n = listdir_from(d->percorso, d->u.voci, LISTDIR_MAX_BATCH, d->start);
        if (n <= 0) { d->finito = 1; return NULL; }

        /* Meno voci di quante ne abbiamo chieste: era l'ultima pagina.
         * E' lo stesso idioma di ls e install — vedi LISTDIR_MAX_BATCH. */
        if (n < LISTDIR_MAX_BATCH) d->finito = 1;

        d->n      = n;
        d->i      = 0;
        d->start += n;
    }

    {
        DirEntry *v = &d->u.voci[d->i++];
        size_t    k;

        for (k = 0; k + 1 < sizeof(d->corrente.d_name) && v->name[k]; k++)
            d->corrente.d_name[k] = v->name[k];
        d->corrente.d_name[k] = '\0';
        /* ! ERA ZERO, SEMPRE, ED E' COSTATO UN `make` CHE NON TROVAVA IL
         * MAKEFILE. Su Unix d_ino == 0 vuol dire «voce cancellata», e il
         * codice di terzi salta quelle voci: GNU make lo fa nella propria
         * dir.c (`REAL_DIR_ENTRY`), quindi vedeva ogni directory VUOTA e
         * rispondeva «No targets specified and no makefile found» dentro
         * una directory con dentro un makefile.
         *
         * Adesso e' l'identita' vera, la stessa che stat() mette in st_ino:
         * la compone il VFS con VFS_IDENT e arriva fin qui dentro DirEntry.
         * Che i due combacino non e' un di piu' — confrontare d_ino e
         * st_ino dello stesso file e' una cosa che si fa. */
        d->corrente.d_ino  = v->ident;
        d->corrente.d_type = v->tipo == 0x87u ? DT_LNK : v->is_dir ? DT_DIR : DT_REG;
        return &d->corrente;
    }
}

void rewinddir(DIR *d)
{
    if (d == NULL) return;
    if (d->fd >= 0) _syscall3(SYS_LSEEK, (uint32_t)d->fd, 0, 0);   /* SEEK_SET 0 */
    d->gd_n = d->gd_i = 0;
    d->n = d->i = d->start = d->finito = 0;
}

int closedir(DIR *d)
{
    if (d == NULL) { errno = EBADF; return -1; }
    if (d->fd >= 0) close(d->fd);
    free(d->percorso);
    free(d);
    return 0;
}

#ifdef EXOS_DIRFD
/* fdopendir: the DIR of a directory descriptor, which it owns from now on
 * (closedir closes it, as POSIX says). dirfd: the descriptor of a DIR,
 * opened the first time it is asked. See DIRECTORY DESCRIPTORS. */
ssize_t getdents64(int fd, void *buf, size_t n)
{
    int32_t r;

    if (n > 0x7FFFFFFFu) n = 0x7FFFFFFFu;
    r = _syscall3(SYS_GETDENTS64, (uint32_t)fd, (uintptr_t)buf, (uint32_t)n);
    if (r < 0) { errno = -r; return -1; }
    return r;
}

DIR *fdopendir(int fd)
{
    char *p = at_percorso(fd, "");
    DIR  *d;

    if (!p) return NULL;
    d = opendir(p);
    free(p);
    if (d) {                        /* its own descriptor, not opendir's */
        if (d->fd >= 0) close(d->fd);
        d->fd = fd;
    }
    return d;
}

int dirfd(DIR *d)
{
    if (d == NULL) { errno = EINVAL; return -1; }
    if (d->fd < 0) d->fd = open(d->percorso, 0x10000 /* O_DIRECTORY */);
    return d->fd;
}
#endif

void qsort(void *base, size_t n, size_t dim,
           int (*cmp)(const void *, const void *));   /* further down */

int alphasort(const struct dirent **a, const struct dirent **b)
{
    return strcoll((*a)->d_name, (*b)->d_name);
}

/* strverscmp (GNU; D58, alsa-lib sorts its configuration files with
 * versionsort): "file2" before "file10" - digit runs compare by value, a
 * run with leading zeros as a fraction ("01" before "1", "001" before
 * "01"), as glibc's state machine: N plain text, I inside an integer, F
 * inside a fraction, Z inside the leading zeros. */
#define VS_N 0
#define VS_I 3
#define VS_F 6
#define VS_Z 9
#define VS_CMP 2
#define VS_LEN 3
static int vs_tipo(unsigned char c) { return (c == '0') + (c >= '0' && c <= '9'); }

int strverscmp(const char *s1, const char *s2)
{
    static const unsigned char dopo[] = {
        VS_N, VS_I, VS_Z,   VS_N, VS_I, VS_I,   VS_N, VS_F, VS_F,   VS_N, VS_F, VS_Z
    };
    static const signed char esito[] = {
        /*        x/x     x/d     x/0     d/x     d/d     d/0     0/x     0/d     0/0 */
        /* N */ VS_CMP, VS_CMP, VS_CMP, VS_CMP, VS_LEN, VS_CMP, VS_CMP, VS_CMP, VS_CMP,
        /* I */ VS_CMP, -1,     -1,     +1,     VS_LEN, VS_LEN, +1,     VS_LEN, VS_LEN,
        /* F */ VS_CMP, VS_CMP, VS_CMP, VS_CMP, VS_CMP, VS_CMP, VS_CMP, VS_CMP, VS_CMP,
        /* Z */ VS_CMP, +1,     +1,     -1,     VS_CMP, VS_CMP, -1,     VS_CMP, VS_CMP
    };
    const unsigned char *p1 = (const unsigned char *)s1, *p2 = (const unsigned char *)s2;
    unsigned char c1, c2;
    int           stato, diff;

    if (p1 == p2) return 0;
    c1 = *p1++; c2 = *p2++;
    stato = VS_N + vs_tipo(c1);
    while ((diff = c1 - c2) == 0) {
        if (c1 == '\0') return 0;
        stato = dopo[stato];
        c1 = *p1++; c2 = *p2++;
        stato += vs_tipo(c1);
    }
    stato = esito[stato * 3 + vs_tipo(c2)];
    if (stato == VS_CMP) return diff;
    if (stato == VS_LEN) {
        /* both inside integers: the longer run is the bigger number */
        while (*p1 >= '0' && *p1 <= '9') {
            p1++;
            if (!(*p2 >= '0' && *p2 <= '9')) return 1;
            p2++;
        }
        return (*p2 >= '0' && *p2 <= '9') ? -1 : diff;
    }
    return stato;
}

int versionsort(const struct dirent **a, const struct dirent **b)
{
    return strverscmp((*a)->d_name, (*b)->d_name);
}

/* The entries are copied as they come (readdir reuses one struct dirent per
 * DIR); the array doubles as it fills. On any failure everything taken so
 * far is given back and errno says why. */
int scandir(const char *path, struct dirent ***lista,
            int (*filtro)(const struct dirent *),
            int (*confronta)(const struct dirent **, const struct dirent **))
{
    DIR *d;
    struct dirent *e, **v = NULL, **nv;
    size_t n = 0, cap = 0;

    if (lista == NULL) { errno = EINVAL; return -1; }
    d = opendir(path);
    if (d == NULL) return -1;
    while ((e = readdir(d)) != NULL) {
        if (filtro != NULL && !filtro(e)) continue;
        if (n == cap) {
            cap = cap ? cap * 2 : 16;
            nv = (struct dirent **)realloc(v, cap * sizeof(*v));
            if (nv == NULL) goto senza_memoria;
            v = nv;
        }
        v[n] = (struct dirent *)malloc(sizeof(struct dirent));
        if (v[n] == NULL) goto senza_memoria;
        memcpy(v[n], e, sizeof(struct dirent));
        n++;
    }
    closedir(d);
    if (confronta != NULL && n > 1)
        qsort(v, n, sizeof(*v), (int (*)(const void *, const void *))confronta);
    *lista = v;
    return (int)n;

senza_memoria:
    while (n > 0) free(v[--n]);
    free(v);
    closedir(d);
    errno = ENOMEM;
    return -1;
}

/* =============================================================================
 * File temporanei
 *
 * I nomi si costruiscono con PID e millisecondi dall'avvio, piu' un
 * contatore: due processi che chiedono un temporaneo nello stesso
 * millisecondo devono avere nomi diversi, e il PID lo garantisce.
 *
 * ! mkstemp APRE il file, e questo e' il punto: un tmpnam() seguito da
 * open() ha in mezzo una finestra in cui qualcun altro puo' creare quel
 * nome. Dal kernel 0.330 la finestra non c'e' piu': mkstemps apre con O_EXCL, e
 * un nome preso nel frattempo da' EEXIST e un altro tentativo.
 *
 * -----------------------------------------------------------------------------
 * ! LA DIRECTORY VIENE DA `TMPDIR`, E SENZA E' LA RADICE
 *
 * Qui c'era un `#define TMP_PREFISSO "/tmp"` che NESSUNO USAVA: il nome si
 * componeva sempre come "/t....tmp", cioe' nella radice. Innocuo finche' la
 * radice e' il floppy, che si scrive.
 *
 * Non lo e' piu' da quando EX-OS si avvia da CD: li' la radice e' in sola
 * lettura, ogni temporaneo fallisce con EROFS, e a fallire non e' il
 * programma che lo ha chiesto — e' il DRIVER del compilatore, che i
 * temporanei li usa per passare il .s da cc1 ad as. Il sintomo sarebbe
 * "gcc non funziona sul CD", che e' la descrizione piu' inutile possibile
 * del problema.
 *
 * `TMPDIR` e' la stessa variabile che legge choose_tmpdir() di libiberty
 * (vedi gcc/libiberty/make-temp-file.c): impostarla una volta serve al
 * nostro mkstemp E al codice di terzi, che altrimenti sceglierebbero due
 * posti diversi.
 *
 *     export TMPDIR=/disco        (un volume montato in scrittura)
 *
 * La radice resta il ripiego perche' e' l'unico posto che esiste di
 * sicuro: una directory /tmp qui non la crea nessuno all'avvio.
 * ============================================================================= */

static unsigned g_tmp_contatore = 0;

static void tmp_componi(char *dst, size_t max)
{
    unsigned    pid = (unsigned)getpid();
    unsigned    ms  = (unsigned)uptime_ms();
    const char *dir = getenv("TMPDIR");
    size_t      n;

    if (dir == NULL || dir[0] == '\0') dir = "";

    /* Una barra finale di troppo darebbe "/disco//t1.tmp": non e' un
     * errore per il VFS, ma il nome che l'utente vede in un messaggio
     * d'errore deve essere quello che puo' ridigitare. */
    n = strlen(dir);
    while (n > 0 && dir[n - 1] == '/') n--;

    snprintf(dst, max, "%.*s/t%x%x%x.tmp",
             (int)n, dir, pid, ms, ++g_tmp_contatore);
}

char *tmpnam(char *buf)
{
    static char interno[64];
    char *dst = (buf != NULL) ? buf : interno;

    tmp_componi(dst, 64);
    return dst;
}

int mkstemp(char *modello)
{
    /* Il modello finisce per XXXXXX e va riempito SUL POSTO: chi chiama si
     * aspetta di ritrovarci il nome vero, perche' e' cosi' che poi
     * cancella il file. */
    size_t len;
    int    fd, tentativi;

    if (modello == NULL) { errno = EINVAL; return -1; }
    len = strlen(modello);
    if (len < 6) { errno = EINVAL; return -1; }

    for (tentativi = 0; tentativi < 32; tentativi++) {
        char nome[64];
        size_t j;

        tmp_componi(nome, sizeof(nome));

        /* Le sei X prendono le ultime sei cifre del nome generato. */
        {
            size_t ln = strlen(nome);
            for (j = 0; j < 6; j++)
                modello[len - 6 + j] = nome[ln - 6 + j];
        }

        if (access(modello, F_OK) == 0) continue;   /* esiste: riprova */

        fd = open(modello, O_RDWR | O_CREAT | O_TRUNC, 0600);
        if (fd >= 0) return fd;
        /* open's own error (ENOENT: the directory is not there, EROFS...)
         * is the answer: another name would fail the same way. It used to
         * say EEXIST, and PHP's opcache reported "lock file in /tmp:
         * exists" for a /tmp that did not exist (28 October 2026). */
        if (errno != EEXIST) return -1;
    }

    errno = EEXIST;
    return -1;
}

/* mkstemps: come mkstemp, ma le sei X stanno prima di un suffisso lungo
 * `suffisso` caratteri ("prefXXXXXX.png", 4). Le X si riempiono con cifre
 * esadecimali di random(). Solo in libc.a. */
#ifndef EXOS_LIBC_SO
long random(void);                  /* piu' avanti in questo file */

int mkstemps(char *modello, int suffisso)
{
    static const char cifre[] = "0123456789abcdef";
    size_t len;
    int    fd, tentativi, j;

    if (modello == NULL || suffisso < 0) { errno = EINVAL; return -1; }
    len = strlen(modello);
    if (len < 6 + (size_t)suffisso) { errno = EINVAL; return -1; }

    for (tentativi = 0; tentativi < 32; tentativi++) {
        char *x = modello + len - suffisso - 6;
        unsigned long r = (unsigned long)random() ^ ((unsigned long)getpid() << 16);

        for (j = 0; j < 6; j++, r >>= 4) x[j] = cifre[r & 0xf];
        if (access(modello, F_OK) == 0) continue;
        /* 0x80 = O_EXCL (<fcntl.h>, kernel 0.330): the name is ours or EEXIST */
        fd = open(modello, O_RDWR | O_CREAT | 0x80, 0600);
        if (fd >= 0) return fd;
        if (errno != EEXIST) return -1;
    }
    errno = EEXIST;
    return -1;
}

/* mkdtemp (1 December 2026, NSS's sdb measures the disk in a directory of
 * its own): the six X at the end become hex digits, then mkdir 0700. mkdir
 * is the test and the claim at once - a name someone else took answers
 * EEXIST and another is drawn, so there is no window as with mktemp. NULL
 * and errno when no name can be had, the template's X left as drawn. */
char *mkdtemp(char *modello)
{
    static const char cifre[] = "0123456789abcdef";
    size_t len;
    int    tentativi, j;

    if (modello == NULL) { errno = EINVAL; return NULL; }
    len = strlen(modello);
    if (len < 6 || strcmp(modello + len - 6, "XXXXXX") != 0) { errno = EINVAL; return NULL; }
    for (tentativi = 0; tentativi < 32; tentativi++) {
        char *x = modello + len - 6;
        unsigned long r = (unsigned long)random() ^ ((unsigned long)getpid() << 16);

        for (j = 0; j < 6; j++, r >>= 4) x[j] = cifre[r & 0xf];
        if (mkdir(modello, 0700) == 0) return modello;
        if (errno != EEXIST) return NULL;
    }
    errno = EEXIST;
    return NULL;
}
#endif

/* ! mktemp E' LA VERSIONE INSICURA DI mkstemp, e lo e' per costruzione:
 * riempie le sei X e se ne va SENZA creare il file, quindi fra il nome e
 * l'uso c'e' una finestra in cui qualcun altro puo' prendersi quel nome.
 * Non e' un difetto di questa implementazione — e' cosa fa la funzione, ed
 * e' il motivo per cui ogni Unix la segnala come deprecata.
 *
 * C'e' perche' choose-temp.c di libiberty la chiama, e il suo modo di
 * usarla e' quello innocuo: costruisce un nome e lo passa subito a una
 * open() con O_CREAT. Nel codice nuovo si usi mkstemp, che il file lo apre.
 *
 * Ritorna il modello riempito, o la stringa vuota se non ha trovato un
 * nome libero — che e' quello che dice POSIX, non NULL. */
char *mktemp(char *modello)
{
    size_t len;
    int    tentativi;

    if (modello == NULL) { errno = EINVAL; return modello; }
    len = strlen(modello);
    if (len < 6) { errno = EINVAL; modello[0] = '\0'; return modello; }

    for (tentativi = 0; tentativi < 32; tentativi++) {
        char   nome[64];
        size_t j, ln;

        tmp_componi(nome, sizeof(nome));
        ln = strlen(nome);
        for (j = 0; j < 6; j++)
            modello[len - 6 + j] = nome[ln - 6 + j];

        if (access(modello, F_OK) != 0) return modello;
    }

    errno = EEXIST;
    modello[0] = '\0';
    return modello;
}

FILE *tmpfile(void)
{
    char  nome[64];
    FILE *f;

    tmp_componi(nome, sizeof(nome));
    f = fopen(nome, "w+");
    if (f == NULL) return NULL;

    /* Su Unix qui si cancella il nome lasciando vivo il descrittore. Il
     * VFS di EX-OS non tiene un file aperto dopo unlink, quindi il file
     * RESTA sul disco e va cancellato da chi lo ha chiesto: e' una
     * differenza che vale la pena sapere, non un dettaglio. */
    return f;
}

/* =============================================================================
 * Interrogazioni sui file
 * ============================================================================= */
int access(const char *path, int modo)
{
    struct stat st;
    long        r;

    /* ! THE PERMISSIONS ARE THE KERNEL'S (SYS_ACCESS 320, 0.397). Until then
     * this said yes to every file that existed, from the days without
     * permissions, and vsftpd's pre-login process, user ftp in a 0555
     * folder of root's, died with "refusing to run with writable root
     * inside chroot()". An older kernel answers ENOSYS: the old answer. */
    if (path == NULL) { errno = EFAULT; return -1; }
    r = _syscall2(320, (uintptr_t)path, (uintptr_t)(unsigned)modo);
    if (r != -ENOSYS) return (int)err_posix(r);
    if (stat(path, &st) != 0) return -1;
    return 0;
}

/* =============================================================================
 * ! chmod, fchmod e umask NON CAMBIANO NIENTE
 *
 * EX-OS non ha utenti, gruppi ne' permessi: l'unico bit che i filesystem
 * montabili tengono davvero e' la sola lettura di FAT, e per quello non
 * c'e' una syscall che lo scriva. Queste tre non sono un'approssimazione
 * di un permesso: sono l'accettazione di una richiesta che non ha dove
 * andare.
 *
 * PERCHE' ESISTONO LO STESSO, dopo che <sys/stat.h> aveva scritto per un
 * anno che dichiararle "vorrebbe dire promettere che cambiano qualcosa".
 * Perche' l'alternativa e' peggiore: bfd chiude ogni file eseguibile che
 * produce con `umask(0); umask(mask); chmod(nome, ...)`, e senza queste
 * tre righe la scelta e' fra rattoppare i sorgenti di terzi uno per uno —
 * e rifarlo a ogni rilascio — oppure non avere binutils. E' la stessa
 * convenzione gia' usata per O_EXCL e O_SYNC in <fcntl.h>: il nome c'e',
 * il commento dice forte che e' inerte.
 *
 * umask ritorna 0, ed e' l'unica delle tre a dire una cosa VERA: zero
 * significa "non maschero niente", che e' esattamente cio' che succede.
 * ============================================================================= */
/* ! DAL 17 AGOSTO 2026 chmod FA QUALCOSA DAVVERO. Era inerte — e il commento
 * qui sopra spiega perche' esisteva comunque: bfd chiude ogni eseguibile che
 * produce con umask/chmod, e senza il nome binutils non si collegava. Adesso
 * c'e' una syscall dietro, e su ext2 i permessi cambiano per davvero.
 *
 * ! SU FAT RENDE 0, NON UN ERRORE, e il contrario di chown: chmod chiede di
 * mettere dei permessi, e su un volume senza permessi lo stato che si ottiene
 * — nessuna restrizione — e' gia' quello. chown chiede di consegnare un file a
 * un altro utente, e QUELLO su FAT non si puo' fare affatto. E' anche il
 * comportamento di Linux su vfat, e il motivo e' concreto: bfd chiude ogni
 * eseguibile che produce con umask/chmod. */
/* -----------------------------------------------------------------------------
 * fb_map — il framebuffer, e solo quello
 *
 * ! NON SERVE ESSERE root NE' UN DRIVER, ed e' il punto: mmio_map() mappa un
 * indirizzo fisico qualunque e per questo e' riservata: con i registri di un
 * dispositivo si arriva al DMA, e col DMA a tutta la RAM. Qui l'indirizzo lo
 * sceglie il kernel, non chi chiama — e a chi attacca resta niente da scegliere.
 *
 * Rende il puntatore, oppure 0 con errno impostato.
 * --------------------------------------------------------------------------- */
void *fb_map(void)
{
    int32_t r = _syscall1(SYS_FB_MAP, 0);

    if (r < 0) { errno = -r; return 0; }
    return (void *)(uintptr_t)(unsigned int)r;
}

int chmod(const char *path, mode_t modo)
{
    int32_t r = _syscall2(SYS_CHMOD, (uintptr_t)path, (uint32_t)modo);

    if (r < 0) { errno = -r; return -1; }
    return 0;
}

int fchmodat(int dirfd, const char *path, mode_t modo, int flag)
{
    if (!path) { errno = EFAULT; return -1; }
    if (flag & ~0x100 /* AT_SYMLINK_NOFOLLOW */) { errno = EINVAL; return -1; }
#ifdef EXOS_DIRFD
    {
        char *p = at_percorso(dirfd, path);
        int   r;

        if (!p) return -1;
        r = chmod(p, modo);
        free(p);
        return r;
    }
#else
    if (dirfd != -100 /* AT_FDCWD */ && path[0] != '/') { errno = ENOSYS; return -1; }
    return chmod(path, modo);
#endif
}

int fchmod(int fd, mode_t modo)
{
    /* (kernel 0.367) a terminal, (0.388) a file for real; pipes and the
     * rest -EOPNOTSUPP: they have no permissions to keep, 0 as Linux */
    int32_t r = _syscall2(SYS_FCHMOD, (uintptr_t)fd, (uint32_t)modo);

    if (r == 0) return 0;
    if (r != -EOPNOTSUPP && r != -ENOSYS) { errno = -r; return -1; }
    if (fsize(fd) < 0) { errno = EBADF; return -1; }
    return 0;
}

/* the program's mask, kept by the kernel (0.388, SYS_UMASK 304) and taken
 * away there from open, mkdir and mknod; an older kernel has none and
 * creates 0644 and 0755 whatever is asked: kept here so that the answer is
 * at least the one set */
mode_t umask(mode_t maschera)
{
    static mode_t vecchio_kernel = 022;
    int32_t r = _syscall1(304, (uint32_t)maschera & 0777u);
    mode_t  v;

    if (r >= 0) return (mode_t)r;
    v = vecchio_kernel;
    vecchio_kernel = maschera & 0777u;
    return v;
}

int isatty(int fd)
{
    unsigned short ws[4];

    /* ioctl risponde ENOTTY su tutto cio' che non e' la console: e'
     * esattamente la domanda, e non serve una syscall nuova. */
    if (ioctl(fd, 0x5413 /* TIOCGWINSZ */, ws) == 0) return 1;
    errno = ENOTTY;
    return 0;
}

/* =============================================================================
 * rename — cambia il NOME, e dalla 0.161 NON copia piu' i dati
 *
 * ! FINO ALLA 0.160 QUESTA FUNZIONE ERA UNA COPIA SEGUITA DA UNA
 * CANCELLAZIONE, e portava il nome di un'altra cosa. Le conseguenze non
 * erano teoriche:
 *   - costava quanto il file, mentre una rinomina vera non muove niente;
 *   - RIALLOCAVA i blocchi, quindi un file contiguo poteva tornare
 *     frammentato — ed e' proprio cio' che rendeva impossibile a
 *     `install` verificare la mappa dei settori prima di dare al kernel
 *     il suo nome definitivo.
 *
 * Ora e' la syscall SYS_RENAME, che riscrive la voce di directory e basta.
 * ! I BLOCCHI NON SI SPOSTANO: e' la garanzia su cui si regge
 * l'installatore.
 *
 * ! DUE DIFFERENZE DA POSIX, dichiarate:
 *   - solo NELLA STESSA DIRECTORY e nello stesso montaggio, ENOSYS per il
 *     resto. Attraversare un montaggio non e' una rinomina: e' una copia
 *     piu' una cancellazione, cioe' un'altra operazione con un altro
 *     costo e un altro modo di fallire;
 *   - NON sostituisce la destinazione: EEXIST. Sostituire vuol dire
 *     cancellare un file che il chiamante non ha nominato come vittima.
 *     Chi vuole sostituire cancella prima, e la perdita e' una scelta.
 * ============================================================================= */
int rename(const char *da, const char *a)
{
    int32_t r;

    if (da == NULL || a == NULL) { errno = EINVAL; return -1; }

    r = _syscall2(SYS_RENAME, (uintptr_t)da, (uintptr_t)a);
    if (r < 0) { errno = -r; return -1; }
    return 0;
}

/* =============================================================================
 * avvio_blocco / avvio_ha_riga — `<driver> -install` e `-remove` (23 ottobre
 * 2026)
 *
 * Ogni driver ha `-install`: scrive in /boot/avvio.sh le righe che lo fanno
 * partire a ogni accensione, e `-remove` le toglie. Le righe stanno in un
 * BLOCCO con un'intestazione fissa:
 *
 *     # -install nv50.drv
 *     # (i commenti del driver)
 *     nv50.drv -avvio
 *
 * che finisce alla prima riga vuota. ! L'INTESTAZIONE E' IL PATTO CON hwconfig:
 * hwconfig riscrive avvio.sh per intero, e i blocchi che cominciano cosi' li
 * riporta avanti tali e quali (riporta_install, bin/hwconfig/hwconfig.c).
 * Senza, un driver installato sparirebbe alla prima configurazione
 * dell'hardware, e nessuno collegherebbe le due cose.
 *
 * Il blocco va prima di `@echo Sistema pronto.` se c'e', se no in fondo. Lo si
 * scrive in un file a parte e poi si sostituisce: un avvio.sh troncato a meta'
 * da una corrente che manca e' una macchina che non si accende piu' bene.
 * ============================================================================= */
#define AVVIO_SH        "/boot/avvio.sh"
#define AVVIO_MAX       (64u * 1024u)

int file_sostituisci(const char *path, const char *testo, unsigned int k);
uid_t getuid(void);

/* il testo di avvio.sh, terminato da '\0'; NULL se non si legge */
static char *avvio_leggi(unsigned int *n)
{
    int   fd = open(AVVIO_SH, O_RDONLY);
    char *b;
    long  r;

    if (fd < 0) return NULL;
    b = malloc(AVVIO_MAX + 1);
    if (!b) { close(fd); errno = ENOMEM; return NULL; }
    r = read(fd, b, AVVIO_MAX);
    close(fd);
    if (r < 0) { free(b); return NULL; }
    b[r] = '\0';
    *n = (unsigned int)r;
    return b;
}

/* 1 se la riga che comincia in t e' l'intestazione del blocco di nome */
static int avvio_e_intestazione(const char *t, const char *nome)
{
    unsigned int l = (unsigned int)strlen(nome);

    if (strncmp(t, "# -install ", 11) != 0 || strncmp(t + 11, nome, l) != 0) return 0;
    return t[11 + l] == '\n' || t[11 + l] == '\0' || t[11 + l] == ' ' || t[11 + l] == ':';
}

int avvio_ha_riga(const char *inizio)
{
    unsigned int n, l = (unsigned int)strlen(inizio);
    char *b = avvio_leggi(&n), *t;
    int   si = 0;

    if (!b) return 0;
    for (t = b; *t; ) {
        if (strncmp(t, inizio, l) == 0) { si = 1; break; }
        while (*t && *t != '\n') t++;
        if (*t) t++;
    }
    free(b);
    return si;
}

int avvio_blocco(const char *nome, const char *righe)
{
    unsigned int n, da = 0, a = 0, dove, k;
    char *b, *nuovo, *t;
    int   c_era = 0, fd;

    if (nome == NULL || nome[0] == '\0') { errno = EINVAL; return -1; }
    b = avvio_leggi(&n);
    if (!b) return -1;

    /* il blocco di adesso: [da, a), con la riga vuota che lo precede */
    for (t = b; *t; ) {
        if (avvio_e_intestazione(t, nome)) {
            char *f = t;

            while (*f && *f != '\n') {              /* fino alla riga vuota */
                while (*f && *f != '\n') f++;
                if (*f) f++;
                if (*f == '\n' || strncmp(f, "@echo Sistema pronto", 20) == 0) break;
            }
            da = (unsigned int)(t - b);
            a  = (unsigned int)(f - b);
            if (da >= 2 && b[da - 1] == '\n' && b[da - 2] == '\n') da--;
            c_era = 1;
            break;
        }
        while (*t && *t != '\n') t++;
        if (*t) t++;
    }
    if (!c_era && righe == NULL) { free(b); return 0; }

    nuovo = malloc(AVVIO_MAX + 1);
    if (!nuovo) { free(b); errno = ENOMEM; return -1; }

    /* senza il blocco vecchio */
    k = 0;
    memcpy(nuovo, b, c_era ? da : n);
    k = c_era ? da : n;
    if (c_era) { memcpy(nuovo + k, b + a, n - a); k += n - a; }
    nuovo[k] = '\0';

    if (righe != NULL) {
        char         blocco[2048];
        unsigned int lb;

        snprintf(blocco, sizeof(blocco), "\n# -install %s\n%s", nome, righe);
        lb = (unsigned int)strlen(blocco);
        if (lb && blocco[lb - 1] != '\n' && lb + 1 < sizeof(blocco)) { blocco[lb++] = '\n'; blocco[lb] = '\0'; }
        if (k + lb + 1 > AVVIO_MAX) { free(b); free(nuovo); errno = E2BIG; return -1; }

        /* prima dell'ultimo `@echo Sistema pronto.`, se c'e' */
        dove = k;
        for (t = nuovo; *t; ) {
            if (strncmp(t, "@echo Sistema pronto", 20) == 0) dove = (unsigned int)(t - nuovo);
            while (*t && *t != '\n') t++;
            if (*t) t++;
        }
        if (dove == k && k > 0 && nuovo[k - 1] != '\n') { nuovo[k++] = '\n'; nuovo[k] = '\0'; dove = k; }
        /* il blocco comincia con '\n': prima di @echo si lascia anche dopo una
         * riga vuota, perche' la fine del blocco sia una riga vuota */
        memmove(nuovo + dove + lb + (dove < k ? 1 : 0), nuovo + dove, k - dove + 1);
        memcpy(nuovo + dove, blocco, lb);
        if (dove < k) nuovo[dove + lb] = '\n';
        k += lb + (dove < k ? 1 : 0);
        /* due righe vuote di fila dove il blocco si e' appoggiato: una */
        if (dove >= 1 && nuovo[dove - 1] == '\n' && dove >= 2 && nuovo[dove - 2] == '\n') {
            memmove(nuovo + dove - 1, nuovo + dove, k - dove + 1);
            k--;
        }
    }

    if (k == n && memcmp(nuovo, b, n) == 0) { free(b); free(nuovo); return 0; }
    free(b);
    fd = file_sostituisci(AVVIO_SH, nuovo, k);
    free(nuovo);
    return fd;
}

/* =============================================================================
 * driver_installa & co. — `-install` / `-remove` for every driver (voce 24,
 * 17 novembre 2026). Three places, the user's choice of 17/11:
 *   - a block in avvio.sh (avvio_blocco), for who starts after the system;
 *   - one line in the network chain, before `ip.drv &`: the card has to be
 *     there before the stack and dhcp;
 *   - a key of [modules] in kernel.cfg, for the sound (as `audio -i`).
 * And the parts of the system say who starts them, without touching a file.
 *
 * ! A LINE THAT hwconfig WROTE COUNTS. ehci.drv, sis.drv, the network card
 * are already in avvio.sh as plain lines: -install there says so instead of
 * starting the driver twice, and -remove comments that line out.
 * ============================================================================= */

/* 1 if the line at t starts the driver nome: "nome", "/dev/nome" or
 * "/rdboot/dev/nome", then a blank, '&' or the end of the line */
static int riga_avvia(const char *t, const char *nome)
{
    unsigned int l = (unsigned int)strlen(nome);
    char c;

    while (*t == ' ' || *t == '\t') t++;
    if (strncmp(t, "/rdboot/dev/", 12) == 0) t += 12;
    else if (strncmp(t, "/dev/", 5) == 0) t += 5;
    if (strncmp(t, nome, l) != 0) return 0;
    c = t[l];
    return c == ' ' || c == '\t' || c == '&' || c == '\n' || c == '\0' || c == '\r';
}

/* the offset of the first live line (not a comment) of b that starts nome;
 * -1 if none. *num = its number, from 1 */
static int riga_di(const char *b, const char *nome, unsigned int *num)
{
    const char  *t;
    unsigned int r = 1;

    for (t = b; *t; r++) {
        if (riga_avvia(t, nome)) { if (num) *num = r; return (int)(t - b); }
        while (*t && *t != '\n') t++;
        if (*t) t++;
    }
    return -1;
}

/* the marker above a line written by driver_installa_prima */
static void segno_prima(char *s, unsigned int n, const char *nome)
{
    snprintf(s, n, "# `%s -remove` toglie la riga qui sotto.\n", nome);
}

/* write testo[0..k) in place of path, through path.nuovo: a file cut in half
 * by a power cut is a machine that does not start well. 1 written, -1 errno */
int file_sostituisci(const char *path, const char *testo, unsigned int k)
{
    char *nuovo = malloc(strlen(path) + 7);
    int   fd, rc = -1;
    long  w;

    if (!nuovo) { errno = ENOMEM; return -1; }
    strcpy(nuovo, path);
    strcat(nuovo, ".nuovo");
    unlink(nuovo);
    fd = open(nuovo, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) {
        w = write(fd, testo, k);
        close(fd);
        if (w != (long)k) { unlink(nuovo); errno = EIO; }
        else if (unlink(path) == 0 && rename(nuovo, path) == 0) rc = 1;
    }
    free(nuovo);
    return rc;
}

/* -remove on a line not in a block: the marker and the line go, a plain line
 * of hwconfig is commented out. 1 done, 0 none, -1 errno */
static int togli_riga(const char *nome)
{
    unsigned int n, num;
    char *b = avvio_leggi(&n), *nuovo, segno[160];
    int   at, da, k;

    if (!b) return -1;
    at = riga_di(b, nome, &num);
    if (at < 0) { free(b); return 0; }
    nuovo = malloc(n + 128);
    if (!nuovo) { free(b); errno = ENOMEM; return -1; }
    segno_prima(segno, sizeof(segno), nome);
    da = at;
    if (at >= (int)strlen(segno)) {
        int p = at - (int)strlen(segno);
        if ((p == 0 || b[p - 1] == '\n') && strncmp(b + p, segno, strlen(segno)) == 0) da = p;
    }
    memcpy(nuovo, b, (unsigned int)da);
    k = da;
    if (da == at) {                 /* hwconfig's: commented out, not deleted */
        k += snprintf(nuovo + k, 128, "# tolto da `%s -remove`: ", nome);
        memcpy(nuovo + k, b + at, n - (unsigned int)at);
        k += (int)n - at;
    } else {
        const char *f = b + at;
        while (*f && *f != '\n') f++;
        if (*f) f++;
        memcpy(nuovo + k, f, n - (unsigned int)(f - b));
        k += (int)(n - (unsigned int)(f - b));
    }
    free(b);
    k = file_sostituisci(AVVIO_SH, nuovo, (unsigned int)k);
    free(nuovo);
    return k;
}

int driver_installa(const char *nome, const char *righe, int togli)
{
    unsigned int n, num = 0;
    char *b;
    int   rc;

    if (getuid() != 0) { printf("%s: -install e -remove solo da root\n", nome); return 1; }
    rc = avvio_blocco(nome, NULL);
    if (rc < 0) goto guasto;
    if (togli) {
        int r2 = togli_riga(nome);
        if (r2 < 0) goto guasto;
        if (rc == 0 && r2 == 0) printf("%s: non era in /boot/avvio.sh\n", nome);
        else printf("%s: tolto da /boot/avvio.sh, dal prossimo avvio\n", nome);
        return 0;
    }
    b = avvio_leggi(&n);
    if (b && riga_di(b, nome, &num) >= 0) {
        free(b);
        printf("%s: gia' in /boot/avvio.sh (riga %u, scritta da hwconfig o a mano)\n", nome, num);
        return 0;
    }
    free(b);
    if (avvio_blocco(nome, righe) < 0) goto guasto;
    printf("%s: in /boot/avvio.sh, dal prossimo avvio. `%s -remove` lo toglie.\n", nome, nome);
    return 0;
guasto:
    printf("%s: non riesco a scrivere /boot/avvio.sh (errno %d)\n", nome, errno);
    return 1;
}

int driver_installa_prima(const char *nome, const char *comando, const char *prima_di,
                          const char *senza, int togli)
{
    unsigned int n, num = 0, k;
    char *b, *nuovo, segno[160];
    int   at;

    if (togli || getuid() != 0) return driver_installa(nome, NULL, togli);
    if (avvio_blocco(nome, NULL) < 0) goto guasto;
    b = avvio_leggi(&n);
    if (!b) goto guasto;
    if (riga_di(b, nome, &num) >= 0) {
        free(b);
        printf("%s: gia' in /boot/avvio.sh (riga %u, scritta da hwconfig o a mano)\n", nome, num);
        return 0;
    }
    at = riga_di(b, prima_di, NULL);
    if (at < 0) {                   /* no chain yet: a block with all of it */
        free(b);
        return driver_installa(nome, senza, 0);
    }
    segno_prima(segno, sizeof(segno), nome);
    nuovo = malloc(n + strlen(segno) + strlen(comando) + 2);
    if (!nuovo) { free(b); errno = ENOMEM; goto guasto; }
    memcpy(nuovo, b, (unsigned int)at);
    k = (unsigned int)at;
    k += (unsigned int)sprintf(nuovo + k, "%s%s\n", segno, comando);
    memcpy(nuovo + k, b + at, n - (unsigned int)at);
    k += n - (unsigned int)at;
    free(b);
    at = file_sostituisci(AVVIO_SH, nuovo, k);
    free(nuovo);
    if (at < 0) goto guasto;
    printf("%s: in /boot/avvio.sh prima di %s, dal prossimo avvio. `%s -remove` lo toglie.\n",
           nome, prima_di, nome);
    return 0;
guasto:
    printf("%s: non riesco a scrivere /boot/avvio.sh (errno %d)\n", nome, errno);
    return 1;
}

int driver_installa_rete(const char *nome, int togli)
{
    char comando[64], senza[640];

    snprintf(comando, sizeof(comando), "%s &", nome);
    /* (voce 101) a driver drives every card of its model, each with its
     * reteN, and ip.drv uses them all. Two models installed this way start
     * together and may swap rete0 and rete1 between boots: hwconfig writes
     * `netdetect -c` instead, which starts them in a fixed order. */
    snprintf(senza, sizeof(senza),
             "# La rete su questa scheda: il driver, lo stack, l'indirizzo dal\n"
             "# DHCP. `%s -remove` toglie questo blocco.\n"
             "%s"
             "%s &\n"
             "ip.drv &\n"
             "dhcp\n",
             nome, (avvio_ha_riga("pci.drv") || avvio_ha_riga("/dev/pci.drv")) ? "" : "pci.drv &\n",
             nome);
    return driver_installa_prima(nome, comando, "ip.drv", senza, togli);
}

#define KERNEL_CFG      "/boot/kernel.cfg"

/* 1 if the line at t (blanks skipped) is the key chiave: then '=' or a blank */
static int e_chiave(const char *t, const char *chiave)
{
    unsigned int l = (unsigned int)strlen(chiave);

    if (strncmp(t, chiave, l) != 0) return 0;
    return t[l] == ' ' || t[l] == '\t' || t[l] == '=';
}

/* 1 if pat is in [s, f) */
static int in_riga(const char *s, const char *f, const char *pat)
{
    unsigned int l = (unsigned int)strlen(pat);

    for (; s + l <= f; s++) if (strncmp(s, pat, l) == 0) return 1;
    return 0;
}

int driver_installa_modulo(const char *nome, const char *chiave, const char *valore, int togli)
{
    int   fd, in_mod = 0, fatto = 0, ha_mod = 0, prima_c = 0;
    long  r;
    char *b, *nuovo, *t;
    unsigned int n, k = 0, extra, prima = 0;

    if (getuid() != 0) { printf("%s: -install e -remove solo da root\n", nome); return 1; }
    fd = open(KERNEL_CFG, O_RDONLY);
    if (fd < 0) { printf("%s: non riesco a leggere %s\n", nome, KERNEL_CFG); return 1; }
    b = malloc(AVVIO_MAX + 1);
    if (!b) { close(fd); printf("%s: memoria finita\n", nome); return 1; }
    r = read(fd, b, AVVIO_MAX);
    close(fd);
    if (r < 0) { free(b); printf("%s: non riesco a leggere %s\n", nome, KERNEL_CFG); return 1; }
    n = (unsigned int)r;
    b[n] = '\0';
    extra = 256 + (unsigned int)strlen(chiave) + (valore ? (unsigned int)strlen(valore) : 0);
    nuovo = malloc(n + extra + 1);
    if (!nuovo) { free(b); printf("%s: memoria finita\n", nome); return 1; }

    for (t = b; *t; ) {
        char       *f = t, *s = t;
        unsigned int l;

        while (*f && *f != '\n') f++;
        if (*f) f++;
        l = (unsigned int)(f - t);
        while (*s == ' ' || *s == '\t') s++;
        if (*s == '[') {
            in_mod = strncmp(s, "[modules]", 9) == 0;
            if (in_mod) ha_mod = 1;
            memcpy(nuovo + k, t, l); k += l;
            if (in_mod && !togli && !fatto) {   /* right under the header */
                if (k && nuovo[k - 1] != '\n') nuovo[k++] = '\n';
                k += (unsigned int)sprintf(nuovo + k,
                        "# Lo ha scritto `%s -install`; `%s -remove` lo toglie.\n"
                        "%-11s = %s\n", nome, nome, chiave, valore);
                fatto = 1;
            }
        } else if (in_mod && e_chiave(s, chiave) && !(togli && valore && !in_riga(s, f, valore))) {
            /* -remove takes only its own value: hdaudio does not take the sb */
            /* the old one goes, with the comment that wrote it */
            if (prima_c) k = prima;
            fatto = 1;
        } else {
            prima = k;
            prima_c = s[0] == '#' && (in_riga(s, f, "-install`") || in_riga(s, f, "`audio -i`"));
            memcpy(nuovo + k, t, l); k += l;
        }
        t = f;
    }
    if (!togli && !fatto) {
        if (k && nuovo[k - 1] != '\n') nuovo[k++] = '\n';
        k += (unsigned int)sprintf(nuovo + k, "%s"
                "# Lo ha scritto `%s -install`; `%s -remove` lo toglie.\n"
                "%-11s = %s\n", ha_mod ? "" : "\n[modules]\n", nome, nome, chiave, valore);
    }
    if (togli && !fatto) {
        free(b); free(nuovo);
        printf("%s: non era in %s\n", nome, KERNEL_CFG);
        return 0;
    }
    /* ! THE OLD FILE IS KEPT, the rule of hwconfig and audio -i */
    fd = open(KERNEL_CFG ".bak", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) { if (write(fd, b, n) != (long)n) { /* the .bak is a courtesy */ } close(fd); }
    free(b);
    r = file_sostituisci(KERNEL_CFG, nuovo, k);
    free(nuovo);
    if (r < 0) {
        printf("%s: non riesco a scrivere %s (errno %d): da CD o floppy la radice\n"
               "       e' in sola lettura, si installa sul sistema installato\n", nome, KERNEL_CFG, errno);
        return 1;
    }
    if (togli) printf("%s: tolto da [modules] di %s, dal prossimo avvio\n", nome, KERNEL_CFG);
    else       printf("%s: in [modules] di %s (%s = %s), dal prossimo avvio\n",
                      nome, KERNEL_CFG, chiave, valore);
    return 0;
}

int driver_chi_accende(const char *nome, const char *chi)
{
    printf("%s: niente da installare: %s\n", nome, chi);
    return 0;
}

#ifdef EXOS_LIBC_SO
/* =============================================================================
 * Segnali: ci sono i nomi, non c'e' la consegna
 *
 * EX-OS non ha segnali. Dichiararli comunque serve a far COMPILARE codice
 * che li usa per casi che qui non si presentano (un compilatore installa
 * un gestore di SIGSEGV per stampare "internal compiler error"), senza
 * fingere che funzionino: signal() registra e ritorna il gestore
 * precedente, e nessuno lo chiamera' mai — tranne raise(), che lo invoca
 * direttamente perche' e' l'unico caso in cui il mittente e' il processo
 * stesso.
 * ============================================================================= */
static void (*g_segnali[SIG_MAX])(int);

void (*signal(int sig, void (*gestore)(int)))(int)
{
    void (*prec)(int);

    if (sig <= 0 || sig >= SIG_MAX) { errno = EINVAL; return SIG_ERR; }

    prec = g_segnali[sig];
    g_segnali[sig] = gestore;
    return (prec == NULL) ? SIG_DFL : prec;
}

int raise(int sig)
{
    if (sig <= 0 || sig >= SIG_MAX) { errno = EINVAL; return -1; }

    if (g_segnali[sig] != NULL && g_segnali[sig] != SIG_IGN &&
        g_segnali[sig] != SIG_DFL) {
        g_segnali[sig](sig);
        return 0;
    }

    if (g_segnali[sig] == SIG_IGN) return 0;

    /* Comportamento predefinito: per i segnali fatali si esce, per gli
     * altri non succede niente. E' la sola parte che si puo' onorare
     * davvero senza un sistema di segnali. */
    if (sig == SIGABRT || sig == SIGSEGV || sig == SIGILL || sig == SIGFPE) {
        fprintf(stderr, "%s\n", strsignal(sig));
        exit(128 + sig);
    }
    return 0;
}

/* ! MANDARE UN SEGNALE PERO' SI PUO', anche da qui (22 ottobre 2026, /bin/kill
 * nel sistema di base): e' una chiamata al kernel e non chiede niente ai
 * gestori di chi la fa. Chi lo riceve lo tratta con la sua libc - un processo
 * qualunque, per SIGKILL e SIGTERM, muore. Stessa funzione di libc.a. */
int kill(int pid, int sig)
{
    int32_t r;

    if (pid <= 0) { errno = (pid == 0 || pid == -1) ? EPERM : ESRCH; return -1; }
    r = _syscall2(SYS_SEG_MANDA, (uint32_t)pid, (uint32_t)sig);
    if (r < 0) { errno = -r; return -1; }
    return 0;
}

#else /* libc.a: signals delivered by the kernel */
/* =============================================================================
 * SIGNALS, DELIVERED BY THE KERNEL (kernel 0.227, @SEGNALI)
 *
 * The kernel knows, per signal, only "default / ignore / caught" with the
 * flags and the extra mask, plus ONE entry point: __exos_segnale_entra below.
 * The handlers are here, in g_azioni. When a signal comes the kernel writes a
 * SegTelaio on the stack (the interrupted registers, siginfo, ucontext) and
 * jumps to the entry point with ESP on it; the entry point saves the FPU,
 * calls the handler through __exos_segnale_esegui, restores the FPU and asks
 * the kernel to resume the interrupted code (SYS_SEG_RITORNO).
 *
 * ! THE FPU IS SAVED HERE, NOT BY THE KERNEL: FNSAVE in ring 3 is allowed and
 * costs the kernel nothing. It is done in assembly BEFORE any C runs, since
 * compiled code may use the x87 anywhere; FNSAVE also resets the unit, so the
 * handler starts from a clean state. 108 bytes: FNSAVE, not FXSAVE, because
 * the baseline is the Pentium MMX (MMX registers are the x87 ones).
 *
 * ! ONLY IN libc.a, like the sockets: the libc.so on the floppy has no room.
 * There, signal() and raise() are the old ones above.
 * ============================================================================= */

/* ! DUPLICATED BY HAND from kernel/include/syscall.h. */
typedef struct {
    uint32_t tipo;          /* 0 default, 1 ignore, 2 caught */
    uint32_t flag;
    uint32_t maschera;
    uint32_t ingresso;
} SegAzione;

typedef struct {
    uint32_t    sig;
    siginfo_t  *info;
    ucontext_t *contesto;
    uint32_t    riservato;
    siginfo_t   si;
    ucontext_t  uc;
} SegTelaio;

static struct sigaction g_azioni[SIG_MAX];

void __exos_segnale_esegui(SegTelaio *t, void *fpu);

/* Riallinea la pila a 16 per il gestore (vedi filo_trampolino). */
__attribute__((force_align_arg_pointer))
void __exos_segnale_esegui(SegTelaio *t, void *fpu)
{
    struct sigaction *a;

    if (t->sig == 0 || t->sig >= SIG_MAX) return;
    a = &g_azioni[t->sig];
    t->uc.uc_mcontext.fpregs = fpu;

    if (a->sa_flags & SA_SIGINFO) {
        if (a->sa_sigaction) a->sa_sigaction((int)t->sig, t->info, t->contesto);
    } else if (a->sa_handler != SIG_DFL && a->sa_handler != SIG_IGN) {
        a->sa_handler((int)t->sig);
    }
    /* SA_RESETHAND: the kernel has already gone back to SIG_DFL; the copy
     * here follows, so sigaction(sig, NULL, &old) tells the truth. */
    if (a->sa_flags & SA_RESETHAND) {
        a->sa_handler = SIG_DFL;
        a->sa_flags   = 0;
    }
}

/* ESP -> SegTelaio (16-byte aligned by the kernel). 112 = 108 of FNSAVE
 * rounded to 16, so the call below happens with ESP aligned as the i386
 * ABI wants. */
#if !defined(__x86_64__)
__asm__(
".text\n"
".globl __exos_segnale_entra\n"
".type __exos_segnale_entra, @function\n"
"__exos_segnale_entra:\n"
"    movl  %esp, %esi\n"            /* esi = the frame (callee-saved) */
"    subl  $112, %esp\n"
"    fnsave (%esp)\n"
"    movl  %esp, %edi\n"            /* edi = the FPU image */
"    subl  $8, %esp\n"
"    pushl %edi\n"
"    pushl %esi\n"
"    call  __exos_segnale_esegui\n"
"    addl  $16, %esp\n"
"    frstor (%edi)\n"
"    movl  8(%esi), %ebx\n"         /* SegTelaio.contesto */
"    movl  $167, %eax\n"            /* SYS_SEG_RITORNO */
"    int   $0x80\n"
"    hlt\n"                         /* never: seg_ritorno does not come back */
".size __exos_segnale_entra, .-__exos_segnale_entra\n"
);
#else
/* @EXOS-64. RSP -> SegTelaio, allineato a 16 dal kernel (che ha gia' saltato
 * la zona rossa di chi e' stato interrotto). Qui lo stato da mettere da parte
 * e' quello di FXSAVE - x87 e SSE insieme, 512 byte, in un posto allineato a
 * 16: il codice compilato per x86-64 usa i registri SSE ovunque, e un gestore
 * che li sporca senza che nessuno li rimetta rompe il programma interrotto
 * nel modo piu' difficile da ritrovare. RBX e R12 tengono il telaio e lo
 * stato attraverso la chiamata (il C li conserva); i registri del programma
 * li rimette poi il kernel dal contesto, tutti. */
__asm__(
".text\n"
".globl __exos_segnale_entra\n"
".type __exos_segnale_entra, @function\n"
"__exos_segnale_entra:\n"
"    movq  %rsp, %rbx\n"           /* rbx = the frame */
"    subq  $512, %rsp\n"
"    fxsave (%rsp)\n"
"    movq  %rsp, %r12\n"           /* r12 = the FPU/SSE image */
"    movq  %rbx, %rdi\n"
"    movq  %r12, %rsi\n"
"    call  __exos_segnale_esegui\n"
"    fxrstor (%r12)\n"
"    movq  16(%rbx), %rbx\n"       /* SegTelaio.contesto */
"    movl  $167, %eax\n"           /* SYS_SEG_RITORNO */
"    int   $0x80\n"
"    hlt\n"
".size __exos_segnale_entra, .-__exos_segnale_entra\n"
);
#endif
extern void __exos_segnale_entra(void);

int sigemptyset(sigset_t *s) { if (!s) { errno = EINVAL; return -1; } *s = 0; return 0; }
int sigfillset(sigset_t *s)  { if (!s) { errno = EINVAL; return -1; } *s = ~0u; return 0; }

int sigaddset(sigset_t *s, int sig)
{
    if (!s || sig <= 0 || sig >= SIG_MAX) { errno = EINVAL; return -1; }
    *s |= 1u << sig;
    return 0;
}

int sigdelset(sigset_t *s, int sig)
{
    if (!s || sig <= 0 || sig >= SIG_MAX) { errno = EINVAL; return -1; }
    *s &= ~(1u << sig);
    return 0;
}

int sigismember(const sigset_t *s, int sig)
{
    if (!s || sig <= 0 || sig >= SIG_MAX) { errno = EINVAL; return -1; }
    return (*s >> sig) & 1u;
}

int sigaction(int sig, const struct sigaction *nuova, struct sigaction *prima)
{
    SegAzione k;
    int32_t   r;

    if (sig <= 0 || sig >= SIG_MAX) { errno = EINVAL; return -1; }
    if (prima) *prima = g_azioni[sig];
    if (!nuova) return 0;

    k.tipo     = (nuova->sa_handler == SIG_IGN) ? 1
               : (nuova->sa_handler == SIG_DFL && !(nuova->sa_flags & SA_SIGINFO)) ? 0
               : 2;
    k.flag     = (uint32_t)nuova->sa_flags;
    k.maschera = nuova->sa_mask;
    k.ingresso = (uint32_t)(uintptr_t)__exos_segnale_entra;

    /* The table first: a signal that comes the instant the kernel is told
     * must find its handler already here. */
    {
        struct sigaction vecchia = g_azioni[sig];

        g_azioni[sig] = *nuova;
        r = _syscall3(SYS_SEG_AZIONE, (uint32_t)sig, (uintptr_t)&k, 0);
        if (r < 0) {
            g_azioni[sig] = vecchia;
            errno = -r;
            return -1;
        }
    }
    return 0;
}

/* BSD semantics, as on glibc: the handler stays installed, and a signal is
 * blocked while its own handler runs. */
void (*signal(int sig, void (*gestore)(int)))(int)
{
    struct sigaction a, prima;

    memset(&a, 0, sizeof(a));
    a.sa_handler = gestore;
    a.sa_flags   = SA_RESTART;
    if (sigaction(sig, &a, &prima) < 0) return SIG_ERR;
    return (prima.sa_flags & SA_SIGINFO) ? (void (*)(int))prima.sa_sigaction
                                         : prima.sa_handler;
}

int sigprocmask(int come, const sigset_t *nuova, sigset_t *prima)
{
    int32_t r = _syscall3(SYS_SEG_MASCHERA, (uint32_t)come,
                          (uintptr_t)nuova, (uintptr_t)prima);
    if (r < 0) { errno = -r; return -1; }
    return 0;
}

int sigaltstack(const stack_t *nuova, stack_t *prima)
{
    int32_t r = _syscall2(SYS_SEG_PILA, (uintptr_t)nuova,
                          (uintptr_t)prima);
    if (r < 0) { errno = -r; return -1; }
    return 0;
}

/* pid > 0 only: EX-OS has no process groups, so 0 and the negative forms
 * have nobody to name. (0.388) Through SYS_SEG_CODA: the receiver's
 * siginfo says SI_USER and who sent it; an older kernel: the old call. */
#define SYS_SEG_CODA         305
#define SYS_SEG_ATTENDI_INFO 306
#define SYS_TIMER            307
/* ! DUPLICATED FROM kernel/include/syscall.h: keep identical */
typedef struct {
    int32_t  codice;
    uint32_t vuoto;
    uint64_t valore;
} SegCoda;

int kill(int pid, int sig)
{
    SegCoda c;
    int32_t r;

    if (pid <= 0) { errno = (pid == 0 || pid == -1) ? EPERM : ESRCH; return -1; }
    memset(&c, 0, sizeof(c));                   /* codice SI_USER */
    r = _syscall3(SYS_SEG_CODA, (uint32_t)pid, (uint32_t)sig, (uintptr_t)&c);
    if (r == -ENOSYS) r = _syscall2(SYS_SEG_MANDA, (uint32_t)pid, (uint32_t)sig);
    if (r < 0) { errno = -r; return -1; }
    return 0;
}

/* ! THE HANDLER HAS RUN WHEN raise() RETURNS, as POSIX requires: the signal
 * becomes pending on this thread and the kernel delivers it on the way out
 * of this very syscall. */
int raise(int sig)
{
    int32_t r;

    if (sig <= 0 || sig >= SIG_MAX) { errno = EINVAL; return -1; }

    /* The old libc said why it was dying; the kernel only logs it. */
    if (g_azioni[sig].sa_handler == SIG_DFL &&
        !(g_azioni[sig].sa_flags & SA_SIGINFO) &&
        (sig == SIGABRT || sig == SIGSEGV || sig == SIGILL || sig == SIGFPE ||
         sig == SIGBUS)) {
        sigset_t m = 0;
        sigprocmask(SIG_BLOCK, NULL, &m);
        if (!(m & (1u << sig))) fprintf(stderr, "%s\n", strsignal(sig));
    }

    r = _syscall2(SYS_SEG_MANDA, 0, (uint32_t)sig);
    if (r < 0) { errno = -r; return -1; }
    return 0;
}

/* sigsetjmp saves the mask if asked, then becomes setjmp (a tail jump: the
 * return address and env are still where setjmp looks for them). */
#if defined(__x86_64__)
/* @EXOS-64: env in RDI, «salva la maschera» in ESI. Le prime otto parole sono
 * il jmp_buf, la nona dice se la maschera c'e', la decima e' la maschera. */
#define SJ_C_E      8
#define SJ_MASCHERA 9
__asm__(
".text\n"
".globl sigsetjmp\n"
".type sigsetjmp, @function\n"
"sigsetjmp:\n"
"    movslq %esi, %rax\n"
"    movq  %rax, 64(%rdi)\n"
"    testl %esi, %esi\n"
"    jz    1f\n"
"    pushq %rbx\n"
"    leaq  72(%rdi), %rdx\n"       /* &env[9] */
"    movq  $0, (%rdx)\n"
"    xorl  %ecx, %ecx\n"
"    xorl  %ebx, %ebx\n"
"    movl  $166, %eax\n"           /* SYS_SEG_MASCHERA: only read */
"    int   $0x80\n"
"    popq  %rbx\n"
"1:  jmp   setjmp\n"
".size sigsetjmp, .-sigsetjmp\n"
);
#else
#define SJ_C_E      6
#define SJ_MASCHERA 7
__asm__(
".text\n"
".globl sigsetjmp\n"
".type sigsetjmp, @function\n"
"sigsetjmp:\n"
"    movl  4(%esp), %eax\n"
"    movl  8(%esp), %ecx\n"
"    movl  %ecx, 24(%eax)\n"
"    testl %ecx, %ecx\n"
"    jz    1f\n"
"    pushl %ebx\n"
"    leal  28(%eax), %edx\n"        /* &env[7] */
"    xorl  %ecx, %ecx\n"
"    movl  $166, %eax\n"            /* SYS_SEG_MASCHERA: only read */
"    movl  %ecx, %ebx\n"
"    int   $0x80\n"
"    popl  %ebx\n"
"1:  jmp   setjmp\n"
".size sigsetjmp, .-sigsetjmp\n"
);
#endif

void siglongjmp(sigjmp_buf env, int val)
{
    if (env[SJ_C_E]) sigprocmask(SIG_SETMASK, (const sigset_t *)&env[SJ_MASCHERA], NULL);
    longjmp(env, val);
}


/* ! libc.a only, like the rest: 176 bytes were enough to fill the floppy
 * (29 September 2026, "Disk full" copying libc.so). */
int mprotect(void *addr, size_t lung, int prot)
{
    int32_t r = _syscall3(SYS_MPROTECT, (uintptr_t)addr,
                          (uint32_t)lung, (uint32_t)prot);
    mm_dice("mprotect", (uint32_t)(uintptr_t)addr, (uint32_t)lung, (uint32_t)prot, r);
    if (r < 0) { errno = -r; return -1; }
    return 0;
}
#endif /* EXOS_LIBC_SO */

/* `char *` e non `const char *` per la stessa ragione di strerror: e' la
 * firma dello standard, ed e' quella che il codice di terzi ridichiara. */
char *strsignal(int sig)
{
    switch (sig) {
        case SIGHUP:  return "Interruzione della linea";
        case SIGINT:  return "Interruzione da tastiera";
        case SIGQUIT: return "Uscita richiesta";
        case SIGILL:  return "Istruzione non valida";
        case SIGABRT: return "Interruzione anomala";
        case SIGFPE:  return "Errore aritmetico";
        case SIGKILL: return "Terminato";
        case SIGSEGV: return "Accesso a memoria non valido";
        case SIGPIPE: return "Scrittura su una pipe senza lettori";
        case SIGALRM: return "Sveglia";
        case SIGTERM: return "Terminazione richiesta";
        default:      return "Segnale sconosciuto";
    }
}

/* =============================================================================
 * setlocale: "C" (also "POSIX"), "C.UTF-8" and every NAME.UTF-8 (1 December
 * 2026; the names since voce 180 H, 15 December 2026)
 *
 * They differ only in LC_CTYPE (see mbstowcs): dates, numbers, money and
 * collation are POSIX's in all of them, as in glibc's C.UTF-8.
 * ! it_IT.UTF-8, en_US.utf8, de_DE.UTF-8@euro... ARE ACCEPTED, as musl does:
 * LC_CTYPE is UTF-8, the rest keeps C's data (no Italian dates or decimal
 * comma are pretended), and the NAME given is what setlocale answers. That
 * is what translations need: gettext (GTK, GIMP, ExOffice) reads the name
 * of LC_MESSAGES and translates nothing while it says "C"; until now
 * setlocale(LC_ALL, "") with LANG=it_IT.UTF-8 answered NULL and every
 * program stayed in English with "locale not supported by C library".
 * A name with another codeset (it_IT, it_IT.ISO-8859-1) is still refused
 * with NULL, as glibc for a locale that is not installed: its bytes are not
 * UTF-8, and saying yes would make mbstowcs read them wrong.
 * "" reads LC_ALL, then LC_<category>, then LANG, as POSIX says.
 * LC_ALL with mixed categories answers glibc's composite form, and takes it
 * back (a program saves setlocale(LC_ALL, NULL) and restores it).
 * ============================================================================= */
/* the numbers of libc.h's LC_*, which this file does not include */
enum { LOC_ALL = 0, LOC_COLLATE, LOC_CTYPE, LOC_MONETARY, LOC_NUMERIC, LOC_TIME, LOC_MESSAGES };
static unsigned char g_loc[7];           /* per category (1..6): 1 = UTF-8 */
static const char   *g_loc_nome[7];      /* per category: its name, NULL = "C" */
static const char *const g_loc_cat[7] = { "LC_ALL", "LC_COLLATE", "LC_CTYPE",
    "LC_MONETARY", "LC_NUMERIC", "LC_TIME", "LC_MESSAGES" };

void *memchr(const void *s, int c, size_t n);

static int loc_ugualei(const char *a, const char *b, size_t l)    /* ASCII, no case */
{
    size_t i;

    for (i = 0; i < l; i++) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
        if (x != y) return 0;
    }
    return 1;
}

/* 0 "C", 1 UTF-8 (C.UTF-8 or LANG_TERRITORY.UTF-8[@modifier]), -1 none of
 * ours */
static int loc_nome(const char *n, size_t l)
{
    const char *punto, *chi;
    size_t      lc, i;

    if ((l == 1 && n[0] == 'C') || (l == 5 && !strncmp(n, "POSIX", 5))) return 0;
    punto = memchr(n, '.', l);
    if (punto == NULL || punto == n) return -1;
    for (i = 0; n + i < punto; i++) {           /* the language and territory */
        char c = n[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_')) return -1;
    }
    chi = memchr(punto, '@', l - (size_t)(punto - n));
    lc  = (size_t)((chi ? chi : n + l) - punto - 1);
    if (!((lc == 5 && loc_ugualei(punto + 1, "utf-8", 5)) ||
          (lc == 4 && loc_ugualei(punto + 1, "utf8", 4)))) return -1;
    if (chi) {                                  /* the modifier: letters, digits */
        for (i = 1; chi + i < n + l; i++) {
            char c = chi[i];
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
                return -1;
        }
    }
    return 1;
}

/* A name kept for ever: setlocale's answers stay good after later calls (a
 * program saves the pointer and passes it back, without strdup). */
typedef struct LocNome { struct LocNome *succ; char nome[1]; } LocNome;
static LocNome *g_loc_nomi = NULL;

static const char *loc_tieni(const char *n, size_t l)
{
    LocNome *x;

    if (l == 1 && n[0] == 'C') return "C";
    if (l == 5 && !strncmp(n, "POSIX", 5)) return "C";
    if (l == 7 && !strncmp(n, "C.UTF-8", 7)) return "C.UTF-8";
    for (x = g_loc_nomi; x; x = x->succ)
        if (strlen(x->nome) == l && !strncmp(x->nome, n, l)) return x->nome;
    x = (LocNome *)malloc(sizeof(LocNome) + l);
    if (x == NULL) return NULL;
    memcpy(x->nome, n, l);
    x->nome[l]  = '\0';
    x->succ     = g_loc_nomi;
    g_loc_nomi  = x;
    return x->nome;
}

static const char *loc_detto(int c)
{
    return g_loc_nome[c] ? g_loc_nome[c] : "C";
}

static const char *loc_ambiente(int cat)
{
    const char *v = getenv("LC_ALL");
    if (v && *v) return v;
    v = getenv(g_loc_cat[cat]);
    if (v && *v) return v;
    v = getenv("LANG");
    return (v && *v) ? v : "C";
}

char *setlocale(int categoria, const char *nome)
{
    unsigned char nuovo[7];
    const char   *nomi[7];
    int c;

    if (categoria < 0 || categoria > 6) { errno = EINVAL; return NULL; }
    if (nome) {
        memcpy(nuovo, g_loc, sizeof nuovo);
        memcpy(nomi, g_loc_nome, sizeof nomi);
        if (categoria == LOC_ALL && strchr(nome, '=')) {
            /* composite: "LC_CTYPE=C.UTF-8;LC_NUMERIC=C;..." */
            const char *p = nome;
            while (*p) {
                const char *uguale = strchr(p, '='), *fine;
                int v = -1;
                if (!uguale) return NULL;
                fine = strchr(uguale, ';');
                if (!fine) fine = uguale + strlen(uguale);
                for (c = 1; c <= 6; c++)
                    if ((size_t)(uguale - p) == strlen(g_loc_cat[c]) && !strncmp(p, g_loc_cat[c], (size_t)(uguale - p))) break;
                if (c <= 6) v = loc_nome(uguale + 1, (size_t)(fine - uguale - 1));
                if (c > 6 || v < 0) return NULL;
                nuovo[c] = (unsigned char)v;
                if ((nomi[c] = loc_tieni(uguale + 1, (size_t)(fine - uguale - 1))) == NULL) return NULL;
                p = *fine ? fine + 1 : fine;
            }
        } else {
            for (c = 1; c <= 6; c++) {
                const char *n;
                int v;
                if (categoria != LOC_ALL && c != categoria) continue;
                n = nome[0] ? nome : loc_ambiente(c);
                v = loc_nome(n, strlen(n));
                if (v < 0) return NULL;          /* nothing changed */
                nuovo[c] = (unsigned char)v;
                if ((nomi[c] = loc_tieni(n, strlen(n))) == NULL) return NULL;
            }
        }
        memcpy(g_loc, nuovo, sizeof g_loc);
        memcpy(g_loc_nome, nomi, sizeof g_loc_nome);
        g_mb_globale = g_loc[LOC_CTYPE];
    }
    if (categoria != LOC_ALL) return (char *)loc_detto(categoria);
    for (c = 2; c <= 6 && !strcmp(loc_detto(c), loc_detto(1)); c++) ;
    if (c > 6) return (char *)loc_detto(1);
    {
        static const int ordine[6] = { LOC_CTYPE, LOC_NUMERIC, LOC_TIME, LOC_COLLATE, LOC_MONETARY, LOC_MESSAGES };
        size_t l = 0, k;
        char  *b;
        const char *t;

        for (c = 0; c < 6; c++) l += strlen(g_loc_cat[ordine[c]]) + 2 + strlen(loc_detto(ordine[c]));
        if ((b = (char *)malloc(l + 1)) == NULL) return NULL;
        for (c = 0, k = 0; c < 6; c++)
            k += (size_t)snprintf(b + k, l + 1 - k, "%s%s=%s", c ? ";" : "",
                                  g_loc_cat[ordine[c]], loc_detto(ordine[c]));
        t = loc_tieni(b, k);
        free(b);
        return (char *)t;
    }
}

/* =============================================================================
 * localeconv — le convenzioni della locale "C", e sono quasi tutte vuote
 *
 * ! I CAMPI NON SPECIFICATI VALGONO 127 (CHAR_MAX) E NON ZERO. Non e' un
 * dettaglio: 127 significa «questa locale non lo dice», zero significa
 * «zero cifre». Un programma che formatta una somma di denaro leggendo
 * frac_digits stamperebbe, con lo zero, importi senza decimali credendo
 * che sia la regola locale. E' l'errore classico di chi riempie questa
 * struttura a memoria.
 *
 * La struttura e' `static` e non `const` solo perche' localeconv() deve
 * ritornare un `struct lconv *` non costante, come dice lo standard. Non
 * va modificata da nessuno.
 * ============================================================================= */
struct lconv *localeconv(void)
{
    static char vuota[] = "";
    static char punto[] = ".";
    static struct lconv c_locale;
    static int  pronta = 0;

    if (!pronta) {
        /* L'unico campo che la locale "C" specifica davvero. */
        c_locale.decimal_point     = punto;

        c_locale.thousands_sep     = vuota;
        c_locale.grouping          = vuota;
        c_locale.int_curr_symbol   = vuota;
        c_locale.currency_symbol   = vuota;
        c_locale.mon_decimal_point = vuota;
        c_locale.mon_thousands_sep = vuota;
        c_locale.mon_grouping      = vuota;
        c_locale.positive_sign     = vuota;
        c_locale.negative_sign     = vuota;

        c_locale.int_frac_digits    = 127;      /* CHAR_MAX: non specificato */
        c_locale.frac_digits        = 127;
        c_locale.p_cs_precedes      = 127;
        c_locale.p_sep_by_space     = 127;
        c_locale.n_cs_precedes      = 127;
        c_locale.n_sep_by_space     = 127;
        c_locale.p_sign_posn        = 127;
        c_locale.n_sign_posn        = 127;
        c_locale.int_p_cs_precedes  = 127;
        c_locale.int_p_sep_by_space = 127;
        c_locale.int_n_cs_precedes  = 127;
        c_locale.int_n_sep_by_space = 127;
        c_locale.int_p_sign_posn    = 127;
        c_locale.int_n_sign_posn    = 127;

        pronta = 1;
    }

    return &c_locale;
}

/* =============================================================================
 * Interrogazioni sul sistema
 * ============================================================================= */
int meminfo(MemInfo *mi);          /* piu' avanti in questo file */
static long processori(int tutti);  /* piu' avanti, accanto a cpu_info */

long sysconf(int nome)
{
    switch (nome) {
        case _SC_PAGESIZE:          return 4096;
        case _SC_OPEN_MAX: {                      /* RLIMIT_NOFILE (0.281) */
            unsigned int l[2];
            return _syscall2(SYS_FD_LIMITE, 0, (uintptr_t)l) == 0 ? (long)l[0] : 128;
        }
        case _SC_IOV_MAX:           return 1024;
        case _SC_CLK_TCK:           return 100;   /* il PIT gira a 100 Hz */
        /* the true numbers since kernel 0.319 (voce 92): programs size
         * their threads on these; up to then always 1 */
        case _SC_NPROCESSORS_ONLN:  return processori(0);
        case 83 /* _SC_NPROCESSORS_CONF */: return processori(1);   /* per NSPR, 30 settembre 2026 */
        case 75 /* _SC_THREAD_STACK_MIN */: return 16384;
        case _SC_GETPW_R_SIZE_MAX:  return 64 + 256;   /* getpwuid_r, vedi <pwd.h> */
        case _SC_GETGR_R_SIZE_MAX:  return 128;        /* getgrgid_r: gr_mem, name (63), "x" */
        case _SC_PHYS_PAGES:
        case _SC_AVPHYS_PAGES: {                  /* per Gecko, 30 settembre 2026 */
            MemInfo mi;

            if (meminfo(&mi) < 0) { errno = EINVAL; return -1; }
            return (long)((nome == _SC_PHYS_PAGES ? mi.total_kb : mi.free_kb) / 4u);
        }
        case _SC_ARG_MAX:           return 16 * 320;
        case _SC_SYMLOOP_MAX:       return 40;    /* the kernel stops at 40 links (0.382, segui_nl) */
        case _SC_TTY_NAME_MAX:      return 32;    /* ttyname: /dev/pts/N, /dev/ttyN fit in 24 */
        case _SC_HOST_NAME_MAX:     return 64;    /* HOST_NAME_MAX of <limits.h>, gethostname */
        default:                    errno = EINVAL; return -1;
    }
}

/* pathconf/fpathconf — gli stessi limiti di sysconf, ma per un file.
 *
 * ! NON DIPENDONO DAL PERCORSO, e su un sistema piu' grande dipenderebbero:
 * la lunghezza massima di un nome e' una proprieta' del FILESYSTEM, e su
 * EX-OS ne convivono quattro (FAT12, FAT16/32, ext2, ISO 9660) con limiti
 * diversi — 8.3 su FAT, 255 su ext2. Qui si risponde il massimo del piu'
 * generoso, che e' la risposta prudente per chi dimensiona un buffer e
 * quella sbagliata per chi verifica se un nome ci sta. Chi deve saperlo
 * davvero provi a creare il file e guardi l'errore.
 *
 * La chiama lrealpath di libiberty per decidere quanto allocare. */
long pathconf(const char *path, int nome)
{
    (void)path;
    switch (nome) {
        case _PC_PATH_MAX:      return PERCORSO_MAX;
        case _PC_NAME_MAX:      return 255;         /* il massimo di ext2 */
        case _PC_LINK_MAX:      return 1;           /* nessun collegamento */
        case _PC_NO_TRUNC:      return 0;           /* su FAT i nomi si troncano */
        case _PC_CHOWN_RESTRICTED: return 1;        /* non ci sono utenti */
        /* (18/11/2026) GNU nano sizes the pipe of ^T and the formatter on it */
        case _PC_PIPE_BUF:      return 4096;        /* = PIPE_DIM, kernel/include/pipe.h */
        case _PC_MAX_CANON:
        case _PC_MAX_INPUT:     return 4096;        /* the line of the tty */
        case _PC_VDISABLE:      return 0;           /* c_cc[x] = 0 turns x off */
        default:                errno = EINVAL; return -1;
    }
}

long fpathconf(int fd, int nome)
{
    /* ! fcntl, not fsize: a pipe has no size, and nano asks about a pipe */
    if (fcntl(fd, 1 /* F_GETFD */) < 0) { errno = EBADF; return -1; }
    return pathconf(NULL, nome);
}

clock_t times(struct tms *t)
{
    /* Non c'e' contabilita' per processo: si riporta il tempo trascorso
     * dall'avvio in tick, e i quattro campi a zero. Un profilo basato su
     * questi numeri direbbe zero, ed e' meglio di un numero inventato. */
    clock_t tick = (clock_t)(uptime_ms() / 10);

    if (t != NULL) {
        t->tms_utime = t->tms_stime = 0;
        t->tms_cutime = t->tms_cstime = 0;
    }
    return tick;
}

clock_t clock(void)
{
    return (clock_t)(uptime_ms() / 10);
}

/* =============================================================================
 * getrusage — ! RIPORTA UN LIMITE SUPERIORE, NON UNA MISURA
 *
 * EX-OS non tiene contabilita' per processo: lo scheduler assegna quanti e
 * non misura consumi. Quindi `ru_utime` riporta il tempo TRASCORSO
 * dall'avvio del sistema — che e' certamente >= al tempo di CPU di questo
 * processo, quindi non e' un numero inventato — e tutto il resto vale zero.
 *
 * ! CHI CI COSTRUISCE SOPRA UN PROFILO OTTERRA' NUMERI PRIVI DI
 * SIGNIFICATO. E' il caso di `gcc -ftime-report`, che stampera' per ogni
 * passaggio lo stesso tempo. Si dichiara comunque perche' senza di lei GCC
 * non si collega, e perche' zero secco su tutto sarebbe altrettanto falso
 * e meno utile: almeno cosi' due chiamate successive danno numeri che
 * crescono, e una differenza fra due istanti resta leggibile.
 *
 * Il giorno che servisse davvero, la contabilita' va nello scheduler
 * (kernel/sched/sched.c): un contatore di tick per processo aggiornato a
 * ogni cambio di contesto, e una syscall per leggerlo.
 * ============================================================================= */
int getrusage(int chi, struct rusage *uso)
{
    unsigned int ms;

    if (uso == NULL) { errno = EFAULT; return -1; }
    if (chi != RUSAGE_SELF && chi != RUSAGE_CHILDREN) {
        errno = EINVAL;
        return -1;
    }

    memset(uso, 0, sizeof(*uso));

    /* Per i figli non si sa proprio niente: zero e' l'unica risposta
     * onesta, e non e' un ripiego — RUSAGE_CHILDREN chiede i consumi dei
     * figli TERMINATI E RACCOLTI, che qui nessuno registra. */
    if (chi == RUSAGE_CHILDREN) return 0;

    ms = uptime_ms();
    uso->ru_utime.tv_sec  = (long)(ms / 1000u);
    uso->ru_utime.tv_usec = (long)((ms % 1000u) * 1000u);
    return 0;
}

int getpagesize(void)
{
    return 4096;
}

int getdtablesize(void)
{
    return (int)sysconf(_SC_OPEN_MAX);
}

/* =============================================================================
 * mmap, munmap
 *
 * ! SOLO MEMORIA ANONIMA, e il rifiuto e' esplicito. EX-OS non sa mappare
 * un file: servirebbero le pagine sporche e il momento in cui riscriverle,
 * cioe' un pezzo di gestore della memoria che non c'e'. Una mmap che
 * fingesse di mappare un file consegnando zeri darebbe un programma che
 * legge dati sbagliati senza che niente lo segnali.
 *
 * ! SU FALLIMENTO RITORNA MAP_FAILED, cioe' (void *)-1, NON NULL: e' la
 * convenzione di POSIX ed e' il modo classico di sbagliare a usarla.
 * ============================================================================= */
#ifndef EXOS_LIBC_SO
/* Le mappature condivise e scrivibili di un file (vedi mmap): dove stanno, e
 * un descrittore loro (dup) per riscrivere i byte nel file. */
#define MAPPE_COND 32
static struct { unsigned char *a; size_t lung; int fd; long off; } g_mappe_cond[MAPPE_COND];
static volatile int g_mappe_cond_m = 0;

static int mappa_ricorda(void *m, size_t lung, int fd, long off)
{
    int i, d = dup(fd);

    if (d < 0) return -1;
    mutex_prendi(&g_mappe_cond_m);
    for (i = 0; i < MAPPE_COND; i++)
        if (!g_mappe_cond[i].a) {
            g_mappe_cond[i].a = (unsigned char *)m;
            g_mappe_cond[i].lung = lung;
            g_mappe_cond[i].fd = d;
            g_mappe_cond[i].off = off;
            mutex_lascia(&g_mappe_cond_m);
            return 0;
        }
    mutex_lascia(&g_mappe_cond_m);
    close(d);
    return -1;
}

/* Riscrive nel file la parte [a, a+lung) delle mappature condivise che la
 * toccano; con `togli` le dimentica (munmap). Rende 1 se ne ha trovata una. */
static int mappe_riscrivi(void *a, size_t lung, int togli)
{
    extern ssize_t pwrite(int fd, const void *buf, size_t n, long pos);
    unsigned char *da = (unsigned char *)a, *a_fine = da + lung;
    int i, trovata = 0;

    mutex_prendi(&g_mappe_cond_m);
    for (i = 0; i < MAPPE_COND; i++) {
        unsigned char *m = g_mappe_cond[i].a, *m_fine;
        unsigned char *x, *y;

        if (!m) continue;
        m_fine = m + g_mappe_cond[i].lung;
        if (a_fine <= m || da >= m_fine) continue;
        x = da > m ? da : m;
        y = a_fine < m_fine ? a_fine : m_fine;
        (void)pwrite(g_mappe_cond[i].fd, x, (size_t)(y - x),
                     g_mappe_cond[i].off + (long)(x - m));
        trovata = 1;
        if (togli) {
            close(g_mappe_cond[i].fd);
            g_mappe_cond[i].a = 0;
        }
    }
    mutex_lascia(&g_mappe_cond_m);
    return trovata;
}
#endif

void *mmap(void *addr, size_t lung, int prot, int flags, int fd, long off)
{
    MmapParams p;
    int32_t    r;

    if (lung == 0) { errno = EINVAL; return MAP_FAILED; }
    flags &= ~0x4000;                   /* MAP_NORESERVE: vedi libc.h */

#ifndef EXOS_LIBC_SO
    /* A descriptor from shm_open: the zone is already mapped, its address
     * is the answer. `addr`, `prot` and MAP_PRIVATE are not honoured: see
     * the shm_open section. */
    if (E_SHMFD(fd) && g_shm_mmap) {
        long v = g_shm_mmap(lung, fd, off);
        return (v < 0) ? MAP_FAILED : (void *)(uintptr_t)v;
    }
#endif

    /* ! MEMORY THAT IS A KERNEL DESCRIPTOR (FD_SHM, 0.358): the kernel maps
     * its pages, the same in every process that holds it. fstat tells it
     * from a file (STAT_ATTR_SHM); a kernel before 0.358 has none. */
    if (fd != -1 && !(flags & MAP_ANONYMOUS)) {
        Stat g;

        if (_syscall2(SYS_FSTAT, (uint32_t)fd, (uintptr_t)&g) == 0 && (g.st_attr & 0x80)) {
            p.addr   = (uint32_t)(uintptr_t)addr;
            p.length = (uint32_t)lung;
            p.prot   = (uint32_t)prot;
            p.flags  = (uint32_t)flags;
            p.fd     = fd;
            p.offset = (uint32_t)off;
            r = _syscall1(SYS_MMAP, (uintptr_t)&p);
            mm_dice("mmap-shm", p.addr, p.length, p.prot | (p.flags << 8), r);
            if (r == 0 || (uint32_t)r >= 0xFFFFF001u) {
                errno = (r != 0) ? -r : ENOMEM;
                return MAP_FAILED;
            }
            return (void *)(uintptr_t)(uint32_t)r;
        }
    }

    /* ! A FILE MAPPED WITHOUT WRITING THE KERNEL MAPS ITSELF (0.370,
     * debug/bug_FIREFOX001): the same pages in every process, instead of a
     * copy of the whole file in each. ENODEV = a kernel before 0.370, or a
     * mapping it does not do (PROT_NONE): the copy below, as before.
     * ! EVERY FILE MAPPING since kernel 0.388: MAP_SHARED for writing is the
     * file's own pages, the same in every process (D20a), MAP_PRIVATE for
     * writing the cache's pages copy-on-write (D29); an older kernel says
     * ENODEV and gets the copy below. */
    if (fd != -1 && !(flags & MAP_ANONYMOUS)) {
        p.addr   = (uint32_t)(uintptr_t)addr;
        p.length = (uint32_t)lung;
        p.prot   = (uint32_t)prot;
        p.flags  = (uint32_t)flags;
        p.fd     = fd;
        p.offset = (uint32_t)off;
        r = _syscall1(SYS_MMAP, (uintptr_t)&p);
        mm_dice("mmap-file", p.addr, p.length, p.prot | (p.flags << 8), r);
        if (r != 0 && (uint32_t)r < 0xFFFFF001u) return (void *)(uintptr_t)(uint32_t)r;
        if (r != -ENODEV) { errno = (r != 0) ? -r : ENOMEM; return MAP_FAILED; }
    }

#ifndef EXOS_LIBC_SO
    /* =====================================================================
     * ! UN FILE SI MAPPA COPIANDOLO (1 ottobre 2026, tappa 6 di Exilla).
     * Il kernel mappa solo memoria anonima. Una mappatura PRIVATA, o in
     * sola lettura, di un file e' pero' indistinguibile da memoria anonima
     * con dentro i byte del file: chi la scrive cambia la propria copia, che
     * e' esattamente MAP_PRIVATE. Gecko legge cosi' omni.ja, e senza questo
     * rispondeva «The installation seems to be corrupt».
     *
     * ! RESTA FUORI MAP_SHARED IN SCRITTURA: li' le scritture dovrebbero
     * tornare nel file, e una copia le perderebbe in silenzio. ENODEV, come
     * prima. Il prezzo della copia e' la RAM e la lettura iniziale: un file
     * da 40 MB costa 40 MB subito. Solo in libc.a.
     * ===================================================================== */
    if (fd != -1 && !(flags & MAP_ANONYMOUS)) {
        extern ssize_t pread(int fd, void *buf, size_t n, long pos);
        extern int munmap(void *addr, size_t lung);
        unsigned char *m;
        size_t         letti = 0;

        /* ! MAP_SHARED IN SCRITTURA: una copia che torna nel file a msync e
         * munmap (3 ottobre 2026). Vale per un processo solo — due
         * processi che mappano lo stesso file non si vedrebbero — ed e' il
         * caso di SQLite in modalita' WAL (il file -shm), che Firefox usa
         * per i suoi database e che rispondeva «disk I/O error». */
        int condivisa = (flags & MAP_SHARED) && (prot & PROT_WRITE);
        m = mmap(addr, lung, PROT_READ | PROT_WRITE,
                 (flags & ~(MAP_SHARED | MAP_PRIVATE)) | MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (m == MAP_FAILED) return MAP_FAILED;
        while (letti < lung) {
            ssize_t n = pread(fd, m + letti, lung - letti, off + (long)letti);
            if (n < 0) { int e = errno; munmap(m, lung); errno = e; return MAP_FAILED; }
            if (n == 0) break;          /* oltre la fine: il resto resta a zero */
            letti += (size_t)n;
        }
        if (prot != (PROT_READ | PROT_WRITE) && mprotect(m, lung, prot) != 0) {
            int e = errno; munmap(m, lung); errno = e; return MAP_FAILED;
        }
        if (condivisa && mappa_ricorda(m, lung, fd, off) != 0) {
            munmap(m, lung);
            errno = ENOMEM;
            return MAP_FAILED;
        }
        return m;
    }
#endif

    if (fd != -1 || !(flags & MAP_ANONYMOUS)) {
        /* ENODEV e non ENOSYS: la syscall c'e', e' il TIPO di mappatura
         * che non e' supportato — ed e' quello che dice POSIX per una
         * mmap su un oggetto che non si puo' mappare. */
        errno = ENODEV;
        return MAP_FAILED;
    }

    p.addr   = (uint32_t)(uintptr_t)addr;
    p.length = (uint32_t)lung;
    p.prot   = (uint32_t)prot;
    p.flags  = (uint32_t)flags;
    p.fd     = -1;
    p.offset = (uint32_t)off;

    r = _syscall1(SYS_MMAP, (uintptr_t)&p);
    mm_dice("mmap", p.addr, p.length, p.prot | (p.flags << 8), r);
    /* Un indirizzo oltre i 2 GB e' negativo come int: errore e' -4095..-1. */
    if (r == 0 || (uint32_t)r >= 0xFFFFF001u) {
        errno = (r != 0) ? -r : ENOMEM;
        return MAP_FAILED;
    }
    return (void *)(uintptr_t)(uint32_t)r;      /* non il segno: vedi sbrk */
}

int munmap(void *addr, size_t lung)
{
    int32_t r;

#ifndef EXOS_LIBC_SO
    /* ! A ZONE IS NOT GIVEN TO SYS_MUNMAP, which would hand its pages back
     * to the system while another process still uses them. */
    if (g_shm_munmap) {
        int k = g_shm_munmap(addr);
        if (k != 1) return k;
    }
    (void)mappe_riscrivi(addr, lung, 1);
#endif
    r = _syscall2(SYS_MUNMAP, (uintptr_t)addr,
                          (uint32_t)lung);
    mm_dice("munmap", (uint32_t)(uintptr_t)addr, (uint32_t)lung, 0, r);
    if (r < 0) { errno = -r; return -1; }
    return 0;
}

/* ! int E NON void (30 settembre 2026): e' la firma di POSIX, e la libstdc++
 * con i fili la usa come valore (gthr-posix.h: `return sched_yield ();`).
 * Non fallisce mai. */
int sched_yield(void)
{
    _syscall1(SYS_SCHED_YIELD, 0);
    return 0;
}

/* ! Ritorna int e non void: e' quello che dice POSIX, e chi controlla il
 * valore non deve scoprire qui che non c'e'. Su EX-OS non fallisce mai —
 * non ci sono segnali che possano interromperla. */
int usleep(unsigned int us)
{
    /* Converti microsecondi in millisecondi (arrotondando) */
    uint32_t ms = (us + 999) / 1000;
    if (ms == 0) ms = 1;
    {
        void   *pf = punto_entra();     /* a cancellation point (0.349) */
        int32_t r  = punto_eintr(_syscall1(pn(SYS_SLEEP), ms));

        punto_esci(pf);
        if (r < 0) { errno = -r; return -1; }   /* EINTR: a caught signal */
    }
    return 0;
}

/* =============================================================================
 * ! RITORNA SEMPRE 0, ED E' LA RISPOSTA VERA
 *
 * POSIX dice che sleep() ritorna i secondi che RESTAVANO da dormire quando
 * un segnale l'ha interrotta. Su EX-OS non esistono segnali che possano
 * interrompere una dormita, quindi la dormita e' sempre completa e il
 * residuo e' sempre zero.
 *
 * La firma dev'essere quella giusta comunque, perche' il modo canonico di
 * usare questa funzione e' `while ((secs = sleep(secs))) {}` — che con un
 * ritorno void non compila nemmeno. E' cosi' che si e' scoperto: la
 * libstdc++ lo scrive in src/c++11/thread.cc.
 * ============================================================================= */
/* =============================================================================
 * nanosleep — la firma POSIX sopra un orologio che non ha i nanosecondi
 *
 * ! LA RISOLUZIONE VERA E' 10 ms, non un nanosecondo, e vale la pena
 * dirlo qui invece di lasciarlo scoprire a chi misura: sotto c'e'
 * SYS_SLEEP, che conta i tick del PIT a 100 Hz. Il nome della funzione
 * promette mille volte piu' di quello che la macchina puo' dare.
 *
 * ! SI ARROTONDA PER ECCESSO, e non e' un dettaglio: chi chiede di
 * dormire un microsecondo si aspetta di dormire ALMENO un microsecondo.
 * Arrotondando per difetto, una richiesta piu' corta di un tick
 * diventerebbe un ritorno immediato — cioe' un ciclo di attesa che non
 * aspetta, che e' il modo di trasformare una pausa in un consumo di CPU
 * al cento per cento.
 *
 * `rem` si azzera: qui non ci sono i segnali, quindi una dormita non puo'
 * essere interrotta e non resta mai niente da recuperare.
 * ============================================================================= */
/* =============================================================================
 * Identita' del processo: uid, gid — e perche' sono tutti zero
 *
 * EX-OS non ha utenti. Non c'e' un login, non c'e' un proprietario dei
 * file, non c'e' setuid: ogni processo ha gli stessi diritti di ogni
 * altro, e la separazione che conta e' quella fra spazi di
 * indirizzamento, non fra persone.
 *
 * ! ZERO NON VUOL DIRE «ROOT», VUOL DIRE «NON C'E' QUESTA DOMANDA». La
 * distinzione conta per l'unico uso serio che ne fa il codice di terzi:
 *
 *     OPENSSL_issetugid() = getuid() != geteuid() || getgid() != getegid()
 *
 * cioe' «sto girando con privilegi che non sono di chi mi ha lanciato?».
 * Su EX-OS la risposta e' NO, sempre e onestamente, perche' non esiste un
 * meccanismo che possa dare privilegi diversi. Restituendo lo stesso
 * valore da tutte e quattro, quella domanda riceve la risposta giusta —
 * non una finta.
 *
 * ! IL GIORNO CHE GLI UTENTI ARRIVASSERO, QUESTE VANNO RIFATTE PRIMA DI
 * TUTTO IL RESTO. Un sistema con i privilegi e una issetugid() che dice
 * sempre no e' un sistema che si fida delle variabili d'ambiente di
 * chiunque.
 * ============================================================================= */
/* ! DAL 17 AGOSTO 2026 RENDONO L'IDENTITA' VERA, non piu' zero fisso. Prima
 * era onesto — non c'erano utenti — e adesso sarebbe una bugia: un programma
 * che chiede chi e' e si sente rispondere «root» si comporterebbe da root.
 *
 * ! REAL, EFFECTIVE AND SAVED since kernel 0.397 (vsftpd steps down to the
 * user with seteuid and comes back). SYS_GETUID is the effective one, what
 * every check reads; the real and the saved ones come from SYS_GETRESUID.
 * On an older kernel (ENOSYS) the three are one number, as before. */
#define SYS_SETRESUID_ 321
#define SYS_GETRESUID_ 322
#define SYS_SETRESGID_ 323
#define SYS_GETRESGID_ 324
#define SYS_SETGROUPS_ 327
#define SYS_GETGROUPS_ 328

static int ids_leggi(int gruppi, uint32_t v[3])
{
    return (int)_syscall3(gruppi ? SYS_GETRESGID_ : SYS_GETRESUID_,
                          (uintptr_t)&v[0], (uintptr_t)&v[1], (uintptr_t)&v[2]);
}

uid_t getuid(void)
{
    uint32_t v[3];

    if (ids_leggi(0, v) == 0) return (uid_t)v[0];
    return (uid_t)_syscall1(SYS_GETUID, 0);
}
int proc_uid(int pid) { int r = (int)_syscall1(SYS_PROC_UID, (uintptr_t)pid); if (r < 0) { errno = -r; return -1; } return r; }
uid_t geteuid(void) { return (uid_t)_syscall1(SYS_GETUID, 0); }
/* the groups: the kernel's (one number per user before 0.397: the uid) */
gid_t getgid(void)
{
    uint32_t v[3];

    if (ids_leggi(1, v) == 0) return (gid_t)v[0];
    return (gid_t)_syscall1(SYS_GETUID, 0);
}
gid_t getegid(void)
{
    uint32_t v[3];

    if (ids_leggi(1, v) == 0) return (gid_t)v[1];
    return (gid_t)_syscall1(SYS_GETUID, 0);
}

int getresuid(uid_t *r, uid_t *e, uid_t *s)
{
    uint32_t v[3];

    if (ids_leggi(0, v) != 0) v[0] = v[1] = v[2] = (uint32_t)_syscall1(SYS_GETUID, 0);
    if (r) *r = v[0];
    if (e) *e = v[1];
    if (s) *s = v[2];
    return 0;
}

int getresgid(gid_t *r, gid_t *e, gid_t *s)
{
    uint32_t v[3];

    if (ids_leggi(1, v) != 0) v[0] = v[1] = v[2] = (uint32_t)getgid();
    if (r) *r = v[0];
    if (e) *e = v[1];
    if (s) *s = v[2];
    return 0;
}

/* -----------------------------------------------------------------------------
 * setuid — scendere a un utente, e non si torna su
 *
 * ! LA PUO' CHIAMARE SOLO root, e serve a login: init resta root, avvia login
 * che resta root, login chiede le credenziali e scende con questa prima di
 * lanciare la shell. Da quel momento non puo' piu' tornare su — il privilegio
 * si spende, non si presta.
 *
 * Rende 0, oppure -1 con errno EPERM se chi chiama non e' root.
 * --------------------------------------------------------------------------- */
/* -----------------------------------------------------------------------------
 * chown — consegnare un file a un altro utente
 *
 * ! SOLO root, e non e' prudenza generica: se un utente potesse regalare i
 * propri file potrebbe anche PRENDERSI quelli che trova, e se potesse
 * regalarli via potrebbe riempire il disco e poi intestarlo a un altro.
 *
 * Su un filesystem senza proprietari — FAT, ISO 9660 — rende -1 con ENOSYS
 * invece di fingere di aver fatto qualcosa.
 * --------------------------------------------------------------------------- */
int chown(const char *percorso, unsigned int uid, unsigned int gid)
{
    int32_t r = _syscall3(SYS_CHOWN, (uintptr_t)percorso, uid, gid);

    if (r < 0) { errno = -r; return -1; }
    return 0;
}

int setresuid(uid_t reale, uid_t effettivo, uid_t salvato);
int setresgid(gid_t reale, gid_t effettivo, gid_t salvato);

int setuid(unsigned int uid)
{
    int32_t r;

    /* POSIX: not root, only the effective id, to the real or saved one */
    if (geteuid() != 0) return setresuid((uid_t)-1, uid, (uid_t)-1);
    r = _syscall2(SYS_SETUID, uid, uid);
    if (r < 0) { errno = -r; return -1; }
    return 0;
}

int setresuid(uid_t reale, uid_t effettivo, uid_t salvato)
{
    int32_t r = _syscall3(SYS_SETRESUID_, reale, effettivo, salvato);

    if (r == -ENOSYS) {                 /* an older kernel: one number */
        uid_t id = (reale != (uid_t)-1) ? reale : (effettivo != (uid_t)-1) ? effettivo : salvato;

        if (id == (uid_t)-1 || id == geteuid()) return 0;
        r = _syscall2(SYS_SETUID, (uint32_t)id, (uint32_t)id);
    }
    if (r < 0) { errno = -r; return -1; }
    return 0;
}

int setresgid(gid_t reale, gid_t effettivo, gid_t salvato)
{
    int32_t r = _syscall3(SYS_SETRESGID_, reale, effettivo, salvato);

    if (r == -ENOSYS) {
        gid_t id = (reale != (gid_t)-1) ? reale : (effettivo != (gid_t)-1) ? effettivo : salvato;

        if (id == (gid_t)-1 || id == getgid()) return 0;
        r = _syscall2(SYS_SETUID, (uint32_t)geteuid(), (uint32_t)id);
    }
    if (r < 0) { errno = -r; return -1; }
    return 0;
}

int seteuid(uid_t uid) { return setresuid((uid_t)-1, uid, (uid_t)-1); }
int setegid(gid_t gid) { return setresgid((gid_t)-1, gid, (gid_t)-1); }

/* setgid & c.: see lib/include/libc.h. Root sets the three, anyone else the
 * effective one to its real or saved group (POSIX). */
int setgid(unsigned int gid)
{
    if (geteuid() == 0) return setresgid(gid, gid, gid);
    return setresgid((gid_t)-1, gid, (gid_t)-1);
}

/* a kernel before 0.404 has no list to set: what the libc always said */
int setgroups(size_t n, const unsigned int *gruppi)
{
    int32_t r;

    if (n > 65536) { errno = EINVAL; return -1; }
    r = _syscall2(SYS_SETGROUPS_, (uint32_t)n, (uintptr_t)gruppi);
    if (r == -ENOSYS) r = geteuid() == 0 ? 0 : -EPERM;
    if (r < 0) { errno = -r; return -1; }
    return 0;
}

/* setreuid/setregid as Linux: setting the real id, or an effective one
 * other than the old real id, makes the saved id the new effective one */
static int re_a_res(int gruppi, uint32_t reale, uint32_t effettivo)
{
    uint32_t v[3], salvato = (uint32_t)-1;

    if (gruppi) getresgid(&v[0], &v[1], &v[2]); else getresuid(&v[0], &v[1], &v[2]);
    if (reale != (uint32_t)-1 || (effettivo != (uint32_t)-1 && effettivo != v[0]))
        salvato = (effettivo != (uint32_t)-1) ? effettivo : v[1];
    return gruppi ? setresgid(reale, effettivo, salvato) : setresuid(reale, effettivo, salvato);
}

int setreuid(uid_t reale, uid_t effettivo) { return re_a_res(0, reale, effettivo); }
int setregid(gid_t reale, gid_t effettivo) { return re_a_res(1, reale, effettivo); }

int getgrouplist(const char *utente, gid_t gruppo, gid_t *gruppi, int *quanti);

/* the user's groups and `gid`, as getgrouplist lists them */
int initgroups(const char *utente, unsigned int gid)
{
    gid_t pochi[16], *v = pochi;
    int   n = 16, r;

    if (getgrouplist(utente, (gid_t)gid, v, &n) < 0) {
        v = (gid_t *)malloc((size_t)n * sizeof(gid_t));
        if (!v) { errno = ENOMEM; return -1; }
        getgrouplist(utente, (gid_t)gid, v, &n);
    }
    r = setgroups((size_t)n, (const unsigned int *)v);
    if (v != pochi) free(v);
    return r;
}

int getlogin_r(char *buf, size_t dim)
{
    const char *u = getenv("USER");
    size_t n;

    if (u == NULL || *u == 0) u = "utente";
    n = strlen(u);
    if (n + 1 > dim) return ERANGE;
    memcpy(buf, u, n + 1);
    return 0;
}

char *getlogin(void)
{
    static char nome[64];

    if (getlogin_r(nome, sizeof nome) != 0) { errno = ERANGE; return NULL; }
    return nome;
}

int nanosleep(const struct timespec *req, struct timespec *rem)
{
    unsigned long long ms;

    if (req == NULL || req->tv_nsec < 0 || req->tv_nsec >= 1000000000L) {
        errno = EINVAL;
        return -1;
    }

    ms  = (unsigned long long)req->tv_sec * 1000ULL;
    /* ! LA DIVISIONE E' A 32 BIT, e puo' esserlo perche' tv_nsec e' gia' stato
     * validato sotto il miliardo qui sopra: la somma con 999999 sta in 32 bit
     * con margine. A 64 bit servirebbe __udivdi3 di libgcc — che in un
     * programma statico --gc-sections butta via insieme a nanosleep, ma nella
     * libc CONDIVISA resta, e la libreria non collega libgcc. */
    ms += ((unsigned int)req->tv_nsec + 999999u) / 1000000u;

    if (rem) { rem->tv_sec = 0; rem->tv_nsec = 0; }

    /* A caught signal (0.317) ends the sleep with EINTR, and rem says how
     * much was left, measured on the uptime clock: the request minus what
     * went by. ! NO 64-BIT DIVISION here either (see above): the slices are
     * 1000000 ms, exactly 1000 s each, so what went by is k * 1000 s plus
     * the part of this slice, which is 32 bits. */
    {
        unsigned int fette = 0;

        while (ms > 0) {
            unsigned int fetta = (ms > 1000000ULL) ? 1000000u : (unsigned int)ms;
            unsigned int t0 = uptime_ms();
            void        *pf = punto_entra();    /* a cancellation point (0.349) */
            int32_t      r  = punto_eintr(_syscall1(pn(SYS_SLEEP), fetta));

            punto_esci(pf);

            if (r < 0) {
                unsigned int fatto = uptime_ms() - t0;

                if (fatto > fetta) fatto = fetta;
                if (rem) {
                    long long s = (long long)req->tv_sec -
                                  (long long)fette * 1000LL - (long long)(fatto / 1000u);
                    long ns = req->tv_nsec - (long)((fatto % 1000u) * 1000000u);

                    if (ns < 0) { ns += 1000000000L; s--; }
                    if (s < 0) { s = 0; ns = 0; }
                    rem->tv_sec  = (time_t)s;
                    rem->tv_nsec = ns;
                }
                errno = -r;
                return -1;
            }
            ms -= fetta;
            fette++;
        }
    }
    return 0;
}

unsigned int sleep(unsigned int sec)
{
    unsigned int t0 = uptime_ms();
    unsigned int ms = sec > 4294967u ? 4294967000u : sec * 1000u;
    unsigned int fatto;

    {
        void   *pf = punto_entra();     /* a cancellation point (0.349) */
        int32_t r  = punto_eintr(_syscall1(pn(SYS_SLEEP), ms));

        punto_esci(pf);
        if (r >= 0) return 0;
    }
    /* interrupted by a caught signal: the seconds left, rounded up */
    fatto = uptime_ms() - t0;
    return fatto >= ms ? 0 : (ms - fatto + 999u) / 1000u;
}

/* Millisecondi dall'avvio. Avanza a scatti di 10 (PIT a 100Hz) e torna a
 * zero dopo ~24,8 giorni: confrontare DIFFERENZE senza segno, mai valori
 * assoluti. Vedi SYS_UPTIME in kernel/syscall/syscall_impl.c. */
unsigned int uptime_ms(void)
{
    return (unsigned int)_syscall1(SYS_UPTIME, 0);
}

/* I processori trovati all'avvio. Come meminfo: 0, o un -errno. */
int cpu_info(CpuInfo *ci)
{
    return _syscall2(SYS_CPU_INFO, (uintptr_t)ci, (uint32_t)sizeof(CpuInfo));
}

/* Every processor, no ceiling (kernel 0.319): a CpuInfo from malloc with
 * room for all ci->n of them; cpu[] goes past its declared 16 (the kernel
 * takes the header, then as many entries as the size says). free() it. On
 * a kernel up to 0.318, which knew 16 at most, the first call is enough. */
CpuInfo *cpu_info_tutti(void)
{
    unsigned int quanti = 16;

    for (;;) {
        size_t   byte = offsetof(CpuInfo, cpu) + (size_t)quanti * sizeof(CpuVoce);
        CpuInfo *ci   = (CpuInfo *)malloc(byte < sizeof(CpuInfo) ? sizeof(CpuInfo) : byte);

        if (ci == NULL) return NULL;
        if (_syscall2(SYS_CPU_INFO, (uintptr_t)ci, (uint32_t)byte) != 0) { free(ci); return NULL; }
        if (ci->n <= quanti) return ci;
        quanti = ci->n;
        free(ci);
    }
}

/* Where threads may run, and processors reserved to a process (kernel
 * 0.319, voce 92): SYS_CPU_AFFINITA, see kernel/include/syscall.h. Sets are
 * arrays of 32-bit words, bit n = processor n (the kernel's numbers, hwinfo
 * shows them). pid 0 = the calling thread. They return what the kernel
 * says: >= 0, or -errno. */
int cpu_aff_leggi(int pid, unsigned int *set, unsigned int parole)
{
    return _syscall4(SYS_CPU_AFFINITA, 0, (uint32_t)pid, (uintptr_t)set, parole);
}
int cpu_aff_scrivi(int pid, const unsigned int *set, unsigned int parole)
{
    return _syscall4(SYS_CPU_AFFINITA, 1, (uint32_t)pid, (uintptr_t)set, parole);
}
int cpu_riserva(int pid, unsigned int cpu)
{
    return _syscall4(SYS_CPU_AFFINITA, 2, (uint32_t)pid, cpu, 0);
}
int cpu_libera(unsigned int cpu)
{
    return _syscall4(SYS_CPU_AFFINITA, 3, 0, cpu, 0);
}
int cpu_riserve(unsigned int *chi, unsigned int quanti)
{
    return _syscall4(SYS_CPU_AFFINITA, 4, 0, (uintptr_t)chi, quanti);
}
int cpu_qui(void)
{
    return _syscall4(SYS_CPU_AFFINITA, 5, 0, 0, 0);
}

/* How many processors: listed (tutti = 1) or running programs now (0): the
 * boot one and those in state 5, LAVORA. At least 1. */
static long processori(int tutti)
{
    CpuInfo     *ci = cpu_info_tutti();
    unsigned int i;
    long         n = 0;

    if (ci == NULL) return 1;
    for (i = 0; i < ci->n; i++)
        if (tutti || ci->cpu[i].stato == 1 || ci->cpu[i].stato == 5) n++;
    free(ci);
    return n > 0 ? n : 1;
}

/* I processori in piu', parcheggiati, cominciano a eseguire programmi (solo
 * root). Rende quanti lavorano dopo, 0 se non ce ne sono, o un -errno. */
int cpu_lavora(void)
{
    return _syscall1(SYS_SMP_LAVORA, 0);
}

/* Everything written so far to the disks. */
void sync(void)
{
    (void)_syscall1(SYS_SYNC, 0);
}

/* The CPU frequency (kernel 0.311): see cpufreq_info in libc.h.
 * ! libc.c does not include libc.h, so the structure is here a third time,
 * the same as libc.h and kernel/include/cpufreq.h: change all three. */
#define CPUFREQ_OP_INFO     0
#define CPUFREQ_OP_MODO     1
typedef struct {
    unsigned int versione;
    unsigned int tipo, perche;
    unsigned int famiglia, modello;
    unsigned int n;
    unsigned int mhz[16];
    unsigned int primo, ultimo;
    unsigned int modo, fisso;
    unsigned int su, giu;
    unsigned int ncpu;
    unsigned int cpu_stato[16];
    unsigned int cpu_carico[16];
    unsigned int cpu_cambi[16];
} CpuFreqInfo;

int cpufreq_info(CpuFreqInfo *i)
{
    int r = _syscall3(SYS_CPUFREQ, CPUFREQ_OP_INFO, (uintptr_t)i, (uintptr_t)sizeof(*i));

    if (r < 0) { errno = -r; return -1; }
    return 0;
}

int cpufreq_modo(unsigned int modo, unsigned int fisso)
{
    int r = _syscall3(SYS_CPUFREQ, CPUFREQ_OP_MODO, (uintptr_t)modo, (uintptr_t)fisso);

    if (r < 0) { errno = -r; return -1; }
    return 0;
}

/* The last input event (kernel 0.312, SYS_ATTIVITA): see libc.h. */
/* ! ON A KERNEL OLDER THAN 0.312 THE CALL IS NOT MADE AT ALL: an unknown
 * syscall is a WARN line in the log, and an input driver calls this at every
 * key - a new kbd.drv on an old kernel would write on the console at each
 * press. The version is asked once ("Versione: 0.NNN" in SYS_VERSION). */
static int g_attivita_c;    /* 0 = not asked yet, 1 = the kernel has it, 2 = no */

static int attivita_c(void)
{
    if (g_attivita_c == 0) {
        char b[256];
        const char *p;
        int n = (int)_syscall2(SYS_VERSION, (uintptr_t)b, sizeof(b)), v = 0;

        g_attivita_c = 2;
        if (n > 0) {
            b[n < (int)sizeof(b) ? n : (int)sizeof(b) - 1] = '\0';
            for (p = b; *p; p++)
                if (p[0] == ':' && p[1] == ' ' && p[2] >= '0' && p[2] <= '9' && p[3] == '.') {
                    int maj = p[2] - '0';
                    const char *q = p + 4;
                    while (*q >= '0' && *q <= '9') v = v * 10 + (*q++ - '0');
                    if (maj > 0 || v >= 312) g_attivita_c = 1;
                    break;
                }
        }
    }
    return g_attivita_c;
}

void attivita_tocca(void)
{
    if (attivita_c() == 1) (void)_syscall1(SYS_ATTIVITA, 0);
}

int attivita_da(void)
{
    int r;

    if (attivita_c() != 1) { errno = ENOSYS; return -1; }
    r = _syscall1(SYS_ATTIVITA, 1);

    if (r < 0) { errno = -r; return -1; }
    return r;
}

/* Seconds to a reset unless called again, 0 = off. See bin/guardia. */
int guardia_imposta(unsigned int secondi)
{
    return _syscall1(SYS_GUARDIA, (int)secondi);
}

/* I dischi all'AHCI, per questa sessione. Quanti, o un -errno. */
int ahci_passa(void)
{
    return _syscall1(SYS_AHCI_PASSA, 0);
}

/* With an HBA reset, compared with what IDE read: 2 reads and write fine, 1 reads
 * fine and write not tried, 0 nothing to do, or negative. A failure resets the
 * machine and never comes back here. */
int ahci_prova(void)
{
    return _syscall1(SYS_AHCI_PASSA, 3);
}

/* 1 if this session's pass went through ahci_prova. */
int ahci_col_reset(void)
{
    return _syscall1(SYS_AHCI_PASSA, 4);
}

/* I registri dei controller AHCI nel log del kernel, senza scrivere niente. */
int ahci_guarda(void)
{
    return _syscall1(SYS_AHCI_PASSA, 1);
}

/* 0 = niente da passare, 1 = un disco potrebbe passare all'AHCI, 2 = gia' fatto. */
int ahci_stato(void)
{
    return _syscall1(SYS_AHCI_PASSA, 2);
}

/* Il registro dei messaggi del kernel: quale = 0 l'avvio, 1 gli ultimi. */
int klog_leggi(char *buf, unsigned int byte, int quale)
{
    return _syscall3(SYS_KLOG, (uintptr_t)buf, (uint32_t)byte, (uint32_t)quale);
}

/* La sizeof viaggia con la chiamata: il kernel rifiuta se la sua copia
 * della struttura non ha la stessa dimensione. Vedi libc.h. */
int meminfo(MemInfo *mi)
{
    int rc = _syscall2(SYS_MEMINFO, (uintptr_t)mi, (uint32_t)sizeof(MemInfo));

    /* ! A KERNEL BEFORE 0.276 KNOWS ONLY THE ELEVEN FIELDS without the swap
     * ones, and refuses the new size with EINVAL: ask again with the old one
     * and say "no swap". */
    if (rc == -22 && mi) {
        rc = _syscall2(SYS_MEMINFO, (uintptr_t)mi, (uint32_t)(11 * sizeof(unsigned int)));
        mi->swap_total_kb = mi->swap_used_kb = mi->swap_out = mi->swap_in = 0;
    }
    return rc;
}

int procinfo(ProcInfo *buf, unsigned int max, unsigned int start)
{
    return _syscall4(SYS_PROCINFO, (uintptr_t)buf, max, start,
                     (uint32_t)sizeof(ProcInfo));
}

int proc_uso(ProcUso *buf, unsigned int max, unsigned int start, const char *punto)
{
    return (int)_syscall5(SYS_PROC_USO, (uintptr_t)buf, max, start,
                          (uintptr_t)punto, (uint32_t)sizeof(ProcUso));
}

/* La misura viaggia con la chiamata: e' cosi' che il kernel si accorge se
 * questa copia di StatPerm e' andata fuori sincrono con la sua. */
int statperm(const char *path, StatPerm *p)
{
    return _syscall3(SYS_STATPERM, (uintptr_t)path, (uintptr_t)p,
                     (uint32_t)sizeof(StatPerm));
}

/* Il perche' di questa funzione — e perche' sta qui e non dentro /bin/id —
 * e' scritto accanto alla sua dichiarazione in libc.h. */
/* Il perche' della verifica nel kernel sta accanto alla dichiarazione. */
int diventa_root(const char *nome, const char *password)
{
    return _syscall2(SYS_SU, (uintptr_t)nome, (uintptr_t)password);
}

int nome_utente(unsigned int uid, char *out, unsigned int max)
{
    static char testo[4096];
    int fd, n, i = 0;

    if (!out || max < 2) return 0;

    fd = open("/boot/utenti", O_RDONLY);
    if (fd < 0) return 0;
    n = (int)read(fd, testo, sizeof(testo) - 1);
    close(fd);
    if (n < 0) n = 0;
    testo[n] = '\0';

    while (i < n) {
        int p = i, primo = -1, secondo = -1;

        while (i < n && testo[i] != '\n') {
            if (testo[i] == ':') {
                if (primo < 0)        primo = i;
                else if (secondo < 0) secondo = i;
            }
            i++;
        }
        if (i < n) i++;
        if (primo < 0 || secondo < 0) continue;

        if ((unsigned int)atoi(testo + primo + 1) == uid) {
            unsigned int l = (unsigned int)(primo - p);

            if (l >= max) l = max - 1;
            memcpy(out, testo + p, l);
            out[l] = '\0';
            return 1;
        }
    }
    return 0;
}

int diskinfo(unsigned int idx, DiskInfo *di)
{
    return _syscall3(SYS_DISKINFO, idx, (uintptr_t)di, (uint32_t)sizeof(DiskInfo));
}

int blkinfo(BlkInfo *buf, unsigned int max, unsigned int start)
{
    return _syscall4(SYS_BLKINFO, (uintptr_t)buf, max, start,
                     (uint32_t)sizeof(BlkInfo));
}

int mount(const char *dev, const char *punto, unsigned int flag)
{
    return (int)_syscall3(SYS_MOUNT, (uintptr_t)dev, (uintptr_t)punto, flag);
}

int umount(const char *punto)
{
    return (int)_syscall1(SYS_UMOUNT, (uintptr_t)punto);
}

/* ! AS MANY AS ASKED, NOT AS MANY AS ONE SYSCALL GIVES (9 December 2026):
 * the kernel answers at most 4 per call (a batch on its stack), and pm took
 * fewer than asked for the end of the table - the desktop never showed a
 * fifth mount (/disk after /, /rdboot, /proc, /tmp); toolinst and hwconfig
 * asked 16 at once and looked at 4. Fewer than max now means: no more. */
int mountinfo(MountInfo *buf, unsigned int max, unsigned int start)
{
    unsigned int presi = 0;

    while (presi < max) {
        int n = _syscall4(SYS_MOUNTINFO, (uintptr_t)(buf + presi), max - presi,
                          start + presi, (uint32_t)sizeof(MountInfo));
        if (n < 0) return presi ? (int)presi : n;
        if (n == 0) break;
        presi += (unsigned int)n;
    }
    return (int)presi;
}

int bootinstall(const char *punto, BootInstallInfo *info)
{
    return (int)_syscall5(SYS_BOOTINSTALL, (uintptr_t)punto, (uintptr_t)info,
                          (uint32_t)sizeof(BootInstallInfo), 0, 0);
}

/* =============================================================================
 * bootverify — «questi due file sarebbero mappabili?»
 *
 * ! NON SCRIVE NIENTE: ne' l'MBR ne' il settore di avvio. Calcola la mappa
 * dei settori dei due file indicati e la riporta in `info`, esattamente
 * come farebbe bootinstall — ma il disco resta com'era.
 *
 * E' cio' che permette a `install` di chiedere PRIMA se il kernel appena
 * copiato sta in un solo tratto (su FAT) o in pochi (su ext2), mentre
 * quello vecchio e' ancora al suo posto e il sistema installato funziona
 * ancora. Senza, l'unico modo di saperlo era provarci dopo aver
 * cancellato.
 *
 * `nome_s2` e `nome_k` sono i NOMI SENZA DIRECTORY e in minuscolo — la
 * directory e' sempre /boot — oppure NULL per "stage2.bin" e "kernel.bin".
 * ============================================================================= */
int bootverify(const char *punto, const char *nome_s2, const char *nome_k,
               BootInstallInfo *info)
{
    /* I due nomi viaggiano come stringhe CONSECUTIVE in un solo buffer:
     * la syscall legge la prima, salta il terminatore e legge la seconda.
     * Un registro solo invece di due, e nessun numero di syscall nuovo. */
    char nomi[128];
    uint32_t i = 0, j;

    if (nome_s2 == NULL) nome_s2 = "stage2.bin";
    if (nome_k  == NULL) nome_k  = "kernel.bin";

    for (j = 0; nome_s2[j] && i < sizeof(nomi) - 2; j++) nomi[i++] = nome_s2[j];
    nomi[i++] = '\0';
    for (j = 0; nome_k[j] && i < sizeof(nomi) - 1; j++) nomi[i++] = nome_k[j];
    nomi[i] = '\0';

    return (int)_syscall5(SYS_BOOTINSTALL, (uintptr_t)punto, (uintptr_t)info,
                          (uint32_t)sizeof(BootInstallInfo),
                          1u /* BOOTINST_VERIFICA */, (uintptr_t)nomi);
}

int partwrite(unsigned int disco, PartTabella *tab)
{
    return (int)_syscall3(SYS_PARTWRITE, disco, (uintptr_t)tab,
                          (uint32_t)sizeof(PartTabella));
}

int blkread(const char *dev, unsigned int lba, unsigned int n, void *buf)
{
    return (int)_syscall4(SYS_BLKREAD, (uintptr_t)dev, lba, n, (uintptr_t)buf);
}

int blkwrite(const char *dev, unsigned int lba, unsigned int n, const void *buf)
{
    return (int)_syscall4(SYS_BLKWRITE, (uintptr_t)dev, lba, n, (uintptr_t)buf);
}

int truncate(const char *path, unsigned int size)
{
    if (size > 2147483647u) { errno = EFBIG; return -1; }
    return (int)err_posix(_syscall2(SYS_TRUNCATE, (uintptr_t)path, size));
}

/* =============================================================================
 * IPC — wrapper userspace, vedi libc.h per la documentazione API.
 * ============================================================================= */
int ipc_send(unsigned int dest_pid, unsigned int tipo,
              const void *data, unsigned int len)
{
    return (int)_syscall4(SYS_IPC_SEND, dest_pid, tipo,
                           (uintptr_t)data, len);
}

/* =============================================================================
 * LO SCAFFALE — CHI POSSIEDE LA CASSETTA POSTALE MENTRE DUE ATTESE SI INCROCIANO
 *
 * ! LA MAILBOX E' UNA SOLA E I CONSUMATORI SONO PIU' D'UNO, ed e' da qui che
 * nasce tutto. Un'applicazione grafica riceve nella stessa coda gli eventi del
 * server a finestre E le risposte dello stack IP. Chi aspetta le une scorre i
 * messaggi finche' non trova il suo, e cio' che trova per strada e' di
 * qualcun altro.
 *
 * ! NON SI PUO' «NON LEGGERE» UN MESSAGGIO: ipc_recv toglie dalla coda del
 * kernel e non c'e' modo di sbirciare. L'unica difesa e' tenerlo da questa
 * parte, e questo scaffale e' quel posto.
 *
 * ! E STA NELLA libc, NON IN CHI FILTRA. Il problema non e' dell'HTTP ne' del
 * DNS: e' di chiunque condivida la mailbox con qualcun altro. Uno scaffale per
 * ognuno vorrebbe dire scaffali che non si vedono fra loro, cioe' un messaggio
 * messo da parte da uno e mai visto dall'altro. C'e' una sola libc.so per
 * processo — i ponti di ogni programma e di ogni .so saltano tutti li' — quindi
 * questo scaffale e' uno solo davvero.
 *
 * =============================================================================
 * ! LA REGOLA, IN UNA RIGA: CHI LEGGE NON TIENE IN MANO CIO' CHE NON E' SUO.
 *
 * Fino al 3 settembre 2026 ognuno faceva cosi': scorreva la cassetta, si METTEVA
 * DA PARTE in un vettore suo cio' che non era suo, e alla fine lo RIMETTEVA
 * qui. Metteva da parte quattro messaggi perche' quattro erano i posti dello
 * scaffale — e se lo scaffale nel frattempo non era vuoto, `ipc_rimetti`
 * rendeva -1 e quei messaggi sparivano in silenzio. Nessuno guardava quel -1.
 *
 * Adesso il giro non esiste piu': `ipc_scegli` scorre lo scaffale e la cassetta
 * insieme e cio' che non e' del chiamante RESTA DOV'E' — non passa mai per le
 * mani di chi non lo vuole, quindi non lo puo' perdere. Il filtro dice una di
 * tre cose (IPC_MIO, IPC_ALTRUI, IPC_BUTTA) e questa e' l'intera decisione di
 * proprieta': cio' che e' ALTRUI aspetta il suo padrone, cio' che e' BUTTA non
 * ha piu' padrone.
 *
 * ! ED E' QUEL CHE TOGLIE LA TRAPPOLA DEL «RIMETTERE E RILEGGERE». Lo scaffale
 * si serve PRIMA della coda del kernel: chi rimetteva un messaggio e rileggeva
 * subito se lo ritrovava davanti all'infinito. Per questo il ciclo dei messaggi
 * di exwin rimetteva solo quando non dormiva, e per questo — messo sullo
 * scaffale un messaggio dello stack — la pompa della finestra si fermava li'
 * sopra a ogni giro. Scorrere senza togliere non ha quel problema: un ALTRUI si
 * SALTA, non si rimette.
 *
 * =============================================================================
 * ! SI CONTANO I BYTE, NON I MESSAGGI, e il numero quattro se ne va.
 *
 * Prima erano quattro posti da 1536 byte l'uno: un clic del mouse — venti byte
 * — ne occupava uno intero, e quattro clic riempivano lo scaffale. Adesso c'e'
 * un pozzo di byte e una fila di descrittori: gli stessi sei kilobyte tengono
 * quattro risposte piene di rete OPPURE ventiquattro eventi del mouse, che e'
 * il caso vero. La misura non e' cambiata; la capienza per quel che ci finisce
 * davvero e' cresciuta di sei volte.
 *
 * ! L'ORDINE SI RISPETTA: prima cio' che e' sullo scaffale, e fra quelli il
 * piu' vecchio. Un messaggio messo da parte e' arrivato PRIMA di quelli che
 * ancora devono arrivare, e consegnarlo dopo vorrebbe dire riordinare una
 * coda — che per un protocollo a domanda e risposta e' il modo di far
 * combaciare la risposta sbagliata con la domanda giusta. Saltare un ALTRUI
 * non rompe l'ordine di NESSUNO: fra i messaggi di uno stesso padrone l'ordine
 * resta quello d'arrivo, ed e' l'unico che conta.
 *
 * ! E SE LO SCAFFALE SI RIEMPIE DAVVERO si butta il piu' vecchio di quelli che
 * non sono del chiamante. E' l'unica perdita rimasta in tutto il meccanismo, ed
 * e' dichiarata: chi sta aspettando una risposta la aspetta per un motivo, e
 * fermarsi qui vorrebbe dire non leggere piu' NIENTE — la cassetta piena, il
 * mittente bloccato, e la pagina che non arriva. Un evento perso e' un clic da
 * rifare. Perche' ci si arrivi servono ventiquattro messaggi non reclamati, e
 * il ciclo dei messaggi ne reclama otto per giro.
 * ============================================================================= */
#define IPC_SCAFF_MSG   24      /* quanti messaggi al massimo */
#define IPC_SCAFF_BYTE  6144    /* e quanti byte in tutto: quattro pieni */

/* =============================================================================
 * ! OGNI MESSAGGIO SULLO SCAFFALE SA DI QUALE FILO E' (29 settembre 2026).
 *
 * La cassetta IPC e' del FILO — il kernel indirizza per pid, e un filo ha il
 * suo — ma lo scaffale e' della libc, cioe' di tutto il processo. Senza questo
 * campo un filo metteva da parte la risposta dello stack IP destinata a lui, e
 * un altro filo che aspettava una risposta dello stesso tipo se la prendeva:
 * due connessioni che si scambiano i dati. Con i socket BSD, dove ogni filo di
 * un navigatore parla con lo stack per conto suo, sarebbe stata la regola.
 *
 * ! IL LUCCHETTO PROTEGGE LO SCAFFALE, NON L'ATTESA: si prende per guardare e
 * per mettere, mai mentre si dorme sulla cassetta del kernel. Tenerlo durante
 * l'attesa vorrebbe dire un filo solo alla volta in ascolto.
 * ============================================================================= */
static struct {
    IpcMessage   meta;
    unsigned int off;           /* dove stanno i dati dentro g_scaff_dati */
    unsigned int len;
    unsigned int filo;          /* il pid del filo nella cui cassetta era arrivato */
} g_scaff[IPC_SCAFF_MSG];
static volatile int g_scaff_m = 0;        /* Mutex dello scaffale */

static unsigned char g_scaff_dati[IPC_SCAFF_BYTE];
static unsigned int  g_scaff_n     = 0;   /* messaggi in fila, dal piu' vecchio */
static unsigned int  g_scaff_usati = 0;   /* byte occupati nel pozzo */

/* ! IL POZZO E' COMPATTO E RESTA COMPATTO. Togliere dal mezzo sposta indietro
 * la coda dei dati e corregge gli scostamenti di chi viene dopo: sono al piu'
 * sei kilobyte di memmove su una macchina che nel frattempo aspetta la rete.
 * L'alternativa — un pozzo a buchi con una lista di liberi — costerebbe righe
 * e frammentazione per risparmiare microsecondi che nessuno misurerebbe. */
static void scaff_togli(unsigned int i)
{
    unsigned int off = g_scaff[i].off;
    unsigned int len = g_scaff[i].len;
    unsigned int j;

    if (i >= g_scaff_n) return;

    if (len && off + len < g_scaff_usati)
        memmove(g_scaff_dati + off, g_scaff_dati + off + len,
                g_scaff_usati - (off + len));
    g_scaff_usati -= len;

    for (j = i + 1; j < g_scaff_n; j++) {
        g_scaff[j].off -= len;
        g_scaff[j - 1]  = g_scaff[j];
    }
    g_scaff_n--;
}

static int scaff_metti(const IpcMessage *meta, const void *dati,
                       unsigned int len, unsigned int filo)
{
    if (!meta) return -1;
    if (len > IPC_MSG_MAX_DATA) return -1;
    if (g_scaff_n >= IPC_SCAFF_MSG) return -1;
    if (g_scaff_usati + len > IPC_SCAFF_BYTE) return -1;

    g_scaff[g_scaff_n].meta = *meta;
    g_scaff[g_scaff_n].off  = g_scaff_usati;
    g_scaff[g_scaff_n].len  = len;
    g_scaff[g_scaff_n].filo = filo;
    if (len && dati) memcpy(g_scaff_dati + g_scaff_usati, dati, len);
    g_scaff_usati += len;
    g_scaff_n++;
    return 0;
}

int ipc_rimetti(const IpcMessage *meta, const void *dati, unsigned int len)
{
    unsigned int filo = (unsigned int)filo_id();
    int          r;

    mutex_prendi(&g_scaff_m);
    r = scaff_metti(meta, dati, len, filo);
    mutex_lascia(&g_scaff_m);
    return r;
}

/* Quanti ce ne sono PER CHI CHIEDE: i messaggi degli altri fili non si
 * possono prendere da qui, e contarli farebbe credere che c'e' posta. */
unsigned int ipc_pronto(void)
{
    unsigned int filo = (unsigned int)filo_id(), i, n = 0;

    mutex_prendi(&g_scaff_m);
    for (i = 0; i < g_scaff_n; i++)
        if (g_scaff[i].filo == filo) n++;
    mutex_lascia(&g_scaff_m);
    return n;
}

/* Serve il messaggio i-esimo a chi lo ha chiesto e lo toglie. */
static int scaff_consegna(unsigned int i, IpcMessage *out_meta,
                          void *buf, unsigned int buf_len)
{
    unsigned int q = g_scaff[i].len;

    if (out_meta) *out_meta = g_scaff[i].meta;
    if (q > buf_len) q = buf_len;
    if (q && buf) memcpy(buf, g_scaff_dati + g_scaff[i].off, q);
    scaff_togli(i);
    return (int)q;
}

/* Serve il primo messaggio dello scaffale DI QUESTO FILO, se ce n'e' uno.
 * Rende i byte, o -1. */
static int scaffale_prendi(IpcMessage *out_meta, void *buf, unsigned int buf_len)
{
    unsigned int filo, i;
    int          r = -1;

    if (g_scaff_n == 0) return -1;          /* il caso di sempre: niente lucchetto */
    filo = (unsigned int)filo_id();
    mutex_prendi(&g_scaff_m);
    for (i = 0; i < g_scaff_n; i++)
        if (g_scaff[i].filo == filo) {
            r = scaff_consegna(i, out_meta, buf, buf_len);
            break;
        }
    mutex_lascia(&g_scaff_m);
    return r;
}

int ipc_recv(IpcMessage *out_meta, void *buf, unsigned int buf_len)
{
    int r = scaffale_prendi(out_meta, buf, buf_len);

    if (r >= 0) return r;
    return (int)_syscall3(SYS_IPC_RECV, (uintptr_t)out_meta,
                           (uintptr_t)buf, buf_len);
}

static int c_e_posta(void);

int ipc_recv_timeout(IpcMessage *out_meta, void *buf, unsigned int buf_len,
                     unsigned int timeout_ms)
{
    int r = scaffale_prendi(out_meta, buf, buf_len);

    /* ! CIO' CHE E' GIA' SULLO SCAFFALE NON FA ASPETTARE, nemmeno con una
     * scadenza lunga: e' gia' arrivato. */
    if (r >= 0) return r;
    /* ! IPC_SUBITO IS A REAL "NOW" (voce 196). The kernel rounded it up, over
     * the top of 32 bits, to one tick: 10 ms for every look at an empty box,
     * and xhci.drv looks once per sector of a stick. */
    if (timeout_ms == IPC_SUBITO) {
        if (!c_e_posta()) return -ETIMEDOUT;
        timeout_ms = 1;
    }
    return (int)_syscall4(SYS_IPC_RECV_TMO, (uintptr_t)out_meta,
                           (uintptr_t)buf, buf_len, timeout_ms);
}

/* The shelf has no stamps: whatever is there comes as IPC_CHI_IGNOTO, which
 * is not root (libc.h). */
/* See libc.h. Raw values: the kernel's errno, -ENOSYS on a kernel before 0.359. */
int ipc_filtro(unsigned int modo)
{
    return (int)_syscall1(SYS_IPC_FILTRO, (uintptr_t)modo);
}

int console_utente(unsigned int azione, unsigned int arg)
{
    return (int)_syscall2(SYS_CONSOLE_UTENTE, (uintptr_t)azione, (uintptr_t)arg);
}

int ipc_recv_chi(IpcChi *out, void *buf, unsigned int buf_len,
                 unsigned int timeout_ms)
{
    IpcMessage m;
    int        r = scaffale_prendi(&m, buf, buf_len);

    if (r >= 0) {
        if (out) {
            out->sender_pid = m.sender_pid;
            out->tipo       = m.tipo;
            out->len        = m.len;
            out->uid        = IPC_CHI_IGNOTO;
            out->gid        = IPC_CHI_IGNOTO;
        }
        return r;
    }
    return (int)_syscall4(SYS_IPC_RECV_CHI, (uintptr_t)out,
                           (uintptr_t)buf, buf_len, timeout_ms);
}

/* =============================================================================
 * ipc_scegli — aspetta il PROPRIO messaggio senza toccare quelli degli altri
 *
 * ! IL BUFFER DI SERVIZIO E' UNO SOLO E STA QUI, non sulla pila. Il kernel
 * TRONCA a buf_len senza dirlo (vedi ipc_recv_timeout in kernel/ipc/ipc.c):
 * leggere dentro il buffer del chiamante vorrebbe dire mettere sullo scaffale
 * un messaggio di qualcun altro gia' tagliato, quando il chiamante ha chiesto
 * meno di 1536 byte. Sono 1536 byte di dato statico dentro la libreria
 * condivisa, non 1536 byte di pila in ogni chiamata.
 *
 * ! E NON E' RIENTRANTE, ne' ha motivo di esserlo: il filtro e' un predicato —
 * guarda mittente e tipo e risponde — e non chiama la posta.
 *
 * ! LA SCADENZA E' UNA SOLA PER TUTTA LA CHIAMATA, e prima non lo era: il
 * vecchio giro passava `ms` a OGNI lettura dentro un ciclo che poteva girare
 * sessantaquattro volte, cioe' `attendi(..., 2000)` poteva stare via due
 * minuti. Qui si scala il tempo gia' passato, e `ms == 0` continua a voler dire
 * «senza scadenza» come in tutta questa libc.
 *
 * ! E IPC_SUBITO VUOL DIRE «SOLO QUEL CHE C'E' GIA'». Non e' un doppione di una
 * scadenza corta: la scadenza piu' corta che il kernel sappia rappresentare e'
 * un tick del PIT, dieci millisecondi, e chi guarda la posta ripetutamente
 * mentre aspetta altro non puo' pagarli. Con IPC_SUBITO la cassetta si chiede a
 * poll() — che risponde senza dormire — e quando e' vuota si torna scaduti.
 * ============================================================================= */
/* ! IL BUFFER DI SERVIZIO STA SULLA PILA dal 29 settembre 2026: era statico, e
 * due fili dentro ipc_scegli insieme ci scrivevano tutti e due. Sono 1536 byte
 * per chiamata, su pile che sono di 256 KB (il principale) e 2 MB (i fili). */

/* ! C'E' POSTA NELLA CASSETTA DEL KERNEL? — chiesto senza aspettare. Serve solo
 * a IPC_SUBITO: leggere con una scadenza corta non sarebbe la stessa cosa,
 * perche' il PIT e' a 100 Hz e la scadenza piu' breve che esista e' un tick
 * intero. Otto domande da dieci millisecondi per giro sono ottanta millisecondi
 * di pompa che non pompa — e la pompa dei messaggi gira mentre si scarica una
 * pagina, cioe' proprio quando quel tempo conta. */
static int c_e_posta(void)
{
    struct pollfd p;

    p.fd = POLL_FD_IPC;
    p.events = POLL_IN;
    p.revents = 0;
    return (int)_syscall3(SYS_POLL, (uintptr_t)&p, 1u, 0u) > 0;
}

static int ipc_scegli_su(IpcFiltro filtro, void *dato, IpcMessage *out_meta,
                         void *buf, unsigned int buf_len, unsigned int ms,
                         unsigned int num);

int ipc_scegli(IpcFiltro filtro, void *dato, IpcMessage *out_meta,
               void *buf, unsigned int buf_len, unsigned int ms)
{
    return ipc_scegli_su(filtro, dato, out_meta, buf, buf_len, ms, SYS_IPC_RECV_TMO);
}

/* num = the recv to use: SYS_IPC_RECV_TMO, or _SEG / _SEG_R (voce 37) */
static int ipc_scegli_su(IpcFiltro filtro, void *dato, IpcMessage *out_meta,
                         void *buf, unsigned int buf_len, unsigned int ms,
                         unsigned int num)
{
    unsigned int  i = 0;
    unsigned int  inizio = uptime_ms();
    unsigned int  filo;
    unsigned char posta[IPC_MSG_MAX_DATA];

    if (!filtro) return ipc_recv_timeout(out_meta, buf, buf_len, ms);

    /* Prima lo scaffale, dal piu' vecchio: cio' che e' gia' in casa non fa
     * aspettare nessuno. Un ALTRUI si salta e resta al suo posto — e quel che
     * e' arrivato a un altro filo non si guarda nemmeno. */
    filo = (unsigned int)filo_id();
    mutex_prendi(&g_scaff_m);
    while (i < g_scaff_n) {
        int d;

        if (g_scaff[i].filo != filo) { i++; continue; }
        d = filtro(&g_scaff[i].meta, dato);
        if (d == IPC_MIO) {
            int r = scaff_consegna(i, out_meta, buf, buf_len);
            mutex_lascia(&g_scaff_m);
            return r;
        }
        if (d == IPC_BUTTA) { scaff_togli(i); continue; }
        i++;
    }
    mutex_lascia(&g_scaff_m);

    /* Poi la cassetta del kernel. */
    for (;;) {
        IpcMessage   meta;
        unsigned int resta;
        int          r;

        if (ms == IPC_SUBITO) {
            /* Solo quel che c'e' gia': se la cassetta e' vuota si torna
             * subito, senza pagare nemmeno un tick. */
            if (!c_e_posta()) return -ETIMEDOUT;
            resta = 1;
        } else if (ms == 0) {
            resta = 0;                      /* senza scadenza */
        } else {
            unsigned int passati = uptime_ms() - inizio;

            if (passati >= ms) return -ETIMEDOUT;
            resta = ms - passati;
        }

        r = (int)_syscall4(num == SYS_IPC_RECV_TMO ? num : pn(num), (uintptr_t)&meta,
                           (uintptr_t)posta, IPC_MSG_MAX_DATA, resta);
        if (r < 0) return r;

        {
            unsigned int q = meta.len;
            int          d;

            if (q > IPC_MSG_MAX_DATA) q = IPC_MSG_MAX_DATA;
            d = filtro(&meta, dato);

            if (d == IPC_MIO) {
                unsigned int c = q;

                if (out_meta) *out_meta = meta;
                if (c > buf_len) c = buf_len;
                if (c && buf) memcpy(buf, posta, c);
                return (int)c;
            }

            if (d == IPC_BUTTA) continue;

            /* ALTRUI: aspetta il suo padrone sullo scaffale. E se non c'e'
             * piu' posto si fa spazio buttando il piu' vecchio che non e' del
             * chiamante — vedi il perche' in cima. */
            mutex_prendi(&g_scaff_m);
            while (scaff_metti(&meta, posta, q, filo) < 0) {
                unsigned int k;
                int          buttato = 0;

                /* ! IL PIU' VECCHIO CHE NON E' DEL CHIAMANTE, e se ne serve
                 * piu' d'uno se ne butta piu' d'uno: fermarsi al primo
                 * lascerebbe cadere in silenzio il messaggio che si sta
                 * cercando di mettere via, che e' esattamente cio' che questa
                 * funzione esiste per non fare. Uno dei posti si libera
                 * sempre: quel che e' del chiamante e' gia' stato consegnato
                 * dalla scorsa dello scaffale, qui sopra. */
                for (k = 0; k < g_scaff_n; k++)
                    if (g_scaff[k].filo == filo &&
                        filtro(&g_scaff[k].meta, dato) != IPC_MIO) {
                        scaff_togli(k);
                        buttato = 1;
                        break;
                    }
                /* Nessuno dei miei da buttare: il piu' vecchio in assoluto. */
                if (!buttato && g_scaff_n > 0) { scaff_togli(0); buttato = 1; }

                if (!buttato) break;
            }
            mutex_lascia(&g_scaff_m);
        }
    }
}

int time_now(RtcTime *t)
{
    return (int)_syscall1(SYS_TIME, (uintptr_t)t);
}

/* Rimette l'orologio. Come time_now, rende 0 o un -errno: e' una chiamata
 * di EX-OS, non di POSIX — vedi la nota sui ritorni in cima a questo file. */
static int g_tod_pronto;    /* vedi tod_adesso(), piu' sotto */

int time_set(const RtcTime *t)
{
    int r = (int)_syscall1(SYS_TIME_SET, (uintptr_t)t);

    /* Chi ha appena rimesso l'orologio lo rilegge alla prossima domanda,
     * senza aspettare il minuto: e' l'unico che SA che e' cambiato. */
    if (r == 0) g_tod_pronto = 0;
    return r;
}

/* =============================================================================
 * Data e ora nella forma del C standard
 *
 * time_now() da' i campi separati come li tiene l'orologio CMOS; time() e
 * localtime() danno la stessa informazione nella forma che si aspetta il
 * codice scritto per un sistema POSIX — un conteggio di secondi da
 * un'origine, e la struttura che lo rimette in pezzi.
 *
 * (0.340) THE ZONE EXISTS. The CMOS clock of EX-OS is local time; time()
 * gives UTC seconds, comparable with any other machine, through the zone of
 * the kernel (fuso_utc_da_locale below); localtime() moves them back. Until
 * 0.339 time() counted the local clock as UTC, and a certificate made here
 * started an hour in the future for everyone else.
 *
 * L'algoritmo delle date e' quello dei "giorni civili" di Hinnant: niente
 * tabelle dei mesi, niente casi speciali per gli anni bisestili, e va
 * avanti e indietro con la stessa aritmetica. Il trucco e' spostare
 * l'inizio dell'anno a marzo, cosi' il 29 febbraio finisce IN FONDO
 * all'anno e smette di spostare tutti i mesi che lo seguono.
 * ============================================================================= */

/* Giorni fra il 1970-01-01 e la data data. */
static long giorni_da_civile(long anno, unsigned mese, unsigned giorno)
{
    anno -= (mese <= 2);

    const long     era = (anno >= 0 ? anno : anno - 399) / 400;
    const unsigned add = (unsigned)(anno - era * 400);            /* 0..399 */
    const unsigned gda = (153u * (mese + (mese > 2 ? -3u : 9u)) + 2u) / 5u
                         + giorno - 1u;                            /* 0..365 */
    const unsigned gde = add * 365u + add / 4u - add / 100u + gda; /* 0..146096 */

    return era * 146097L + (long)gde - 719468L;
}

/* L'inverso: dal numero di giorni alla data. */
static void civile_da_giorni(long g, long *anno, unsigned *mese, unsigned *giorno)
{
    g += 719468L;

    const long     era = (g >= 0 ? g : g - 146096L) / 146097L;
    const unsigned gde = (unsigned)(g - era * 146097L);            /* 0..146096 */
    const unsigned add = (gde - gde / 1460u + gde / 36524u - gde / 146096u) / 365u;
    const long     a   = (long)add + era * 400L;
    const unsigned gda = gde - (365u * add + add / 4u - add / 100u);
    const unsigned mp  = (5u * gda + 2u) / 153u;                   /* 0..11 */
    const unsigned d   = gda - (153u * mp + 2u) / 5u + 1u;         /* 1..31 */
    const unsigned m   = mp + (mp < 10u ? 3u : -9u);               /* 1..12 */

    *anno   = a + (m <= 2u);
    *mese   = m;
    *giorno = d;
}

/* =============================================================================
 * (0.340) THE ZONE. The CMOS clock keeps local time; time() is UTC. The
 * kernel knows the zone (SYS_FUSO, from /boot/fuso.cfg): minutes east of UTC
 * and the European summer rule, the same code as kernel/arch/x86/rtc.c. Asked
 * again once a minute, so `date -fuso:` reaches a program that is running.
 * A kernel before 0.340 says ENOSYS: UTC+1 with summer time, as `date`.
 * ============================================================================= */
static int32_t      g_fuso[2]     = { 60, 1 };
static int          g_fuso_letto  = 0;
static unsigned int g_fuso_ms     = 0;

static const char *fuso_nome(int legale);
#ifndef EXOS_LIBC_SO       /* the three globals are not in libc.so, see tzset */
extern long  timezone;
extern int   daylight;
extern char *tzname[2];
#endif

static void fuso_aggiorna(void)
{
    unsigned int ora = uptime_ms();
    int32_t      f[2];

    if (g_fuso_letto && ora - g_fuso_ms < 60000u) return;
    if ((int)_syscall1(SYS_FUSO, (uintptr_t)f) == 0) { g_fuso[0] = f[0]; g_fuso[1] = f[1]; }
    g_fuso_letto = 1;
    g_fuso_ms    = ora;
#ifndef EXOS_LIBC_SO
    timezone  = -(long)g_fuso[0] * 60L;          /* POSIX: seconds WEST */
    daylight  = g_fuso[1];
    tzname[0] = (char *)fuso_nome(0);
    tzname[1] = (char *)fuso_nome(g_fuso[1]);
#endif
}

/* The zone of the kernel, for `date -fuso` (see libc.h). */
int fuso_get(int *minuti, int *ue)
{
    int32_t f[2];
    int     r = (int)_syscall1(SYS_FUSO, (uintptr_t)f);

    if (r < 0) return r;
    if (minuti) *minuti = f[0];
    if (ue)     *ue     = f[1];
    return 0;
}

int fuso_set(int minuti, int ue)
{
    int r = (int)_syscall2(SYS_FUSO_SET, (uintptr_t)minuti, (uintptr_t)ue);

    if (r == 0) g_fuso_letto = 0;      /* this process sees it at once */
    return r;
}

/* The last Sunday of the month, 01:00 UTC. */
static long ultima_domenica_ue(long anno, unsigned mese)
{
    long g = giorni_da_civile(anno, mese, 31u), w = (g + 4) % 7;

    if (w < 0) w += 7;
    return (g - w) * 86400L + 3600L;
}

static int fuso_legale(long utc)
{
    long     g = utc / 86400L, anno;
    unsigned m, d;

    if (!g_fuso[1]) return 0;
    if (utc % 86400L < 0) g--;
    civile_da_giorni(g, &anno, &m, &d);
    return utc >= ultima_domenica_ue(anno, 3u) && utc < ultima_domenica_ue(anno, 10u);
}

/* The European names where they exist, otherwise "+0530" as POSIX allows. */
static const char *fuso_nome(int legale)
{
    static char altro[2][8];
    long        m = g_fuso[0] + (legale ? 60 : 0), a = m < 0 ? -m : m;

    if (g_fuso[1] && g_fuso[0] == 0)   return legale ? "WEST" : "WET";
    if (g_fuso[1] && g_fuso[0] == 60)  return legale ? "CEST" : "CET";
    if (g_fuso[1] && g_fuso[0] == 120) return legale ? "EEST" : "EET";
    if (m == 0) return "UTC";
    if (a % 60) snprintf(altro[legale], sizeof(altro[0]), "%c%02ld%02ld", m < 0 ? '-' : '+', a / 60, a % 60);
    else        snprintf(altro[legale], sizeof(altro[0]), "%c%02ld", m < 0 ? '-' : '+', a / 60);
    return altro[legale];
}

/* Seconds east of UTC at that instant. */
static long fuso_scarto(long utc, int *legale)
{
    int l;

    fuso_aggiorna();
    l = fuso_legale(utc);
    if (legale) *legale = l;
    return (long)g_fuso[0] * 60L + (l ? 3600L : 0L);
}

/* ! The October hour that repeats is taken the first time; the March hour
 * that does not exist comes out an hour later. As the kernel does. */
static long fuso_utc_da_locale(long locale)
{
    long u;

    fuso_aggiorna();
    u = locale - (long)g_fuso[0] * 60L;
    return fuso_legale(u - 3600L) ? u - 3600L : u;
}

/* The seconds from the epoch of the CMOS clock, as UTC, or -1 if it does
 * not answer. */
static long ora_cmos(void)
{
    RtcTime r;

    if (time_now(&r) < 0) return -1;
    return fuso_utc_da_locale(giorni_da_civile((long)r.anno, r.mese, r.giorno) * 86400L
           + (long)r.ora * 3600L + (long)r.minuto * 60L + (long)r.secondo);
}

/* =============================================================================
 * ! L'OROLOGIO CMOS SI LEGGE UNA VOLTA, POI SI CONTA DAL TIMER (7 ottobre 2026)
 *
 * time() e clock_gettime(CLOCK_REALTIME) leggevano il CMOS a ogni chiamata:
 * una trentina di accessi alle porte 0x70/0x71, piu' l'attesa che l'orologio
 * finisca di aggiornarsi. Firefox chiede l'ora 1,7 milioni di volte in un
 * quarto d'ora, e misurato dal kernel erano 209 secondi passati li' dentro.
 * In piu' i secondi venivano dal CMOS e i millisecondi da uptime_ms(), due
 * orologi con la fase diversa: dentro lo stesso secondo l'ora poteva tornare
 * indietro di quasi un secondo.
 *
 * Adesso il CMOS da' la base alla prima domanda, e da li' l'ora e' la base
 * piu' il tempo del timer: secondi e millisecondi dallo stesso orologio, lo
 * stesso per time(), gettimeofday() e clock_gettime(). Una volta al minuto il
 * CMOS si rilegge, e la base si sposta SOLO se la differenza e' di due secondi
 * o piu': e' il caso di chi ha cambiato la data con time_set(), non della
 * deriva di un tick. Senza quel caso l'ora non torna mai indietro (vedi piu'
 * sotto, a gettimeofday, che cosa succede a GCC quando lo fa).
 * ========================================================================== */
static long         g_tod_base_sec = 0;
static unsigned int g_tod_base_ms  = 0;
static unsigned int g_tod_visto_ms = 0;
static int          g_tod_pronto   = 0;

static int tod_adesso(long *sec, unsigned int *ms)
{
    unsigned int ora_ms = uptime_ms(), trascorsi;

    if (!g_tod_pronto) {
        long c = ora_cmos();
        if (c < 0) return -1;
        g_tod_base_sec = c;
        g_tod_base_ms  = ora_ms;
        g_tod_visto_ms = ora_ms;
        g_tod_pronto   = 1;
    } else if (ora_ms - g_tod_visto_ms >= 60000u) {
        long c, d;
        g_tod_visto_ms = ora_ms;
        c = ora_cmos();
        if (c >= 0) {
            d = c - (g_tod_base_sec + (long)((ora_ms - g_tod_base_ms) / 1000u));
            if (d >= 2 || d <= -2) {
                g_tod_base_sec = c;
                g_tod_base_ms  = ora_ms;
            }
        }
    }
    trascorsi = ora_ms - g_tod_base_ms;   /* corretto anche all'avvolgimento */
    *sec = g_tod_base_sec + (long)(trascorsi / 1000u);
    *ms  = trascorsi % 1000u;
    return 0;
}

time_t time(time_t *t)
{
    long         sec;
    unsigned int ms;

    /* L'orologio non risponde: (time_t)-1 e' il modo con cui il C standard
     * dice "non lo so". Ritornare 0 sarebbe il 1970 spacciato per buono. */
    if (tod_adesso(&sec, &ms) < 0) sec = -1;
    if (t) *t = (time_t)sec;
    return (time_t)sec;
}

/* Il risultato sta in una struttura statica, come vuole l'interfaccia del
 * C standard: due chiamate di seguito e la prima e' persa. */
static struct tm tm_statica;

struct tm *gmtime(const time_t *t)
{
    if (t == NULL) return NULL;

    long     secondi = (long)*t;
    long     giorni  = secondi / 86400L;
    long     resto   = secondi % 86400L;

    /* Prima del 1970 il resto sarebbe negativo e l'ora verrebbe assurda:
     * si prende in prestito un giorno, che e' cio' che fa la divisione
     * euclidea e non quella del C. */
    if (resto < 0) { resto += 86400L; giorni -= 1; }

    long     anno;
    unsigned mese, giorno;
    civile_da_giorni(giorni, &anno, &mese, &giorno);

    tm_statica.tm_sec   = (int)(resto % 60);
    tm_statica.tm_min   = (int)((resto / 60) % 60);
    tm_statica.tm_hour  = (int)(resto / 3600);
    tm_statica.tm_mday  = (int)giorno;
    tm_statica.tm_mon   = (int)mese - 1;          /* 0..11, come vuole tm */
    tm_statica.tm_year  = (int)(anno - 1900);     /* anni dal 1900 */
    /* Il 1970-01-01 era un giovedi', cioe' il giorno 4 della settimana che
     * comincia di domenica. Il resto negativo si corregge come sopra. */
    tm_statica.tm_wday  = (int)((giorni + 4) % 7);
    if (tm_statica.tm_wday < 0) tm_statica.tm_wday += 7;
    tm_statica.tm_yday  = (int)(giorni - giorni_da_civile(anno, 1, 1));
    tm_statica.tm_isdst = 0;
    tm_statica.tm_gmtoff = 0;
    tm_statica.tm_zone   = "UTC";

    return &tm_statica;
}

/* (0.340) UTC moved by the zone of that instant, see fuso_scarto. */
struct tm *localtime(const time_t *t)
{
    time_t x;
    long   sc;
    int    legale;

    if (t == NULL) return NULL;
    sc = fuso_scarto((long)*t, &legale);
    x  = *t + (time_t)sc;
    gmtime(&x);
    tm_statica.tm_isdst  = legale;
    tm_statica.tm_gmtoff = sc;
    tm_statica.tm_zone   = fuso_nome(legale);
    return &tm_statica;
}

/* =============================================================================
 * gmtime_r / localtime_r — le stesse, ma nella memoria di chi chiama
 *
 * ! NON SONO UN VEZZO POSIX: sono cio' che permette a due chiamate di
 * convivere. `gmtime` tiene il risultato in una struttura statica, quindi
 *
 *     printf("%d %d", gmtime(&a)->tm_year, gmtime(&b)->tm_year);
 *
 * stampa due volte lo stesso anno e non se ne accorge nessuno. Il codice di
 * terzi le da' per scontate — QuickJS non compila senza `localtime_r`.
 *
 * ! E RIEMPIONO ANCHE tm_gmtoff E tm_zone, che la versione statica lascia a
 * zero: qui la struttura e' di chi chiama, ed e' l'unico posto dove si sa che
 * ha la forma di OGGI. Vedi il commento su struct tm in libc.h.
 * ============================================================================= */
struct tm *gmtime_r(const time_t *t, struct tm *out)
{
    struct tm *s;

    if (t == NULL || out == NULL) return NULL;

    s = gmtime(t);
    if (s == NULL) return NULL;

    *out = *s;
    out->tm_gmtoff = 0;
    out->tm_zone   = "UTC";
    return out;
}

struct tm *localtime_r(const time_t *t, struct tm *out)
{
    time_t x;
    long   sc;
    int    legale;

    if (t == NULL || out == NULL) return NULL;
    sc = fuso_scarto((long)*t, &legale);
    x  = *t + (time_t)sc;
    if (gmtime_r(&x, out) == NULL) return NULL;
    out->tm_isdst  = legale;
    out->tm_gmtoff = sc;
    out->tm_zone   = fuso_nome(legale);
    return out;
}

/* =============================================================================
 * mktime — l'inversa di gmtime
 *
 * ! NORMALIZZA LA STRUTTURA CHE RICEVE, e non e' un effetto collaterale:
 * e' meta' del suo lavoro. Chi vuole «il primo del mese prossimo» scrive
 * `tm.tm_mon += 1` e chiama mktime, che accetta un mese 12 e lo trasforma
 * in gennaio dell'anno dopo. Da qui il fatto che il parametro NON e'
 * const: i campi tornano indietro corretti, tm_wday e tm_yday compresi —
 * quelli in ingresso vengono IGNORATI, come dice lo standard.
 *
 * (0.340) timegm reads the fields as UTC, mktime as local time (the zone
 * of fuso_scarto). ! tm_isdst in input is ignored, as if it were -1: the
 * rule decides, so a struct zeroed by memset gives the hour it says.
 * ============================================================================= */
time_t timegm(struct tm *tm)
{
    long anno, mese, giorni, secondi;

    if (tm == NULL) return (time_t)-1;

    /* I mesi si normalizzano per primi, perche' da quanti giorni ha un
     * mese dipende tutto il resto. La divisione dev'essere EUCLIDEA: con
     * quella del C, un tm_mon negativo darebbe un anno sbagliato. */
    anno = (long)tm->tm_year + 1900L;
    mese = (long)tm->tm_mon;
    anno += mese / 12L;
    mese %= 12L;
    if (mese < 0) { mese += 12L; anno -= 1L; }

    /* Giorno, ora, minuto e secondo possono essere fuori intervallo quanto
     * vogliono: si sommano tutti in secondi e ci pensa la conversione
     * inversa a rimetterli a posto. E' il motivo per cui `tm.tm_sec += 90`
     * e' un modo legittimo di dire "novanta secondi dopo". */
    giorni  = giorni_da_civile(anno, (unsigned)mese + 1u, 1u)
              + (long)tm->tm_mday - 1L;
    secondi = giorni * 86400L
              + (long)tm->tm_hour * 3600L
              + (long)tm->tm_min * 60L
              + (long)tm->tm_sec;

    /* La struttura torna indietro normalizzata: e' cio' per cui la si
     * passa non-const. */
    {
        time_t      quando = (time_t)secondi;
        struct tm  *rifatto = gmtime(&quando);
        /* =====================================================================
         * ! CAMPO PER CAMPO, E NON `*tm = *rifatto`, ED E' UN'ABI CHE SI
         * ROMPEVA IN SILENZIO.
         *
         * La struttura di chi chiama e' SUA: sta sulla sua pila, e ha la forma
         * che aveva l'header con cui e' stato compilato. Copiarci sopra una
         * `struct tm` intera vuol dire scriverci `sizeof(struct tm)` byte di
         * OGGI — e il giorno in cui la struttura e' cresciuta (tm_gmtoff e
         * tm_zone, agosto 2026) sarebbero stati otto byte oltre la variabile
         * di un programma compilato ieri. Sulla pila, cioe' sopra qualcos'altro
         * di suo.
         *
         * ! E I CAMPI NUOVI NON SI TOCCANO APPOSTA: mktime normalizza una data,
         * e il fuso non e' una cosa che normalizza. Chi li vuole riempiti
         * chiama gmtime_r, che scrive in una struttura di cui conosce la
         * forma perche' gliel'ha data lui.
         * ===================================================================== */
        if (rifatto != NULL && rifatto != tm) {
            tm->tm_sec   = rifatto->tm_sec;
            tm->tm_min   = rifatto->tm_min;
            tm->tm_hour  = rifatto->tm_hour;
            tm->tm_mday  = rifatto->tm_mday;
            tm->tm_mon   = rifatto->tm_mon;
            tm->tm_year  = rifatto->tm_year;
            tm->tm_wday  = rifatto->tm_wday;
            tm->tm_yday  = rifatto->tm_yday;
            tm->tm_isdst = rifatto->tm_isdst;
        }
        return quando;
    }
}

time_t mktime(struct tm *tm)
{
    time_t     u;
    struct tm *r;

    if (tm == NULL) return (time_t)-1;
    u = (time_t)fuso_utc_da_locale((long)timegm(tm));
    /* field by field, as timegm above: the struct has the caller's shape */
    r = localtime(&u);
    if (r != NULL && r != tm) {
        tm->tm_sec  = r->tm_sec;  tm->tm_min  = r->tm_min;  tm->tm_hour  = r->tm_hour;
        tm->tm_mday = r->tm_mday; tm->tm_mon  = r->tm_mon;  tm->tm_year  = r->tm_year;
        tm->tm_wday = r->tm_wday; tm->tm_yday = r->tm_yday; tm->tm_isdst = r->tm_isdst;
    }
    return u;
}

/* asctime e ctime — la data in venticinque caratteri e una riga a capo.
 *
 * "Sun Aug  2 17:04:05 2026\n", che e' la forma fissa dello standard: non
 * dipende dalla locale, non si puo' configurare, e la lunghezza e' sempre
 * la stessa. E' quella che stampa `ar tv` per la data di ogni membro.
 *
 * ! IL RISULTATO STA IN UN BUFFER STATICO, come vuole lo standard: la
 * chiamata successiva lo sovrascrive. Due date da stampare insieme vanno
 * copiate, o la seconda cancella la prima — ed e' un difetto che si vede
 * solo quando ce ne sono due. Vale anche per gmtime e localtime, che qui
 * sopra hanno la stessa nota. */
size_t strftime(char *buf, size_t max, const char *fmt, const struct tm *tm);

char *asctime(const struct tm *tm)
{
    static char buf[32];

    if (tm == NULL) return NULL;
    strftime(buf, sizeof(buf), "%c\n", tm);
    return buf;
}

char *ctime(const time_t *t)
{
    struct tm *tm = localtime(t);
    return (tm == NULL) ? NULL : asctime(tm);
}

/* asctime_r, ctime_r (POSIX, 5 November 2026, Valkey's sentinel): the same
 * 26 characters in the caller's buffer, which must hold 26 as POSIX says. */
char *asctime_r(const struct tm *tm, char *buf)
{
    if (tm == NULL || buf == NULL) return NULL;
    strftime(buf, 26, "%c\n", tm);
    return buf;
}

char *ctime_r(const time_t *t, char *buf)
{
    struct tm tm;

    if (localtime_r(t, &tm) == NULL) return NULL;
    return asctime_r(&tm, buf);
}

/* =============================================================================
 * The dates of a file: SYS_TEMPI (kernel 0.373). Until then nothing could
 * change them and utime/utimes said yes without doing it; Qt (QFile::
 * setFileTime), make, tar, cp -p want them. VfsTempi is kernel/include/vfs.h.
 * ! A KERNEL BEFORE 0.373 (ENOSYS: netupdate puts the libc in at once, the
 * kernel at the reboot): what was said before - 0 if the file is there -
 * for utime and utimes, whose callers (objcopy, strip, NSS) warn at every
 * failure; utimensat and futimens say ENOSYS, the truth.
 * ============================================================================= */
#define SYS_TEMPI 285
typedef struct {
    long long atime, mtime;
    uint32_t  quali, riserva;           /* 1 a, 2 m, 4 a = now, 8 m = now */
} TempiK;
#define UTIME_NOW_  ((1l << 30) - 1l)
#define UTIME_OMIT_ ((1l << 30) - 2l)

static int tempi_k(const char *path, int fd, const struct timespec *ts, int vecchio_ok)
{
    TempiK  k;
    int32_t r;
    int     i;

    memset(&k, 0, sizeof(k));
    for (i = 0; i < 2; i++) {
        uint32_t fisso = i ? 2u : 1u, ora = i ? 8u : 4u;

        if (!ts || ts[i].tv_nsec == UTIME_NOW_) { k.quali |= ora; continue; }
        if (ts[i].tv_nsec == UTIME_OMIT_) continue;
        if (ts[i].tv_nsec < 0 || ts[i].tv_nsec > 999999999l) { errno = EINVAL; return -1; }
        if (i) k.mtime = (long long)ts[i].tv_sec; else k.atime = (long long)ts[i].tv_sec;
        k.quali |= fisso;
    }
    r = _syscall3(SYS_TEMPI, (uintptr_t)path, (uint32_t)fd, (uintptr_t)&k);
    if (r == -ENOSYS && vecchio_ok && path) {   /* futimes is new: ENOSYS is right */
        struct stat st;

        return stat(path, &st);
    }
    if (r < 0) { errno = -r; return -1; }
    return 0;
}

int utimensat(int dirfd, const char *path, const struct timespec ts[2], int flag)
{
    (void)flag;                         /* no symbolic links to not follow */
    if (!path) { errno = EFAULT; return -1; }
#ifdef EXOS_DIRFD
    {
        char *p = at_percorso(dirfd, path);
        int   r;

        if (!p) return -1;
        r = tempi_k(p, -1, ts, 0);
        free(p);
        return r;
    }
#else
    if (dirfd != -100 /* AT_FDCWD */ && path[0] != '/') { errno = ENOSYS; return -1; }
    return tempi_k(path, -1, ts, 0);
#endif
}

int futimens(int fd, const struct timespec ts[2])
{
    return tempi_k(NULL, fd, ts, 0);
}

/* utime: struct utimbuf { time_t actime, modtime; }; NULL = now */
int utime(const char *path, const void *tempi)
{
    const time_t   *u = (const time_t *)tempi;
    struct timespec ts[2];

    if (!path) { errno = EFAULT; return -1; }
    if (!u) return tempi_k(path, -1, NULL, 1);
    ts[0].tv_sec = u[0]; ts[0].tv_nsec = 0;
    ts[1].tv_sec = u[1]; ts[1].tv_nsec = 0;
    return tempi_k(path, -1, ts, 1);
}

/* =============================================================================
 * strftime — la data scritta come chiede il chiamante
 *
 * Non e' completa e lo dice: ci sono le conversioni che il codice reale
 * usa davvero (%Y %m %d %H %M %S %y %j %a %A %b %B %p %e %n %t %z %Z %%
 * piu' le composte %F %T %D %R %c %x %X). Quelle mancanti — la settimana
 * ISO, le varianti E e O della locale — si copiano NELLA loro forma
 * letterale invece di sparire, cosi' chi legge l'uscita vede che manca
 * qualcosa invece di trovare un buco silenzioso.
 *
 * ! %Z e %z DICONO SEMPRE UTC E +0000, e non e' una scorciatoia: EX-OS
 * non ha fusi orari, localtime() e' gmtime() (vedi qui sopra), e l'ora che
 * si stampa e' quella dell'orologio CMOS presa per buona. Scrivere il
 * nome di un fuso qualunque sarebbe l'unico modo di sbagliare davvero.
 *
 * I nomi dei giorni e dei mesi sono in inglese perche' e' quello che dice
 * la locale "C", l'unica che c'e' (vedi setlocale piu' sopra): un listato
 * di gas con i mesi in italiano sarebbe un file che nessun altro
 * strumento sa rileggere.
 * ============================================================================= */
static const char *g_giorni[7] = {
    "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"
};
static const char *g_mesi[12] = {
    "January", "February", "March", "April", "May", "June",
    "July", "August", "September", "October", "November", "December"
};

/* Accoda cio' che ci sta e tiene il conto di quanto e' stato scritto.
 * `*n` puo' superare `max`: e' il modo di sapere alla fine che non ci
 * stava, che e' quello che strftime deve riportare (zero). */
static void sf_str(char *buf, size_t max, size_t *n, const char *s)
{
    while (*s) {
        if (*n + 1 < max) buf[*n] = *s;
        (*n)++;
        s++;
    }
}

static void sf_num(char *buf, size_t max, size_t *n, long v, int cifre, char riempi)
{
    char tmp[16];
    int  i = 0, neg = 0;

    if (v < 0) { neg = 1; v = -v; }
    do { tmp[i++] = (char)('0' + (v % 10)); v /= 10; } while (v > 0 && i < 15);
    while (i < cifre) tmp[i++] = riempi;
    if (neg && i < 15) tmp[i++] = '-';

    while (i > 0) {
        i--;
        if (*n + 1 < max) buf[*n] = tmp[i];
        (*n)++;
    }
}

size_t strftime(char *buf, size_t max, const char *fmt, const struct tm *tm)
{
    size_t n = 0;

    if (buf == NULL || fmt == NULL || tm == NULL || max == 0) return 0;

    for (; *fmt; fmt++) {
        if (*fmt != '%') {
            if (n + 1 < max) buf[n] = *fmt;
            n++;
            continue;
        }

        fmt++;
        if (*fmt == '\0') break;

        switch (*fmt) {
            case 'Y': sf_num(buf, max, &n, tm->tm_year + 1900, 4, '0'); break;
            case 'y': sf_num(buf, max, &n, (tm->tm_year + 1900) % 100, 2, '0'); break;
            case 'm': sf_num(buf, max, &n, tm->tm_mon + 1, 2, '0'); break;
            case 'd': sf_num(buf, max, &n, tm->tm_mday, 2, '0'); break;
            case 'e': sf_num(buf, max, &n, tm->tm_mday, 2, ' '); break;
            case 'H': sf_num(buf, max, &n, tm->tm_hour, 2, '0'); break;
            case 'M': sf_num(buf, max, &n, tm->tm_min, 2, '0'); break;
            case 'S': sf_num(buf, max, &n, tm->tm_sec, 2, '0'); break;
            case 'j': sf_num(buf, max, &n, tm->tm_yday + 1, 3, '0'); break;

            case 'I': {
                int h = tm->tm_hour % 12;
                sf_num(buf, max, &n, (h == 0) ? 12 : h, 2, '0');
                break;
            }
            case 'p': sf_str(buf, max, &n, (tm->tm_hour < 12) ? "AM" : "PM"); break;

            case 'a':
                if (tm->tm_wday >= 0 && tm->tm_wday < 7) {
                    char corto[4];
                    corto[0] = g_giorni[tm->tm_wday][0];
                    corto[1] = g_giorni[tm->tm_wday][1];
                    corto[2] = g_giorni[tm->tm_wday][2];
                    corto[3] = '\0';
                    sf_str(buf, max, &n, corto);
                }
                break;
            case 'A':
                if (tm->tm_wday >= 0 && tm->tm_wday < 7)
                    sf_str(buf, max, &n, g_giorni[tm->tm_wday]);
                break;
            case 'b':
            case 'h':
                if (tm->tm_mon >= 0 && tm->tm_mon < 12) {
                    char corto[4];
                    corto[0] = g_mesi[tm->tm_mon][0];
                    corto[1] = g_mesi[tm->tm_mon][1];
                    corto[2] = g_mesi[tm->tm_mon][2];
                    corto[3] = '\0';
                    sf_str(buf, max, &n, corto);
                }
                break;
            case 'B':
                if (tm->tm_mon >= 0 && tm->tm_mon < 12)
                    sf_str(buf, max, &n, g_mesi[tm->tm_mon]);
                break;

            /* Le composte, scritte in termini delle semplici. */
            case 'F':
                sf_num(buf, max, &n, tm->tm_year + 1900, 4, '0');
                sf_str(buf, max, &n, "-");
                sf_num(buf, max, &n, tm->tm_mon + 1, 2, '0');
                sf_str(buf, max, &n, "-");
                sf_num(buf, max, &n, tm->tm_mday, 2, '0');
                break;
            case 'D':
            case 'x':
                sf_num(buf, max, &n, tm->tm_mon + 1, 2, '0');
                sf_str(buf, max, &n, "/");
                sf_num(buf, max, &n, tm->tm_mday, 2, '0');
                sf_str(buf, max, &n, "/");
                sf_num(buf, max, &n, (tm->tm_year + 1900) % 100, 2, '0');
                break;
            case 'T':
            case 'X':
                sf_num(buf, max, &n, tm->tm_hour, 2, '0');
                sf_str(buf, max, &n, ":");
                sf_num(buf, max, &n, tm->tm_min, 2, '0');
                sf_str(buf, max, &n, ":");
                sf_num(buf, max, &n, tm->tm_sec, 2, '0');
                break;
            case 'R':
                sf_num(buf, max, &n, tm->tm_hour, 2, '0');
                sf_str(buf, max, &n, ":");
                sf_num(buf, max, &n, tm->tm_min, 2, '0');
                break;
            case 'c':
                /* "Sun Aug  2 17:30:00 2026", la forma della locale "C". */
                if (tm->tm_wday >= 0 && tm->tm_wday < 7) {
                    char corto[4];
                    corto[0] = g_giorni[tm->tm_wday][0];
                    corto[1] = g_giorni[tm->tm_wday][1];
                    corto[2] = g_giorni[tm->tm_wday][2];
                    corto[3] = '\0';
                    sf_str(buf, max, &n, corto);
                    sf_str(buf, max, &n, " ");
                }
                if (tm->tm_mon >= 0 && tm->tm_mon < 12) {
                    char corto[4];
                    corto[0] = g_mesi[tm->tm_mon][0];
                    corto[1] = g_mesi[tm->tm_mon][1];
                    corto[2] = g_mesi[tm->tm_mon][2];
                    corto[3] = '\0';
                    sf_str(buf, max, &n, corto);
                    sf_str(buf, max, &n, " ");
                }
                sf_num(buf, max, &n, tm->tm_mday, 2, ' ');
                sf_str(buf, max, &n, " ");
                sf_num(buf, max, &n, tm->tm_hour, 2, '0');
                sf_str(buf, max, &n, ":");
                sf_num(buf, max, &n, tm->tm_min, 2, '0');
                sf_str(buf, max, &n, ":");
                sf_num(buf, max, &n, tm->tm_sec, 2, '0');
                sf_str(buf, max, &n, " ");
                sf_num(buf, max, &n, tm->tm_year + 1900, 4, '0');
                break;

            /* (0.340) the zone that localtime put in the struct */
            case 'z': {
                long z = tm->tm_gmtoff, a = (z < 0 ? -z : z) / 60;
                sf_str(buf, max, &n, z < 0 ? "-" : "+");
                sf_num(buf, max, &n, (int)(a / 60), 2, '0');
                sf_num(buf, max, &n, (int)(a % 60), 2, '0');
                break;
            }
            case 'Z': sf_str(buf, max, &n, tm->tm_zone ? tm->tm_zone : "UTC"); break;

            case 'n': sf_str(buf, max, &n, "\n"); break;
            case 't': sf_str(buf, max, &n, "\t"); break;
            case '%': sf_str(buf, max, &n, "%");  break;

            /* Sconosciuta: si ricopia com'era. Vedi il commento in testa —
             * un %V che sparisce e' un difetto che si scopre confrontando
             * due uscite; un %V che resta scritto si scopre subito. */
            default:
                if (n + 1 < max) buf[n] = '%';
                n++;
                if (n + 1 < max) buf[n] = *fmt;
                n++;
                break;
        }
    }

    if (n >= max) { buf[max - 1] = '\0'; return 0; }
    buf[n] = '\0';
    return n;
}

/* =============================================================================
 * ! SECONDI E MICROSECONDI DALLA STESSA SORGENTE, e prima no
 *
 * La prima versione prendeva `tv_sec` da time() — cioe' dall'orologio
 * CMOS — e `tv_usec` da uptime_ms() % 1000, cioe' dal contatore dei tick
 * del PIT. Sono due orologi INDIPENDENTI, che non avanzano insieme: la
 * coppia poteva TORNARE INDIETRO ogni volta che i millisecondi si
 * avvolgevano prima che il secondo del CMOS scattasse.
 *
 * Un orologio che torna indietro non da' un errore: da' intervalli
 * NEGATIVI a chi sottrae due istanti. GCC li sottrae, e il rapporto dei
 * tempi di cc1 usciva cosi':
 *
 *     phase setup : 18446744070.44 (100%)
 *
 * che e' 2^64 nanosecondi meno tre secondi, cioe' un -3.3 letto come
 * senza segno.
 *
 * ! ORA IL TEMPO SCORRE TUTTO DA uptime_ms(), ancorato alla lettura
 * iniziale del CMOS: e' tod_adesso(), piu' sopra, che dal 7 ottobre 2026
 * serve anche time() e clock_gettime(). Se qualcuno corregge l'orologio di
 * sistema mentre un programma gira, lo si vede entro un minuto e solo se la
 * correzione e' di due secondi o piu': un orologio che non torna indietro
 * per la deriva di un tick vale piu' di uno che insegue l'ora a scatti.
 * ============================================================================= */

int gettimeofday(struct timeval *tv, void *fuso)
{
    long         sec;
    unsigned int ms;

    /* ! THE ZONE IS FILLED (UTC, both fields 0) AND tv MAY BE NULL: Valkey
     * asks gettimeofday(NULL, &tz) for the zone only; up to now it got -1
     * and an untouched struct, and its log dates read "-73188 Jan 1970". */
    if (tv == NULL && fuso == NULL) return 0;
    if (tod_adesso(&sec, &ms) < 0) return -1;
    /* (0.340) minutes WEST of UTC, as BSD; dsttime 0, the old meaning */
    if (fuso) { ((int *)fuso)[0] = (int)(-fuso_scarto(sec, NULL) / 60); ((int *)fuso)[1] = 0; }
    if (tv == NULL) return 0;

    tv->tv_sec  = sec;
    tv->tv_usec = (long)(ms * 1000u);
    return 0;
}

/* the same as lib/include/libc.h, field by field */
struct timeb {
    time_t         time;
    unsigned short millitm;
    short          timezone;
    short          dstflag;
};

int ftime(struct timeb *tp)
{
    struct timeval tv;
    int            fuso[2];

    if (!tp) { errno = EFAULT; return -1; }
    if (gettimeofday(&tv, fuso) < 0) return -1;
    tp->time     = tv.tv_sec;
    tp->millitm  = (unsigned short)(tv.tv_usec / 1000);
    tp->timezone = (short)fuso[0];
    tp->dstflag  = 0;
    return 0;
}

/* La differenza fra due istanti. Su EX-OS time_t e' un intero di secondi e
 * la sottrazione basterebbe: c'e' perche' lo standard non garantisce che
 * time_t sia aritmetico, e chi scrive difftime scrive codice che vale
 * anche altrove. */
double difftime(time_t fine, time_t inizio)
{
    return (double)fine - (double)inizio;
}

/* ! RITORNA `base` SE HA FUNZIONATO E 0 SE NO — non e' la convenzione
 * 0/-1 di tutto il resto, e' quella che lo standard da' a questa
 * funzione. Confonderle significa leggere "riuscito" quando l'orologio non
 * ha risposto.
 *
 * ! La risoluzione vera resta 10 ms, il tick del PIT: tv_nsec e' sempre
 * un multiplo di 10 000 000. La struttura ha i nanosecondi perche' cosi'
 * e' fatta, non perche' li sappiamo misurare. */
int timespec_get(struct timespec *ts, int base)
{
    long         sec;
    unsigned int ms;

    if (ts == NULL || base != TIME_UTC) return 0;
    if (tod_adesso(&sec, &ms) < 0) return 0;    /* l'orologio non risponde */

    ts->tv_sec  = (time_t)sec;
    ts->tv_nsec = (long)(ms * 1000000u);
    return base;
}

/* clock_gettime - vedi lib/include/libc.h. REALTIME e' timespec_get,
 * MONOTONIC e' SYS_MONOTONO (0.393, voce 182: il tick piu' il TSC, al
 * nanosecondo; con un kernel piu' vecchio uptime_ms(), a scatti di 10 ms). */
/* ! THE CPU CLOCKS ARE PROCESSOR TIME (0.388, D29): until then 2 and 3 read
 * the monotonic clock, and a JVM measuring a thread got the wall time.
 * SYS_TEMPO_CPU 299: the ticks a thread (or its process) ran, 10 ms each.
 * A clock of clock_getcpuclockid or pthread_getcpuclockid is Linux's
 * encoding: (~pid << 3) | 2, and | 4 for one thread. An older kernel: -1
 * ENOSYS, never a lie. */
static int tempo_cpu(int pid, int gruppo, struct timespec *ts)
{
    unsigned int t[2] = { 0, 0 };          /* seconds, nanoseconds */
    long r = _syscall3(299, (uintptr_t)(unsigned int)pid, (uintptr_t)gruppo, (uintptr_t)t);

    if (r < 0) { errno = r == -ESRCH ? EINVAL : (int)-r; return -1; }
    ts->tv_sec  = (time_t)t[0];
    ts->tv_nsec = (long)t[1];
    return 0;
}

int clock_gettime(int orologio, struct timespec *ts)
{
    unsigned int ms;

    if (ts == NULL) { errno = EINVAL; return -1; }
    if (orologio < 0) {
        if ((orologio & 3) == 3) { errno = EINVAL; return -1; }
        return tempo_cpu((int)~(orologio >> 3), !(orologio & 4), ts);
    }
    switch (orologio) {
    case 0: case 5:                                     /* REALTIME */
        if (timespec_get(ts, TIME_UTC) != TIME_UTC) { errno = EINVAL; return -1; }
        return 0;
    case 2: return tempo_cpu(0, 1, ts);                 /* PROCESS_CPUTIME_ID */
    case 3: return tempo_cpu(0, 0, ts);                 /* THREAD_CPUTIME_ID */
    case 1: case 4: case 6: case 7:                     /* il resto: monotono */
        /* (0.393, voce 182) with the TSC's resolution: 10 ms steps made
         * GTK 4's frame clock spin; an older kernel: the ticks */
        {
            static int vecchio;
            unsigned int t[2];

            if (!vecchio) {
                long r = _syscall1(SYS_MONOTONO, (uintptr_t)t);

                if (r == 0) {
                    ts->tv_sec  = (time_t)t[0];
                    ts->tv_nsec = (long)t[1];
                    return 0;
                }
                if (r == -ENOSYS) vecchio = 1;
            }
        }
        ms = uptime_ms();
        ts->tv_sec  = (time_t)(ms / 1000u);
        ts->tv_nsec = (long)((ms % 1000u) * 1000000u);
        return 0;
    default:
        errno = EINVAL;
        return -1;
    }
}

int clock_getres(int orologio, struct timespec *ts)
{
    if (orologio < 0 && (orologio & 3) != 3) {
        struct timespec t;

        if (tempo_cpu((int)~(orologio >> 3), !(orologio & 4), &t) != 0) return -1;
        if (ts) { ts->tv_sec = 0; ts->tv_nsec = 10000000; }
        return 0;
    }
    if (orologio < 0 || orologio > 7) { errno = EINVAL; return -1; }
    if (ts) { ts->tv_sec = 0; ts->tv_nsec = 10000000; }   /* il tick: 10 ms */
    /* the monotonic clocks to the microsecond where SYS_MONOTONO answers */
    if (ts && (orologio == 1 || orologio == 4 || orologio == 6 || orologio == 7)) {
        unsigned int t[2];

        if (_syscall1(SYS_MONOTONO, (uintptr_t)t) == 0) ts->tv_nsec = 1000;
    }
    return 0;
}

/* The clock set from UTC (voce 173): the CMOS keeps local time, to the
 * second - the zone of this instant applied, as date -ntp does. */
static int orologio_metti(long utc)
{
    struct tm m;
    RtcTime   t;
    time_t    x = (time_t)(utc + fuso_scarto(utc, NULL));
    int       r;

    if (gmtime_r(&x, &m) == NULL) { errno = EINVAL; return -1; }
    t.anno = (unsigned int)m.tm_year + 1900u; t.mese = (unsigned int)m.tm_mon + 1u;
    t.giorno = (unsigned int)m.tm_mday;
    t.ora = (unsigned int)m.tm_hour; t.minuto = (unsigned int)m.tm_min;
    t.secondo = (unsigned int)m.tm_sec;
    r = time_set(&t);
    if (r < 0) { errno = -r; return -1; }
    return 0;
}

int settimeofday(const struct timeval *tv, const void *fuso)
{
    (void)fuso;
    if (tv == NULL) return 0;
    if (tv->tv_usec < 0 || tv->tv_usec >= 1000000) { errno = EINVAL; return -1; }
    return orologio_metti((long)tv->tv_sec + (tv->tv_usec >= 500000 ? 1 : 0));
}

int clock_settime(int orologio, const struct timespec *ts)
{
    if (orologio != 0) { errno = EINVAL; return -1; }       /* REALTIME only */
    if (ts == NULL) { errno = EFAULT; return -1; }
    if (ts->tv_nsec < 0 || ts->tv_nsec >= 1000000000L) { errno = EINVAL; return -1; }
    return orologio_metti((long)ts->tv_sec + (ts->tv_nsec >= 500000000L ? 1 : 0));
}

/* ioperm and iopl (voce 173): see <sys/io.h>. iopl 0-2 close every port,
 * 3 opens all of them; past 3 EINVAL, as Linux. */
int ioperm(unsigned long from, unsigned long num, int turn_on)
{
    long r;

    if (from > 0x10000ul || num > 0x10000ul - from) { errno = EINVAL; return -1; }
    r = (long)(int32_t)_syscall3(SYS_IOPERM, (uint32_t)from, (uint32_t)num, turn_on ? 1u : 0u);
    if (r < 0) { errno = (int)-r; return -1; }
    return 0;
}

int iopl(int level)
{
    if (level < 0 || level > 3) { errno = EINVAL; return -1; }
    return ioperm(0, 0x10000ul, level == 3);
}

int console_switch(unsigned int n)
{
    return (int)_syscall1(SYS_CONSOLE_SWITCH, n);
}

int console_write(unsigned int n, const void *buf, unsigned int len)
{
    return (int)_syscall3(SYS_CONSOLE_WRITE, n, (uintptr_t)buf, len);
}

int console_info(ConsoleInfo *ci)
{
    return (int)_syscall1(SYS_CONSOLE_INFO, (uintptr_t)ci);
}

int console_setfg(unsigned int pid)
{
    return (int)_syscall1(SYS_CONSOLE_SETFG, pid);
}

/* ! CHI TIENE LA CONSOLE DELLA GRAFICA. `azione`: 0 chiedi (rende il numero
 * della console, -1 se non c'e' nessuna grafica accesa), 1 prendi (quella del
 * chiamante), 2 lascia.
 *
 * Serve al driver di tastiera, che deve sapere se Alt+F<ultima> porta da
 * qualche parte: una console senza il server sopra e' uno schermo nero da cui
 * non si capisce come tornare indietro. E serve a `exwin`, che aspetta. */
int console_grafica(int azione)
{
    return (int)_syscall1(SYS_CONSOLE_GRAFICA, (unsigned int)azione);
}

/* The text of the graphics console (@EXWIN-LOG): see libc.h. */
int console_testo(char *buf, unsigned int max)
{
    return (int)_syscall2(SYS_CONSOLE_TESTO, (uintptr_t)buf, (uint32_t)max);
}

/* The log ring of the graphics console (@EXWIN-LOG): see libc.h. */
int console_registro(char *buf, unsigned int max)
{
    return (int)_syscall2(SYS_CONSOLE_REGISTRO, (uintptr_t)buf, (uint32_t)max);
}

/* Who Ctrl+C stops on text console n (@TASTI-SISTEMA): see libc.h. */
int console_ctrlc(unsigned int n)
{
    return (int)_syscall1(SYS_CONSOLE_CTRLC, n);
}

/* kbd.drv: a read on text console n would find `quanti` bytes (0.279). */
int console_pronto(unsigned int n, unsigned int quanti)
{
    return (int)_syscall2(SYS_CONSOLE_PRONTO, n, quanti);
}

int ipc_register(const char *name)
{
    return (int)_syscall1(SYS_IPC_REGISTER, (uintptr_t)name);
}

int ipc_lookup(const char *name)
{
    return (int)_syscall1(SYS_IPC_LOOKUP, (uintptr_t)name);
}

/* =============================================================================
 * ipc_attendi — lo stesso servizio, ma dando il tempo di nascere
 *
 * ! ESISTE PER L'AVVIO DA kernel.cfg. Con i servizi lanciati a mano da uno
 * script l'ordine e' quello delle righe, e chi le scrive aspetta: `netdetect
 * -c` non torna finche' la scheda non ha registrato il proprio nome. I moduli
 * di [modules] invece PARTONO TUTTI INSIEME — il kernel li crea uno dopo
 * l'altro e li mette in coda — quindi lo stack IP puo' benissimo cercare la
 * scheda mentre la scheda sta ancora leggendo la PROM.
 *
 * Chi non trova il proprio fornitore ESCE, e un driver uscito all'avvio non lo
 * rilancia nessuno: la rete resterebbe spenta a ogni accensione, e la volta
 * dopo funzionerebbe — perche' i tempi cambiano. E' il difetto peggiore da
 * cercare. Aspettare qualche secondo lo toglie di mezzo per costruzione.
 * ============================================================================= */
int ipc_attendi(const char *name, unsigned int ms)
{
    unsigned int trascorso = 0;
    int          pid;

    for (;;) {
        pid = ipc_lookup(name);
        if (pid > 0) return pid;
        if (trascorso >= ms) return pid;    /* l'ultimo errore, non un -1 finto */
        usleep(100 * 1000);
        trascorso += 100;
    }
}

/* =============================================================================
 * Hardware kernel-mediato — wrapper userspace per driver ring3
 * ============================================================================= */
int irq_bind(unsigned int irq)
{
    return (int)_syscall1(SYS_IRQ_BIND, irq);
}

int ioport_bind(unsigned int base, unsigned int count)
{
    return (int)_syscall2(SYS_IOPORT_BIND, base, count);
}

int ioport_in(unsigned int port)
{
    return (int)_syscall1(SYS_IOPORT_IN, port);
}

int ioport_out(unsigned int port, unsigned int value)
{
    return (int)_syscall2(SYS_IOPORT_OUT, port, value);
}

/* Accessi a 16 e 32 bit. Il perche' servano (bus PCI, porta dati NE2000)
 * e perche' ioport_in32 passi il valore da un puntatore invece che dal
 * ritorno stanno in libc.h. */
int ioport_in16(unsigned int port)
{
    return (int)_syscall1(SYS_IOPORT_IN16, port);
}

int ioport_out16(unsigned int port, unsigned int value)
{
    return (int)_syscall2(SYS_IOPORT_OUT16, port, value);
}

int ioport_in32(unsigned int port, unsigned int *out)
{
    return (int)_syscall2(SYS_IOPORT_IN32, port, (uintptr_t)out);
}

int ioport_out32(unsigned int port, unsigned int value)
{
    return (int)_syscall2(SYS_IOPORT_OUT32, port, value);
}

/* The windows open to in/out in ring 3 (kernel 0.324): see libc.h. */
int ioport_diretto(int acceso)
{
    return (int)_syscall1(SYS_IOPORT_DIRETTO, acceso ? 1 : 0);
}

int irq_done(unsigned int irq)
{
    return (int)_syscall1(SYS_IRQ_DONE, irq);
}

int irq_unbind(unsigned int irq)
{
    return (int)_syscall1(SYS_IRQ_UNBIND, irq);
}

/* Edges with their instant (kernel 0.323, voce 98): see libc.h. */
int irq_fronti_accendi(unsigned int irq, unsigned int quanti)
{
    return _syscall4(SYS_IRQ_FRONTI, 1, irq, quanti, 0);
}
int irq_fronti_spegni(unsigned int irq)
{
    return _syscall4(SYS_IRQ_FRONTI, 0, irq, 0, 0);
}
int irq_fronti_leggi(unsigned int irq, unsigned long long *istanti, unsigned int max)
{
    return _syscall4(SYS_IRQ_FRONTI, 2, irq, (uintptr_t)istanti, max);
}
int irq_fronti_stato(unsigned int irq, IrqFrontiStato *s)
{
    return _syscall4(SYS_IRQ_FRONTI, 3, irq, (uintptr_t)s, 0);
}

int fdprova(FdPasso *passi, unsigned int max)
{
    return (int)_syscall3(SYS_FDPROVA, (uintptr_t)passi, max, 0);
}

int kbprova(FdPasso *passi, unsigned int max)
{
    return (int)_syscall3(SYS_KBPROVA, (uintptr_t)passi, max, 0);
}

int kbstato(FdPasso *passi, unsigned int max)
{
    return (int)_syscall3(SYS_KBPROVA, (uintptr_t)passi, max, 1);
}

int dma_alloc(DmaZona *z)
{
    return (int)_syscall1(SYS_DMA_ALLOC, (uintptr_t)z);
}

int mmio_map(MmioZona *m)
{
    return (int)_syscall1(SYS_MMIO_MAP, (uintptr_t)m);
}

int mmio_map_a(MmioZona *m, unsigned long long fisico)
{
    struct { unsigned long long fisico; unsigned int byte, virt; } z;
    int r;

    m->fisico = (unsigned int)fisico;
    if ((fisico >> 32) == 0) return mmio_map(m);
    z.fisico = fisico; z.byte = m->byte; z.virt = 0;
    r = (int)_syscall1(SYS_MMIO_MAP64, (uintptr_t)&z);
    if (r == 0) m->virt = z.virt;
    return r;
}

/* --- Un disco servito da questo processo: vedi libc.h ----------------------
 *
 * ! STRUTTURE DUPLICATE A MANO da kernel/include/syscall.h e da libc.h, come
 * MmioZona e VideoInfo: questo file non include libc.h. Tre copie identiche,
 * e se una diverge il kernel legge i campi nel posto sbagliato — qui vorrebbe
 * dire leggere un settore al posto di un altro. Per questo stanno in
 * tools/abi-bersaglio.c. */
typedef struct {
    char         nome[12];
    unsigned int settori_lo, settori_hi;
    unsigned int byte_settore;
    unsigned int sola_lettura;
} BlkOfferta;

typedef struct {
    unsigned int op;
    unsigned int lba_lo;
    unsigned int lba_hi;
    unsigned int settori;
    unsigned int quale;
    void        *dati;
    unsigned int dati_max;
} BlkRichiesta;

int blk_offri(BlkOfferta *o)
{
    return (int)_syscall1(SYS_BLK_OFFRI, (uintptr_t)o);
}

int blk_attendi(BlkRichiesta *r, unsigned int ms)
{
    return (int)_syscall2(SYS_BLK_ATTENDI, (uintptr_t)r, ms);
}

int blk_risposta(BlkRichiesta *r, int esito)
{
    return (int)_syscall2(SYS_BLK_RISPOSTA, (uintptr_t)r,
                          (unsigned int)esito);
}

int blk_scansiona(const char *nome)
{
    return (int)_syscall1(SYS_BLK_SCANSIONA, (uintptr_t)nome);
}

int blk_espelli(const char *nome)
{
    return (int)_syscall1(SYS_BLK_ESPELLI, (uintptr_t)nome);
}

/* ! STRUTTURA DUPLICATA A MANO da kernel/include/syscall.h e da libc.h, come
 * MmioZona e DmaZona: questo file non include libc.h. Tre copie, tutte
 * identiche — e se una diverge, il kernel scrive i campi nel posto
 * sbagliato. Per questo VideoInfo sta in tools/abi-bersaglio.c. */
typedef struct {
    unsigned int fisico;
    unsigned int passo;
    unsigned int larghezza;
    unsigned int altezza;
    unsigned int bit;
} VideoInfo;

int video_info(VideoInfo *v)
{
    return (int)_syscall1(SYS_VIDEO_INFO, (uintptr_t)v);
}

/* The modes the card offers (SYS_VIDEO_MODI, kernel 0.261). */
typedef struct {
    uint16_t larghezza, altezza;
    uint8_t  bit, riserva;
    uint16_t vbe;
} VideoModo;

int video_modi(VideoModo *v, int max)
{
    int32_t r = _syscall2(SYS_VIDEO_MODI, (uintptr_t)v,
                          (uint32_t)(max < 0 ? 0 : max));
    if (r < 0) { errno = -r; return -1; }
    return (int)r;
}

/* Which card and which screen (SYS_VIDEO_SCHEDA, kernel 0.267). The same
 * layout as kernel/include/syscall.h and lib/include/libc.h. */
typedef struct {
    uint32_t magic;
    uint8_t  edid_ok, riserva;
    uint16_t vbe_versione, memoria_64k;
    uint8_t  riserva2[6];
    char     fornitore[48], prodotto[48], revisione[16], oem[48];
    uint8_t  edid[128];
} VideoScheda;

typedef struct {
    unsigned int   larghezza, altezza;
    unsigned int   cm_largo, cm_alto;
    char           fabbricante[4];
    unsigned short modello;
    char           nome[14];
} VideoSchermo;

/* The framebuffer moved (SYS_VIDEO_CAMBIA, kernel 0.272). Same layout as
 * kernel/include/syscall.h and lib/include/libc.h. */
typedef struct {
    uint32_t fisico, larghezza, altezza, passo, bit;
} VideoCambio;

int video_cambia(const VideoCambio *v)
{
    int32_t r = _syscall1(SYS_VIDEO_CAMBIA, (uintptr_t)v);
    if (r < 0) { errno = -r; return -1; }
    return 0;
}

/* The boot mode (SYS_VIDEO_AVVIO, kernel 0.393); an older kernel: ENOSYS */
int video_avvio(VideoInfo *v)
{
    int32_t r = _syscall1(SYS_VIDEO_AVVIO, (uintptr_t)v);
    if (r < 0) { errno = -r; return -1; }
    return 0;
}

/* The first 0x600 bytes of memory as Stage 2 left them (SYS_BIOS_BASSA,
 * kernel 0.393): root .drv only */
int bios_bassa(void *buf)
{
    int32_t r = _syscall1(SYS_BIOS_BASSA, (uintptr_t)buf);
    if (r < 0) { errno = -r; return -1; }
    return 0;
}

int video_scheda(VideoScheda *s)
{
    int32_t r = _syscall1(SYS_VIDEO_SCHEDA, (uintptr_t)s);
    if (r < 0) { errno = -r; return -1; }
    return (int)r;
}

/* ! THE NATIVE MODE IS THE FIRST DETAILED TIMING, and the EDID standard
 * says so (1.3: "preferred timing mode"): a panel puts its own resolution
 * there. The block's checksum is checked first - a DDC read that went wrong
 * gives bytes that look like an EDID header and nothing more. */
int video_schermo(const VideoScheda *s, VideoSchermo *m)
{
    const uint8_t *e;
    unsigned int   k, somma = 0;

    if (!s || !m) return 0;
    for (k = 0; k < sizeof(*m); k++) ((char *)m)[k] = 0;
    if (!s->edid_ok) return 0;
    e = s->edid;
    for (k = 0; k < 128; k++) somma += e[k];
    if ((somma & 0xFF) != 0) return 0;

    m->fabbricante[0] = (char)('A' - 1 + ((e[8] >> 2) & 0x1F));
    m->fabbricante[1] = (char)('A' - 1 + (((e[8] & 3) << 3) | (e[9] >> 5)));
    m->fabbricante[2] = (char)('A' - 1 + (e[9] & 0x1F));
    m->modello  = (unsigned short)(e[10] | (e[11] << 8));
    m->cm_largo = e[21];
    m->cm_alto  = e[22];

    for (k = 0; k < 4; k++) {
        const uint8_t *d = e + 54 + 18 * k;

        if (d[0] | d[1]) {                      /* a detailed timing */
            if (m->larghezza == 0) {
                m->larghezza = d[2] | ((unsigned int)(d[4] & 0xF0) << 4);
                m->altezza   = d[5] | ((unsigned int)(d[7] & 0xF0) << 4);
            }
        } else if (d[3] == 0xFC && m->nome[0] == 0) {   /* the monitor's name */
            unsigned int j;

            for (j = 0; j < 13 && d[5 + j] != 0x0A && d[5 + j] != 0; j++)
                m->nome[j] = (d[5 + j] >= 0x20 && d[5 + j] < 0x7F) ? (char)d[5 + j] : '?';
            while (j > 0 && m->nome[j - 1] == ' ') m->nome[--j] = 0;
        }
    }
    return 1;
}

/* Kernel modules (SYS_MODULO, kernel 0.263): op 0 lists into a (b bytes),
 * op 1 loads the file a (b = 1: without the version and SHA-256 checks). */
int modulo_kernel(int op, uintptr_t a, uintptr_t b)
{
    int32_t r = _syscall3(SYS_MODULO, (uint32_t)op, a, b);
    if (r < 0) { errno = -r; return -1; }
    return (int)r;
}

/* Una riga sul log del kernel, cioe' sulla seriale. Vedi libc.h per il
 * perche' non e' un doppione di printf. */
/* Spegne, riavvia o ferma. Rende solo se il kernel ha rifiutato. */
int reboot(int cosa)
{
    return (int)_syscall1(SYS_REBOOT, (unsigned int)cosa);
}

int log_seriale(const char *s)
{
    unsigned int n = 0;

    if (s == 0) return 0;
    while (s[n] && n < 200u) n++;
    return (int)_syscall2(SYS_LOG, (uintptr_t)s, n);
}

/* ! -1 E errno, non -errno (29 settembre 2026): come stat, era rimasta alla
 * convenzione vecchia. */
/* (0.373) m: the signal mask of this wait (ppoll), NULL = poll. SYS_PPOLL
 * sets it and puts it back in the kernel, atomically with the wait.
 * ! A KERNEL BEFORE 0.373 (ENOSYS): sigprocmask around poll - a signal
 * between the two is handled before the wait, the race ppoll is for; only
 * until the reboot after netupdate. */
#define SYS_PPOLL 286
static int poll_kernel_m(struct pollfd *fds, unsigned int nfds, int timeout,
                         const sigset_t *m)
{
    int32_t  r;
    uint32_t k;

    if (m == NULL)
        return (int)err_posix(punto_eintr(_syscall3(pn(SYS_POLL), (uintptr_t)fds, nfds,
                                                    (unsigned int)timeout)));
    k = (uint32_t)*m;
    r = punto_eintr(_syscall4(pn(SYS_PPOLL), (uintptr_t)fds, nfds, (unsigned int)timeout,
                              (uintptr_t)&k));
    if (r == -ENOSYS) {
        sigset_t prima;

        if (sigprocmask(2 /* SIG_SETMASK */, m, &prima) < 0) return -1;
        r = punto_eintr(_syscall3(pn(SYS_POLL), (uintptr_t)fds, nfds, (unsigned int)timeout));
        sigprocmask(2, &prima, NULL);
    }
    return (int)err_posix(r);
}

#ifndef EXOS_LIBC_SO
static int poll_misto(struct pollfd *fds, unsigned int nfds, int timeout, const sigset_t *m);
#endif

/* Con un socket fra i descrittori il giro lo fa poll_misto (sezione dei
 * socket); senza, e' la syscall di sempre. */
static int poll_corpo(struct pollfd *fds, unsigned int nfds, int timeout, const sigset_t *m)
{
    unsigned int i;

    for (i = 0; fds && i < nfds; i++)
        if (E_PRESA(fds[i].fd)) return poll_misto(fds, nfds, timeout, m);
    return poll_kernel_m(fds, nfds, timeout, m);
}

int poll(struct pollfd *fds, unsigned int nfds, int timeout)
{
    void *pf = punto_entra();           /* a cancellation point (0.349) */

    return (int)punto_fine(pf, (long)poll_corpo(fds, nfds, timeout, NULL));
}

/* ppoll (0.373, Qt): poll with a timespec (rounded up to the millisecond:
 * the kernel counts 10 ms ticks) and the signal mask of the wait. */
int ppoll(struct pollfd *fds, unsigned int nfds, const struct timespec *t,
          const sigset_t *m)
{
    void *pf;
    int   ms = -1;

    if (t) {
        long long v;

        if (t->tv_sec < 0 || t->tv_nsec < 0 || t->tv_nsec > 999999999l) { errno = EINVAL; return -1; }
        v = (long long)t->tv_sec * 1000ll + (t->tv_nsec + 999999l) / 1000000l;
        ms = v > 0x7FFFFFFFll ? 0x7FFFFFFF : (int)v;
    }
    pf = punto_entra();
    return (int)punto_fine(pf, (long)poll_corpo(fds, nfds, ms, m));
}

/* =============================================================================
 * select() — la forma vecchia, costruita SOPRA poll()
 *
 * ! NON E' UNA SECONDA IMPLEMENTAZIONE, ed e' il punto. Un'attesa su piu'
 * sorgenti scritta due volte vuol dire due volte la race del risveglio
 * perduto, e la seconda si scopre mesi dopo. Nel kernel c'e' solo poll();
 * questa traduce le maschere di bit e richiama quella.
 *
 * ! THE MASKS REACH FD_SETSIZE (2048), or more with a bigger array (see
 * below): files and sockets (poll_misto sorts them out). The IPC mailbox (FD_IPC) cannot be named here: whoever must wait
 * for messages too uses poll(), which is also why this is the old form.
 * Only the words below nfds are read and written: see fd_set.
 *
 * `nfds` e' il piu' alto descrittore piu' uno, come su POSIX. Le maschere
 * vengono RISCRITTE con cio' che e' pronto, e questo e' il difetto storico di
 * select(): dopo la chiamata non si sa piu' cosa si era chiesto.
 * ============================================================================= */
/* the program's RLIMIT_NOFILE; an older kernel: 4096, every number there was */
static unsigned int fd_limite_attuale(void)
{
    unsigned int l[2];

    if (_syscall2(SYS_FD_LIMITE, 0, (uintptr_t)l) == 0) return l[0];
    return 4096u;
}

int select(int nfds, fd_set *leggere, fd_set *scrivere, fd_set *eccezioni,
           struct timeval *scadenza)
{
    struct pollfd v_s[64], *v = v_s;
    unsigned int  n = 0, parole, quanti = 0;
    int           i, rc, ms;
    int           mappa_s[64], *mappa = mappa_s;

    /* ! nfds BEYOND FD_SETSIZE IS ALLOWED (28 October 2026), as on Linux:
     * a program with more descriptors allocates a bigger array of words and
     * passes it as fd_set; only the program's limit holds */
    if (nfds < 0 || (unsigned int)nfds > fd_limite_attuale()) { errno = EINVAL; return -1; }
    parole = ((unsigned int)nfds + 31u) / 32u;

    /* ! ALL THE MASK, not 64 (0.281): beyond 64 the list is allocated */
    for (i = 0; i < nfds; i++)
        if ((leggere && FD_ISSET(i, leggere)) || (scrivere && FD_ISSET(i, scrivere))) quanti++;
    if (quanti > 64) {
        v = (struct pollfd *)malloc(quanti * (sizeof(struct pollfd) + sizeof(int)));
        if (v == NULL) { errno = ENOMEM; return -1; }
        mappa = (int *)(v + quanti);
    }

    for (i = 0; i < nfds; i++) {
        short ev = 0;
        if (leggere  && FD_ISSET(i, leggere))  ev |= POLL_IN;
        if (scrivere && FD_ISSET(i, scrivere)) ev |= POLL_OUT;
        if (ev == 0) continue;

        v[n].fd      = i;
        v[n].events  = ev;
        v[n].revents = 0;
        mappa[n]     = i;
        n++;
    }

    /* NULL vuol dire «senza scadenza»; una timeval tutta a zero vuol dire
     * «guarda e torna subito», e sono due cose diverse. */
    if (scadenza == 0) ms = -1;
    else {
        long v_ms = scadenza->tv_sec * 1000L + scadenza->tv_usec / 1000L;
        if (v_ms < 0) v_ms = 0;
        ms = (int)v_ms;
        /* Sotto il millisecondo ma non zero: si aspetta un tick invece di
         * trasformare un'attesa brevissima in nessuna attesa. */
        if (ms == 0 && (scadenza->tv_sec != 0 || scadenza->tv_usec != 0)) ms = 1;
    }

    rc = poll(v, n, ms);
    if (rc < 0) { if (v != v_s) free(v); return -1; }   /* errno l'ha gia' messo poll */

    for (i = 0; i < (int)parole; i++) {
        if (leggere)   leggere->bit[i] = 0u;
        if (scrivere)  scrivere->bit[i] = 0u;
        if (eccezioni) eccezioni->bit[i] = 0u;
    }

    {
        int pronti = 0;
        for (i = 0; i < (int)n; i++) {
            if (leggere  && (v[i].revents & POLL_IN))  { FD_SET(mappa[i], leggere);  pronti++; }
            if (scrivere && (v[i].revents & POLL_OUT)) { FD_SET(mappa[i], scrivere); pronti++; }
        }
        if (v != v_s) free(v);
        return pronti;
    }
}

int modo_testo(void)
{
    return (int)_syscall3(SYS_MODO_TESTO, 0, 0, 0);
}

int shm_apri(ShmZona *z)
{
    return (int)_syscall1(SYS_SHM_APRI, (uintptr_t)z);
}

int shm_chiudi(void *p)
{
    return (int)_syscall1(SYS_SHM_CHIUDI, (uintptr_t)p);
}

#ifndef EXOS_LIBC_SO
/* =============================================================================
 * shm_open, ftruncate, mmap: POSIX shared memory on EX-OS zones
 * (@SHM-OPEN, 29 September 2026, for Exilla)
 *
 * POSIX says: open a name, give it a size with ftruncate, mmap the
 * descriptor. The EX-OS zone (shm_apri) is born with its size and already
 * mapped, so the pieces are rearranged:
 *   - shm_open attaches to the zone if it exists; otherwise it only
 *     remembers the name, and the zone is CREATED by ftruncate, which is the
 *     first moment the size is known;
 *   - mmap on the descriptor returns the zone's address (plus the offset);
 *   - the zone is closed when the descriptor is closed AND every mapping is
 *     gone, in either order, as POSIX wants (a mapping outlives its fd).
 *
 * ! WHAT DOES NOT HOLD, said here and not discovered:
 *   - O_EXCL (0x80 since 0.330) with O_CREAT on an existing name: EEXIST;
 *     the check and the kernel's attach are two steps, not one;
 *   - a zone cannot grow: ftruncate beyond its size is EINVAL;
 *   - MAP_PRIVATE on a zone is still shared, and PROT_* is not applied;
 *   - shm_unlink only answers 0: the zone goes away when its last user
 *     closes it, and until then the name is taken;
 *   - a name opened again by the same process, or dup()ed, is a new
 *     descriptor on the SAME zone (see ShmZonaP below).
 *   - shm_open(SHM_ANON, ...) is a zone private to the process: anonymous
 *     memory, no kernel zone (<sys/mman.h>).
 *
 * NAMES: the kernel takes 15 characters and Mozilla's are longer
 * ("/org.mozilla.ipc.1234.5"), so the name becomes "P" + the name without
 * the slash when it fits, else "P#" + an FNV-1a hash in hex. The "P" keeps
 * them away from the system's own zones (windows, clipboard).
 * ============================================================================= */
/* ! LA ZONA E IL DESCRITTORE SONO DUE COSE (2 ottobre 2026, tappa 6 di
 * Exilla). Prima ogni descrittore ERA una zona, e un processo poteva aprire
 * un nome una volta sola. Gecko apre lo stesso nome due volte (il secondo in
 * sola lettura: e' il descrittore "congelato" che poi passa agli altri), lo
 * duplica con dup() per darlo a chi lo mappa, e solo dopo chiude: cadeva in
 * WritableSharedMap con un MOZ_RELEASE_ASSERT. Adesso un nome gia' aperto
 * da questo processo da' un descrittore NUOVO sulla stessa zona, dup() fa
 * lo stesso, e la zona va via quando non la tiene piu' nessun descrittore e
 * nessuna mappatura. La sola lettura non si applica (vedi sopra: PROT_*). */
typedef struct {
    int          usato;
    int          privata;       /* da SHM_ANON: memoria anonima, niente kernel */
    int          descrittori;   /* descrittori aperti su questa zona */
    int          mappe;         /* mmap calls not yet undone */
    char         nome[16];      /* the kernel's name */
    unsigned int byte;          /* 0 until the zone exists */
    unsigned int virt;
    int          indice;        /* its place in g_shmzona */
    unsigned int modo;          /* shm_open's mode, for the kernel (0.367) */
} ShmZonaP;

/* The zones this process holds (descriptors and mappings of one zone count
 * together). ! The DESCRIPTORS are not limited here any more (0.281: their
 * numbers come from the kernel, see fdl_prendi); this is how many different
 * zones one process may hold at once. */
/* No ceiling any more (voce 35, it was 1024 zones): pointers to zones that
 * double; a zone keeps its address, so a ShmZonaP * stays good. */
static ShmZonaP **g_shmzona;
static int        g_shm_n;

/* ! THE TABLE HAS A LOCK (23 November 2026). Firefox closed on unsplash.com
 * with "IPDL protocol error: Shared memory PlatformHandle is not safe to
 * map": fstat said fewer bytes than the zone had. Nothing here was locked,
 * and Firefox opens zones from many threads: two threads growing the table
 * together each built a new one, the second overwrote the first, and a
 * descriptor handed out by the first pointed at a zone of somebody else
 * (tools/prove/shmfili.c: "fstat dice 53248, chiesti 57344" on the .253).
 * The counters descrittori and mappe were lost the same way. Every function
 * of these descriptors runs under g_shm_m; the table grows OUTSIDE it,
 * because malloc and free may call munmap, which takes it too. */
static volatile int g_shm_m;

/* a free zone's index, already taken (usato = 1), the table grown if needed;
 * -1 = no memory. Called WITHOUT the lock, returns without it. */
static int shm_posto(void)
{
    ShmZonaP **t, **vecchia;
    int        i, n, n0;

    for (;;) {
        mutex_prendi(&g_shm_m);
        for (i = 0; i < g_shm_n; i++)
            if (!g_shmzona[i]->usato) {
                g_shmzona[i]->usato = 1;
                mutex_lascia(&g_shm_m);
                return i;
            }
        n0 = g_shm_n;
        mutex_lascia(&g_shm_m);

        n = n0 ? n0 * 2 : 64;
        t = (ShmZonaP **)malloc((size_t)n * sizeof(*t));
        if (t == NULL) return -1;
        for (i = n0; i < n; i++) {
            t[i] = (ShmZonaP *)calloc(1, sizeof(ShmZonaP));
            if (t[i] == NULL) { while (--i >= n0) free(t[i]); free(t); return -1; }
            t[i]->indice = i;
        }

        mutex_prendi(&g_shm_m);
        if (g_shm_n != n0) {            /* another thread grew it first */
            mutex_lascia(&g_shm_m);
            for (i = n0; i < n; i++) free(t[i]);
            free(t);
            continue;
        }
        for (i = 0; i < n0; i++) t[i] = g_shmzona[i];
        vecchia   = g_shmzona;
        g_shmzona = t;
        g_shm_n   = n;
        g_shmzona[n0]->usato = 1;
        mutex_lascia(&g_shm_m);
        free(vecchia);
        return n0;
    }
}
#ifndef SHM_ANON
#define SHM_ANON  ((char *)1)       /* come in <sys/mman.h> */
#endif

static void shmfd_nome(const char *posix, char *k)
{
    unsigned int h = 2166136261u, n;
    const char  *c;

    while (*posix == '/') posix++;
    n = (unsigned int)strlen(posix);
    if (n > 0 && n <= 14) {
        k[0] = 'P';
        memcpy(k + 1, posix, n + 1);
        return;
    }
    for (c = posix; *c; c++) h = (h ^ (unsigned char)*c) * 16777619u;
    snprintf(k, 16, "P#%08x", h);
}

/* La zona di un descrittore, o NULL se non e' aperto. */
static ShmZonaP *shmfd_zona(int fd)
{
    int z;

    z = SHMFD_ZONA(fd);
    return z ? g_shmzona[z - 1] : NULL;
}

/* The zone goes when nobody holds it any more: no descriptor and no
 * mapping left. */
static void shmfd_forse_libera(ShmZonaP *z)
{
    if (z->descrittori || z->mappe) return;
    if (z->virt && z->privata) {
        int32_t r = _syscall2(SYS_MUNMAP, z->virt, (z->byte + 4095u) & ~4095u);
        mm_dice("munmap-shm", z->virt, (z->byte + 4095u) & ~4095u, 0, r);
    }
    else if (z->virt)
        shm_chiudi((void *)(uintptr_t)z->virt);
    { int ix = z->indice; memset(z, 0, sizeof(*z)); z->indice = ix; }
}

/* ! THE END OF THE TABLE IS SAID, once, on stderr: the program only sees
 * EMFILE, and Firefox turned it into "failed to allocate chunk" and a crash
 * that pointed anywhere but here. */
static void shmfd_finite(void)
{
    static int detto;
    static const char m[] = "libc: shm_open: le zone di memoria condivisa "
                            "di questo processo sono finite (memoria esaurita)\n";

    if (!detto) { detto = 1; write(2, m, sizeof(m) - 1); }
}

/* Un descrittore nuovo sulla zona `zi`. */
static int shmfd_nuovo(int zi)
{
    int fd = fdl_prendi(FDL_SHM, (void *)(uintptr_t)(zi + 1));

    if (fd < 0) { errno = -fd; return -1; }
    g_shmzona[zi]->descrittori++;
    return fd;
}

static int  shmfd_chiudi(int fd);
static int  shmfd_fstat(int fd, struct stat *st);
static long shmfd_mmap(size_t lung, int fd, long off);
static int  shmfd_munmap(void *addr);
static int  shmfd_dup(int fd);
static int  shmfd_dup2(int vecchio, int nuovo);

int shm_open(const char *nome, int flag, mode_t modo)
{
    ShmZona  q;
    ShmZonaP *z;
    int      i, r, fd;
    char     k[16];

    if (!nome) { errno = EINVAL; return -1; }
    if (nome != SHM_ANON && !nome[0]) { errno = EINVAL; return -1; }

    g_shm_chiudi = shmfd_chiudi;
    g_shm_fstat  = shmfd_fstat;
    g_shm_mmap   = shmfd_mmap;
    g_shm_munmap = shmfd_munmap;
    g_shm_dup    = shmfd_dup;
    g_shm_dup2   = shmfd_dup2;

    /* ! SHM_ANON IS THE KERNEL'S (0.358, voce 115): an FD_SHM, memory that
     * is a descriptor - ftruncate, fstat, mmap, dup, close, fork, spawn and
     * SCM_RIGHTS are all the kernel's, so a child of Firefox can map what
     * the parent made. Below, the zone of the process alone, only for a
     * kernel before 0.358 (ENOSYS). */
    if (nome == SHM_ANON) {
        int32_t k = _syscall1(SYS_SHMFD_CREA, (uint32_t)flag & 0x80000u /* O_CLOEXEC */);

        if (k != -ENOSYS) return (int)err_posix(k);
    }
    if (nome == SHM_ANON) {
        if ((i = shm_posto()) < 0) { shmfd_finite(); errno = ENOMEM; return -1; }
        mutex_prendi(&g_shm_m);
        memset(g_shmzona[i], 0, sizeof(ShmZonaP)); g_shmzona[i]->indice = i;
        g_shmzona[i]->usato   = 1;
        g_shmzona[i]->privata = 1;
        fd = shmfd_nuovo(i);
        if (fd < 0) { memset(g_shmzona[i], 0, sizeof(ShmZonaP)); g_shmzona[i]->indice = i; }
        mutex_lascia(&g_shm_m);
        return fd;
    }
    shmfd_nome(nome, k);

    /* Gia' aperta da questo processo: un altro descrittore sulla stessa
     * (O_CREAT | O_EXCL: c'e' gia', EEXIST). */
    mutex_prendi(&g_shm_m);
    for (i = 0; i < g_shm_n; i++)
        if (g_shmzona[i]->usato && strcmp(g_shmzona[i]->nome, k) == 0) {
            if ((flag & (O_CREAT | 0x80)) == (O_CREAT | 0x80)) {
                mutex_lascia(&g_shm_m);
                errno = EEXIST;
                return -1;
            }
            fd = shmfd_nuovo(i);
            mutex_lascia(&g_shm_m);
            return fd;
        }
    mutex_lascia(&g_shm_m);

    if ((i = shm_posto()) < 0) { shmfd_finite(); errno = ENOMEM; return -1; }
    mutex_prendi(&g_shm_m);
    z = g_shmzona[i];

    memset(&q, 0, sizeof(q));
    strcpy(q.nome, k);
    r = shm_apri(&q);                 /* attach, if it is there */
    if (r < 0 && (r != -ENOENT || !(flag & O_CREAT))) {
        z->usato = 0;
        mutex_lascia(&g_shm_m);
        errno = -r;
        return -1;
    }
    if (r >= 0 && (flag & (O_CREAT | 0x80)) == (O_CREAT | 0x80)) {
        if (q.virt) shm_chiudi((void *)(uintptr_t)q.virt);   /* there already: not ours */
        z->usato = 0;
        mutex_lascia(&g_shm_m);
        errno = EEXIST;
        return -1;
    }

    memset(z, 0, sizeof(*z));
    z->indice = i;
    z->usato = 1;
    z->modo  = (unsigned int)modo & 0777u;
    strcpy(z->nome, k);
    if (r == 0) { z->byte = q.byte; z->virt = q.virt; }
    fd = shmfd_nuovo(i);
    if (fd < 0) shmfd_forse_libera(z);
    mutex_lascia(&g_shm_m);
    return fd;
}

int shm_unlink(const char *nome)
{
    (void)nome;
    return 0;
}


static int ftruncate_zona(int fd, off_t lung);

/* memfd_create (Linux): the same memory as shm_open(SHM_ANON), the name is
 * only a label there and nobody reads it here. MFD_CLOEXEC = 1; sealing
 * (MFD_ALLOW_SEALING) is not there: EINVAL, so a program that wants it
 * knows. Needs kernel 0.358. */
int memfd_create(const char *nome, unsigned int flag)
{
    (void)nome;
    if (flag & ~3u) { errno = EINVAL; return -1; }
    /* MFD_ALLOW_SEALING: bit 0 of the call (SHMFD_SIGILLABILE, kernel 0.396);
     * an older kernel ignores it and the seals answer EINVAL there */
    return (int)err_posix(_syscall1(SYS_SHMFD_CREA, ((flag & 1u) ? 0x80000u /* O_CLOEXEC */ : 0u) |
                                                    ((flag & 2u) ? 1u : 0u)));
}

int ftruncate(int fd, off_t lung)
{
    int r;

    if (E_SHMFD(fd) && g_shm_fstat) {   /* a zone: under the table's lock */
        mutex_prendi(&g_shm_m);
        r = ftruncate_zona(fd, lung);
        mutex_lascia(&g_shm_m);
        return r;
    }
    return ftruncate_zona(fd, lung);
}

static int ftruncate_zona(int fd, off_t lung)
{
    ShmZonaP *z = shmfd_zona(fd);
    ShmZona   q;
    int       r;

    if (z == NULL) {
        /* Un file: il kernel lo sa fare dal 0.233 (SYS_FTRUNCATE). */
        if (E_SHMFD(fd)) { errno = EBADF; return -1; }
        if (lung < 0)    { errno = EINVAL; return -1; }
        if (FUORI_32(lung)) { errno = EFBIG; return -1; }
        return (int)err_posix(_syscall2(SYS_FTRUNCATE, (uint32_t)fd, (uint32_t)lung));
    }
    if (lung < 0) { errno = EINVAL; return -1; }
    if (z->virt) {
        if ((unsigned long)lung > z->byte) { errno = EINVAL; return -1; }
        return 0;
    }
    if (lung == 0) return 0;

    if (z->privata) {
        void *m = mmap(NULL, (size_t)lung, PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (m == MAP_FAILED) return -1;
        z->byte = (unsigned int)lung;
        z->virt = (unsigned int)(uintptr_t)m;
        return 0;
    }

    memset(&q, 0, sizeof(q));
    strcpy(q.nome, z->nome);
    q.byte = (unsigned int)lung;
    /* (kernel 0.367) the mode shm_open was given: the zone has an owner now */
    q.flag = SHM_CREA | ((z->modo & 0777u) << 16);
    r = shm_apri(&q);
    if (r < 0) { errno = -r; return -1; }
    z->byte = q.byte;
    z->virt = q.virt;
    return 0;
}

static int shmfd_chiudi(int fd)
{
    ShmZonaP *z;

    mutex_prendi(&g_shm_m);
    z = shmfd_zona(fd);
    if (z == NULL) { mutex_lascia(&g_shm_m); errno = EBADF; return -1; }
    fdl_lascia(fd);
    z->descrittori--;
    shmfd_forse_libera(z);
    mutex_lascia(&g_shm_m);
    return 0;
}

static int shmfd_dup(int fd)
{
    ShmZonaP *z;
    int       r;

    mutex_prendi(&g_shm_m);
    z = shmfd_zona(fd);
    if (z == NULL) { mutex_lascia(&g_shm_m); errno = EBADF; return -1; }
    r = shmfd_nuovo(z->indice);
    mutex_lascia(&g_shm_m);
    return r;
}

/* dup2 of a zone onto number `nuovo`, already emptied by fdl_dup2 */
static int shmfd_dup2(int vecchio, int nuovo)
{
    ShmZonaP *z;
    long      r = 0;

    mutex_prendi(&g_shm_m);
    z = shmfd_zona(vecchio);
    if (z == NULL) { mutex_lascia(&g_shm_m); errno = EBADF; return -1; }
    if (!g_fdl_vecchio) r = (long)_syscall2(SYS_DUP2, (uint32_t)vecchio, (uint32_t)nuovo);
    if (r >= 0) {
        mutex_prendi(&g_fdl_m);
        r = fdl_metti(nuovo, FDL_SHM, (void *)(uintptr_t)(z->indice + 1));
        mutex_lascia(&g_fdl_m);
        if (r < 0 && !g_fdl_vecchio) _syscall1(SYS_CLOSE, (uint32_t)nuovo);
    }
    if (r >= 0) z->descrittori++;
    mutex_lascia(&g_shm_m);
    if (r < 0) { errno = (int)-r; return -1; }
    return nuovo;
}

static int shmfd_fstat(int fd, struct stat *st)
{
    ShmZonaP *z;

    mutex_prendi(&g_shm_m);
    z = shmfd_zona(fd);
    if (z == NULL) { mutex_lascia(&g_shm_m); errno = EBADF; return -1; }
    memset(st, 0, sizeof(*st));
    st->st_mode    = S_IFREG | 0600u;
    st->st_nlink   = 1;
    st->st_size    = z->byte;
    st->st_blksize = 4096;
    mutex_lascia(&g_shm_m);
    return 0;
}

static long shmfd_mmap(size_t lung, int fd, long off)
{
    ShmZonaP *z;
    long      v;

    mutex_prendi(&g_shm_m);
    z = shmfd_zona(fd);
    if (z == NULL) { mutex_lascia(&g_shm_m); errno = EBADF; return -1; }
    if (!z->virt) { mutex_lascia(&g_shm_m); errno = ENXIO; return -1; }  /* no ftruncate yet */
    if (off < 0 || (off & 4095) ||
        (unsigned long)off + lung > ((z->byte + 4095u) & ~4095u)) {
        mutex_lascia(&g_shm_m);
        errno = ENXIO;
        return -1;
    }
    z->mappe++;
    v = (long)(z->virt + (unsigned int)off);
    mutex_lascia(&g_shm_m);
    return v;
}

/* 1: not a zone, go on with SYS_MUNMAP. 0: done. */
static int shmfd_munmap(void *addr)
{
    unsigned int a = (unsigned int)(uintptr_t)addr;
    int i;

    mutex_prendi(&g_shm_m);
    for (i = 0; i < g_shm_n; i++) {
        ShmZonaP *z = g_shmzona[i];

        if (!z->usato || !z->virt || !z->mappe) continue;
        if (a < z->virt || a >= z->virt + z->byte) continue;
        z->mappe--;
        shmfd_forse_libera(z);
        mutex_lascia(&g_shm_m);
        return 0;
    }
    mutex_lascia(&g_shm_m);
    return 1;
}

/* =============================================================================
 * dlopen, dlsym, dlclose, dlerror (@DLOPEN, 29 Sept 2026)
 *
 * Ordinary ELF shared objects, loaded by lib/libc_dl.c (since 14 October
 * 2026) from the kernel's cache of shared objects (0.351).
 *
 * ! THE EX-OS LIBRARIES ARE ELF SHARED OBJECTS TOO SINCE 19 NOVEMBER 2026
 * (voce 105): exwin.so, eximg.so and the others were ET_EXEC linked at
 * their own address, with a table of names (ExLibTesta) that SYS_LIB_APRI
 * mapped, and dlopen had a second way for them. That way is gone, and the
 * exlib_* calls below are three lines over dlopen.
 * ============================================================================= */
/* ! dlerror IS PER THREAD (POSIX; voce 180 L 1.8): one message for the
 * whole program let a thread's successful dlopen wipe another thread's
 * error before it asked, or hand it somebody else's. Message and text live
 * in the thread's TCB; an older kernel: one for all, as before. */
#define DL_TESTO 160
static const char *g_dl_errore_comune;
static char        g_dl_testo_comune[DL_TESTO];

static const char **dl_errore_dove(void)
{
    TcbExos *t = tcb_mio();

    return t ? &t->dlerr : &g_dl_errore_comune;
}
#define g_dl_errore (*dl_errore_dove())

static char *dl_testo(void)
{
    TcbExos *t = tcb_mio();

    if (t && !t->dltesto) t->dltesto = (char *)malloc(DL_TESTO);
    return t && t->dltesto ? t->dltesto : g_dl_testo_comune;
}

static void dl_sbaglio(const char *cosa, const char *chi)
{
    char *s = dl_testo();

    snprintf(s, DL_TESTO, "%s: %s", chi ? chi : "?", cosa);
    g_dl_errore = s;
}

#include "libc_dl.c"         /* ordinary ELF shared objects (14 October 2026) */

/* ! THE HANDLE OF THE PROGRAM ITSELF (dlopen(NULL)): dlsym on it is the
 * global scope, as RTLD_DEFAULT. */
static const char g_dl_programma = 0;

#define DL_RTLD_NOW     0x0002          /* RTLD_NOW of lib/include/libc.h */
#define DL_RTLD_NOLOAD  0x0004          /* RTLD_NOLOAD */

void *dlopen(const char *nome, int flag)
{
    DlModulo *m;

    /* RTLD_LAZY/NOW/GLOBAL: everything is bound */
    if (nome == 0) return (void *)&g_dl_programma;

    dl_prendi();
    if (flag & DL_RTLD_NOLOAD) {               /* only if someone already loaded it */
        m = dl_gia(nome);
        if (m) m->conta++;
        dl_lascia();
        if (!m) dl_sbaglio("not loaded (RTLD_NOLOAD)", nome);
        return (void *)m;
    }
    g_dl_non_dyn = 0;
    g_dl_errore = 0;
    {
        int da = g_dl_n_da_avviare;     /* 0, unless dlopen from a constructor */

        /* as ld.so: a name without '/' is also looked for in the program's
         * RPATH, and the libraries it brings inherit from the program
         * (DlCatena in libc_dl.c) */
        DlCatena *r = g_dl_radice, *prima = g_dl_catena;

        g_dl_catena = r;
        m = dl_carica(nome, r ? r->rpath : 0, r ? r->origine : 0);
        g_dl_catena = prima;
        if (!m) dl_lascia_coda(da);
        else if (dl_finisci(da, 0, 0, 0, 0, 0) != 0) m = 0;
    }
    dl_lascia();
    if (!m && g_dl_non_dyn)
        dl_sbaglio("not a shared object (an ET_EXEC: a program, or an EX-OS library "
                   "from before 19 November 2026)", nome);
    else if (!m && !g_dl_errore)
        dl_sbaglio("cannot open shared object file (missing, or not an ELF the kernel can map)", nome);
    if (dl_debug()) dl_debug_dici("dlopen ", nome, m ? ": fatto" : ": FALLITO");
    if (!m && dl_debug()) dl_debug_dici("  dlerror: ", g_dl_errore, 0);
    return (void *)m;
}

void *dlsym(void *h, const char *nome)
{
    void *p;

    if (!nome) { dl_sbaglio("no symbol name", "dlsym"); return 0; }
    if (h == (void *)-1) {                   /* RTLD_NEXT: after the caller's module */
        p = dl_dopo(__builtin_return_address(0), nome);
        if (!p) dl_sbaglio("undefined symbol", nome);
        return p;
    }
    if (h == 0 || h == (void *)&g_dl_programma) {
        /* the global scope: the program's table, the libc's, the libraries */
        DlModulo    *chi;
        const DlSim *s = 0;

        p = dl_globale(nome, &chi, &s, 0);
        if (!p) dl_sbaglio("undefined symbol", nome);
        return p;
    }
    if (((const DlModulo *)h)->magia != DL_MOD_MAGIA) { dl_sbaglio("not a handle from dlopen", "dlsym"); return 0; }
    p = dl_nel_grafo((DlModulo *)h, nome);
    if (!p) dl_sbaglio("undefined symbol", nome);
    return p;
}

#include "include/exlib.h"

/* exlib_* (lib/include/exlib.h): what the EX-OS programs and libraries call
 * to open an OPTIONAL library (eximg.so, exfont.so, exsuono.so, excss.so,
 * the two JavaScript engines). The handle is dlopen's; ExLibTesta is only
 * its name. Until 19 November 2026 lib/exlib/exlib.c, linked into each. */
const ExLibTesta *exlib_apri(const char *percorso)
{
    if (percorso == 0 || percorso[0] == '\0') return 0;
    return (const ExLibTesta *)dlopen(percorso, DL_RTLD_NOW);
}

const ExLibTesta *exlib_apri_fra(const char *const *percorsi, int quanti)
{
    int i;

    for (i = 0; i < quanti; i++) {
        const ExLibTesta *t = exlib_apri(percorsi[i]);
        if (t) return t;
    }
    return 0;
}

void *exlib_simbolo(const ExLibTesta *t, const char *nome)
{
    if (t == 0 || nome == 0) return 0;
    return dlsym((void *)t, nome);
}

/* A library is unmapped at its last dlclose, after its DT_FINI_ARRAY
 * (lib/libc_dl.c). */
int dlclose(void *h)
{
    if (h && h != (void *)-1 && h != (void *)&g_dl_programma &&
        ((const DlModulo *)h)->magia == DL_MOD_MAGIA) {
        dl_prendi();
        dl_chiudi((DlModulo *)h);
        dl_lascia();
    }
    return 0;
}

char *dlerror(void)
{
    const char *e = g_dl_errore;

    g_dl_errore = 0;
    return (char *)e;
}

/* =============================================================================
 * The program itself, for dladdr (17 October 2026, rustc on EX-OS)
 *
 * ! rustc FINDS ITS SYSROOT WITH dladdr ON ONE OF ITS OWN FUNCTIONS, and took
 * the file name to be the compiler's: <sysroot>/bin/rustc. dladdr answered
 * only for the .so files libc_dl.c loaded, so rustc stopped at its first
 * line ("Failed finding sysroot: dladdr failed"). An address inside the
 * program (from 0x08000000, where every EX-OS program is linked, to _end)
 * now gives the program's path, as glibc's dladdr does: argv[0] (saved by
 * _libc_start, libc_avvio.c), made absolute with the current directory or
 * looked up in PATH as the shell found it. No symbol name: the program
 * keeps no symbol table at run time.
 * ============================================================================= */
extern char *__exos_argv0;          /* defined and set in libc_avvio.c */
extern char _end[] __attribute__((weak));

static char g_dl_eseguibile[320];

/* the program's file, absolute: 0 = unknown (dladdr, dlinfo) */
static const char *dl_eseguibile(void)
{
    const char *a = __exos_argv0;
    struct stat st;

    if (!a || !a[0]) return 0;
    if (!g_dl_eseguibile[0]) {
        if (a[0] == '/') {
            strncpy(g_dl_eseguibile, a, sizeof(g_dl_eseguibile) - 1);
        } else if (strchr(a, '/')) {
            size_t n;

            if (!getcwd(g_dl_eseguibile, sizeof(g_dl_eseguibile))) return 0;
            n = strlen(g_dl_eseguibile);
            if (n + strlen(a) + 2 >= sizeof(g_dl_eseguibile)) { g_dl_eseguibile[0] = 0; return 0; }
            if (n > 1) g_dl_eseguibile[n++] = '/';
            strcpy(g_dl_eseguibile + n, a);
        } else {
            const char *p = getenv("PATH");
            char        cand[320];

            while (p && *p && !g_dl_eseguibile[0]) {
                const char *fine = strchr(p, ':');
                size_t      n = fine ? (size_t)(fine - p) : strlen(p);

                if (n > 0 && n + strlen(a) + 2 < sizeof(cand)) {
                    memcpy(cand, p, n);
                    cand[n] = '/';
                    strcpy(cand + n + 1, a);
                    if (stat(cand, &st) == 0) strcpy(g_dl_eseguibile, cand);
                }
                p = fine ? fine + 1 : 0;
            }
            if (!g_dl_eseguibile[0]) return 0;
        }
    }
    return g_dl_eseguibile;
}

static int dl_addr_programma(const void *indirizzo, DlInfo *info)
{
    uintptr_t x = (uintptr_t)indirizzo;

    if (_end && (x < 0x08000000u || x >= (uintptr_t)_end)) return 0;
    if (!dl_eseguibile()) return 0;
    info->dli_fname = g_dl_eseguibile;
    info->dli_fbase = (void *)0x08000000u;
    info->dli_sname = 0;
    info->dli_saddr = 0;
    return 1;
}

int dladdr(const void *indirizzo, void *info) /* Dl_info *, see libc.h */
{
    if (info && dl_addr_elf(indirizzo, (DlInfo *)info)) return 1;
    if (info && dl_addr_programma(indirizzo, (DlInfo *)info)) return 1;
    return 0;
}

/* =============================================================================
 * dlinfo (D29, 9 December 2026), the requests of glibc's <dlfcn.h>
 *
 * RTLD_DI_LINKMAP gives the object's struct link_map: one per module, kept
 * in DlModulo (DlLink, same layout as <link.h>), the list made again under
 * the loader's lock at every call - program first, then the global scope in
 * load order, as glibc's _r_debug chain. RTLD_DI_SERINFO tells the search
 * this loader really makes for the object's dependencies: LD_LIBRARY_PATH,
 * its own DT_RUNPATH or DT_RPATH, the program's DT_RPATH when the object has
 * no DT_RUNPATH, the system's folders; $ORIGIN expanded. TLS_MODID is the
 * id our DTPMOD relocations write (the program's static block is 0).
 * CONFIGADDR and the PROFILE ones are refused, as glibc does.
 * ============================================================================= */
#define DL_DI_LMID        1
#define DL_DI_LINKMAP     2
#define DL_DI_CONFIGADDR  3
#define DL_DI_SERINFO     4
#define DL_DI_SERINFOSIZE 5
#define DL_DI_ORIGIN      6
#define DL_DI_PROFILENAME 7
#define DL_DI_PROFILEOUT  8
#define DL_DI_TLS_MODID   9
#define DL_DI_TLS_DATA    10
#define DL_DI_PHDR        11

/* ! DUPLICATED FROM lib/include/dlfcn.h: keep identical */
typedef struct { char *dls_name; unsigned int dls_flags; } DlSerPath;
typedef struct { size_t dls_size; unsigned int dls_cnt; DlSerPath dls_serpath[1]; } DlSerInfo;

static DlLink g_dl_lm_programma;

/* the object behind a handle: 0 = the program, -1 = not a handle */
static DlModulo *dl_di_modulo(void *h)
{
    if (h == 0 || h == (void *)&g_dl_programma) return 0;
    if (h == (void *)-1 || ((const DlModulo *)h)->magia != DL_MOD_MAGIA) return (DlModulo *)-1;
    return (DlModulo *)h;
}

static void dl_di_catena(void)
{
    DlTab  *t = dl_tab_leggi(&g_dlm_tab);
    DlLink *prima = &g_dl_lm_programma;
    int     i, j;

    g_dl_lm_programma.l_addr = DL_PROG_BASE;
    g_dl_lm_programma.l_name = (char *)"";
    g_dl_lm_programma.l_ld   = (void *)DL_PROG_DIN;
    g_dl_lm_programma.l_prev = 0;
    g_dl_lm_programma.l_next = 0;
    for (i = 0; t && i < t->n; i++) {
        DlModulo *m = (DlModulo *)t->v[i];

        if (!m || m == &g_dl_prog_collegato || m->magia != DL_MOD_MAGIA) continue;
        for (j = 0; j < i && t->v[j] != m; j++) ;
        if (j < i) continue;
        m->lm.l_addr = m->base;
        m->lm.l_name = m->percorso ? m->percorso : (char *)"";
        m->lm.l_ld   = (void *)m->din;
        m->lm.l_prev = prima;
        m->lm.l_next = 0;
        prima->l_next = &m->lm;
        prima = &m->lm;
    }
}

/* the folder of the object's file, as $ORIGIN */
static char *dl_di_origine(DlModulo *m)
{
    const char *p = m ? m->percorso : 0;
    const char *b;
    char       *o;

    if (!m) p = dl_eseguibile();                 /* the program: dladdr's path */
    if (!p || !(b = strrchr(p, '/'))) return strdup(".");
    o = (char *)malloc((size_t)(b - p) + 2);
    if (!o) return 0;
    if (b == p) { o[0] = '/'; o[1] = 0; }
    else { memcpy(o, p, (size_t)(b - p)); o[b - p] = 0; }
    return o;
}

/* one pass over the lists: counts (out == 0) or fills. Returns the bytes */
static size_t dl_di_serie(const char *const *liste, const unsigned int *flag,
                          const char *const *origini, int nl, DlSerInfo *out, unsigned int *quanti)
{
    size_t       testa = sizeof(DlSerInfo), testi = 0;
    unsigned int n = 0;
    char        *s = 0;
    int          k;

    for (k = 0; k < nl; k++) {
        const char *l = liste[k], *origine = origini[k];
        while (l && *l) {
            const char *f = strchr(l, ':');
            size_t      dn = f ? (size_t)(f - l) : strlen(l), w = dn;
            int         ori = dn >= 7 && strncmp(l, "$ORIGIN", 7) == 0;

            if (ori) w = dn - 7 + strlen(origine ? origine : ".");
            if (dn) {
                if (out) {
                    if (!s) s = (char *)&out->dls_serpath[out->dls_cnt];
                    out->dls_serpath[n].dls_name  = s;
                    out->dls_serpath[n].dls_flags = flag[k];
                    if (ori) { strcpy(s, origine ? origine : "."); memcpy(s + strlen(s), l + 7, dn - 7); }
                    else memcpy(s, l, dn);
                    s[w] = 0;
                    s += w + 1;
                }
                n++;
                testi += w + 1;
            }
            l = f ? f + 1 : 0;
        }
    }
    *quanti = n;
    return testa + (n ? (n - 1) * sizeof(DlSerPath) : 0) + testi;
}

int dlinfo(void *h, int richiesta, void *arg)
{
    DlModulo *m = dl_di_modulo(h);
    int       r = 0;

    if (m == (DlModulo *)-1) { dl_sbaglio("not a handle from dlopen", "dlinfo"); return -1; }
    if (!arg) { dl_sbaglio("no argument", "dlinfo"); return -1; }
    dl_prendi();
    switch (richiesta) {
    case DL_DI_LMID:
        *(long *)arg = 0;                        /* LM_ID_BASE: one namespace */
        break;
    case DL_DI_LINKMAP:
        dl_di_catena();
        *(DlLink **)arg = m ? &m->lm : &g_dl_lm_programma;
        break;
    case DL_DI_ORIGIN: {
        char *o = dl_di_origine(m);
        if (!o) { dl_sbaglio("origin unknown", "dlinfo"); r = -1; break; }
        strcpy((char *)arg, o);                  /* glibc: the caller's buffer is big enough */
        free(o);
        break;
    }
    case DL_DI_SERINFO:
    case DL_DI_SERINFOSIZE: {
        static const char *const dove = "/lib:/exos/lib:/exwin/lib:/cdrom/lib:/cdrom/exos/lib:/cdrom/exwin/lib";
        const char  *l[4], *og[4];
        unsigned int f[4], n;
        DlCatena     a;
        char        *o = dl_di_origine(m), *op = m ? dl_di_origine(0) : 0;
        int          nl = 0;
        DlSerInfo   *si = (DlSerInfo *)arg;
        size_t       dim;

        memset(&a, 0, sizeof(a));
        if (m) dl_anello(&a, m->din, m->str);
        else if (g_dl_radice) a = *g_dl_radice;
        /* the program's RPATH expands with the program's folder */
        og[nl] = o;  l[nl] = getenv("LD_LIBRARY_PATH"); f[nl++] = 0x02;  /* LA_SER_LIBPATH */
        og[nl] = o;  l[nl] = a.cerca;                   f[nl++] = 0x04;  /* LA_SER_RUNPATH */
        if (m && !a.runpath && g_dl_radice) { og[nl] = op; l[nl] = g_dl_radice->rpath; f[nl++] = 0x04; }
        og[nl] = o;  l[nl] = dove;                      f[nl++] = 0x40;  /* LA_SER_DEFAULT */
        if (richiesta == DL_DI_SERINFOSIZE) {
            dim = dl_di_serie(l, f, og, nl, 0, &n);
            si->dls_size = dim;
            si->dls_cnt  = n;
        } else {
            dim = dl_di_serie(l, f, og, nl, 0, &n);
            if (si->dls_cnt < n || si->dls_size < dim) {
                dl_sbaglio("buffer too small (RTLD_DI_SERINFOSIZE first)", "dlinfo");
                r = -1;
            } else {
                si->dls_cnt = n;
                si->dls_size = dim;
                dl_di_serie(l, f, og, nl, si, &n);
            }
        }
        free(o);
        free(op);
        break;
    }
    case DL_DI_TLS_MODID:
        *(size_t *)arg = m ? (size_t)m->tls_id : 0;
        break;
    case DL_DI_TLS_DATA: {
        void *b = 0;
        if (!m) {                                /* the static block under the thread pointer */
            uintptr_t dim = dl_tls_programma();
            if (dim) b = (void *)(dl_tp() - dim);
        } else {                                 /* this thread's block, if made already */
            b = dl_tls_dato_mio(m->tls_id);
        }
        *(void **)arg = b;
        break;
    }
    case DL_DI_PHDR: {
        const DlFase *ff = 0;
        int           nf = 0;
#ifdef EXOS_LIBC_ELF
        if (!m) { ff = g_ld_phdr; nf = g_ld_phnum; }
#else
        if (!m && &__ehdr_start) dl_fasi_di(&__ehdr_start, &ff, &nf);
#endif
        if (m && m->base >= (uintptr_t)m->mappa && m->base < (uintptr_t)m->mappa + m->misura)
            dl_fasi_di((const void *)m->base, &ff, &nf);
        *(const DlFase **)arg = ff;
        r = nf;
        break;
    }
    default:                                     /* CONFIGADDR, PROFILENAME, PROFILEOUT... */
        dl_sbaglio("unsupported dlinfo request", "dlinfo");
        r = -1;
    }
    dl_lascia();
    return r;
}
#endif /* !EXOS_LIBC_SO */

int interrompi(int pid)
{
    return (int)_syscall1(SYS_INTERROMPI, (unsigned int)pid);
}

/* getpriority, setpriority, nice (kernel 0.377, voce 143 D8): the kernel's
 * SYS_PRIORITA answers nice + 20. Five classes, not forty steps: what is
 * set comes back rounded (-10, 0, 10, 19). PRIO_PGRP and PRIO_USER: EX-OS
 * has no groups of processes, so only "chi" 0 (the caller's) is accepted. */
#define SYS_PRIORITA        292
#define PRIORITA_SOLO_LEGGI 0x7FFFFFFF

int getpriority(int quale, unsigned int chi)
{
    int32_t r;

    if (quale < 0 || quale > 2) { errno = EINVAL; return -1; }
    if (quale != 0 && chi != 0) { errno = ESRCH; return -1; }
    r = _syscall2(SYS_PRIORITA, quale == 0 ? chi : 0, PRIORITA_SOLO_LEGGI);
    if (r < 0) { errno = -r; return -1; }
    errno = 0;          /* -1 is a valid priority: callers look at errno */
    return r - 20;
}

int setpriority(int quale, unsigned int chi, int prio)
{
    if (quale < 0 || quale > 2) { errno = EINVAL; return -1; }
    if (quale != 0 && chi != 0) { errno = ESRCH; return -1; }
    if (prio < -20) prio = -20;
    if (prio > 19)  prio = 19;
    return err_posix(_syscall2(SYS_PRIORITA, quale == 0 ? chi : 0, (uint32_t)prio)) < 0 ? -1 : 0;
}

int nice(int quanto)
{
    int ora = getpriority(0 /* PRIO_PROCESS */, 0);

    if (ora == -1 && errno) return -1;
    if (setpriority(0 /* PRIO_PROCESS */, 0, ora + quanto) < 0) {
        if (errno == EACCES) errno = EPERM;     /* POSIX's nice says EPERM */
        return -1;
    }
    return getpriority(0 /* PRIO_PROCESS */, 0);
}

/* The boot logo (kernel 0.378, voce 150): LOGO_STATO answers bit 0 logo = 1
 * in kernel.cfg, bit 1 the logo on the screen, bit 2 graphics; LOGO_AVANZA
 * moves the bar to val per thousand, LOGO_FINE puts the text back (root). */
#define SYS_LOGO 293

int avvio_logo(int op, unsigned int val)
{
    return err_posix(_syscall2(SYS_LOGO, (uint32_t)op, val));
}

#define SYS_TRACCIA 295
int traccia_syscall(int livello)
{
    return err_posix(_syscall1(SYS_TRACCIA, (uint32_t)livello));
}

int pty_apri(int fd[2])
{
    return (int)_syscall1(SYS_PTY_APRI, (uintptr_t)fd);
}

int pty_ctl(int fd, unsigned int cmd, unsigned int arg)
{
    return (int)_syscall3(SYS_PTY_CTL, (unsigned int)fd, cmd, arg);
}

/* =============================================================================
 * Byte imprevedibili — vedi kernel/arch/x86/entropia.c per il perche'
 *
 * ! getentropy() E' IL NOME CHE CONTA, e non e' una scelta estetica:
 * OpenSSL lo cerca come simbolo DEBOLE prima di qualunque altra cosa
 * (providers/implementations/rands/seeding/rand_unix.c). Fornirlo con
 * questa firma esatta e' quello che permette di configurare OpenSSL per
 * EX-OS senza toccarne una riga.
 *
 * ! RITORNA 0 O -1, NON IL NUMERO DI BYTE. E' la firma di OpenBSD, che
 * e' quella che i chiamanti si aspettano: getentropy() o riempie TUTTO il
 * buffer o fallisce. Un riempimento parziale silenzioso qui sarebbe una
 * chiave meta' prevedibile.
 * ============================================================================= */
int getentropy(void *buf, size_t len)
{
    unsigned char *p = (unsigned char *)buf;
    size_t         fatti = 0;

    /* Il limite di OpenBSD, e vale la pena tenerlo: chi chiede piu' di
     * 256 byte di entropia vera sta usando l'attrezzo sbagliato — quello
     * che gli serve e' un DRBG seminato con questi. */
    if (len > 256) { errno = EIO; return -1; }

    while (fatti < len) {
        int n = (int)_syscall2(SYS_RANDOM, (uintptr_t)(p + fatti),
                               (unsigned int)(len - fatti));

        if (n <= 0) {
            errno = (n == -EAGAIN) ? EAGAIN : EIO;
            return -1;
        }
        fatti += (size_t)n;
    }
    return 0;
}

/* La forma Linux: ritorna quanti byte ha scritto. `flags` si ignora —
 * qui non esiste la distinzione fra /dev/random e /dev/urandom, perche'
 * non esiste un generatore che continui a macinare: c'e' un serbatoio,
 * e quando e' vuoto lo si dice. */
ssize_t getrandom(void *buf, size_t len, unsigned int flags)
{
    int n;

    (void)flags;
    n = (int)_syscall2(SYS_RANDOM, (uintptr_t)buf, (unsigned int)len);
    if (n < 0) { errno = -n; return -1; }
    return (ssize_t)n;
}

#ifndef EXOS_LIBC_SO
/* =============================================================================
 * arc4random — il DRBG in spazio utente (@ARC4RANDOM, 1 ottobre 2026)
 *
 * Il contratto sta in lib/include/libc.h. Il kernel raccoglie il seme e lo
 * conta con prudenza: ogni prelievo da getentropy() scala la stima, e chi
 * chiede spesso (Gecko vuole byte casuali per ogni UUID, ogni hash, ogni
 * connessione) riceve EAGAIN. Qui il seme si prende UNA volta, 40 byte
 * (chiave e nonce di ChaCha20), e si espande.
 *
 * Il generatore e' quello di OpenBSD nella sostanza: ChaCha20 (RFC 7539),
 * e dopo ogni richiesta i primi 40 byte di un blocco nuovo diventano la
 * chiave successiva ("fast key erasure"), quindi chi legge la memoria dopo
 * non risale ai byte gia' consegnati. Ogni ARC4_RESEME byte prodotti si
 * mescolano nella chiave altri 40 byte del kernel; se in quel momento il
 * kernel dice EAGAIN si va avanti con la chiave che c'e' — e' gia' buona.
 *
 * ! IL PRIMO SEME SI ASPETTA, NON SI INVENTA: se getentropy() dice EAGAIN si
 * riprova ogni 10 ms (ogni richiesta fa girare al kernel la raccolta da
 * jitter), fino a un minuto; poi abort(). Proseguire senza seme vorrebbe
 * dire chiavi prevedibili, e arc4random non ha un modo per fallire.
 *
 * Solo in libc.a: la libc.so del floppy non ha posto.
 * ============================================================================= */

#define ARC4_RESEME     (1600u * 1024u)

static volatile int g_arc4_lucchetto = 0;
static uint32_t     g_arc4_stato[16];
static int          g_arc4_seminato = 0;
static uint32_t     g_arc4_prodotti = 0;

#define ARC4_ROT(v, n)   (((v) << (n)) | ((v) >> (32 - (n))))
#define ARC4_QR(a, b, c, d) do {                                   \
    a += b; d ^= a; d = ARC4_ROT(d, 16);                           \
    c += d; b ^= c; b = ARC4_ROT(b, 12);                           \
    a += b; d ^= a; d = ARC4_ROT(d, 8);                            \
    c += d; b ^= c; b = ARC4_ROT(b, 7);                            \
} while (0)

/* Un blocco di ChaCha20 (64 byte) dallo stato, poi il contatore avanza. */
static void arc4_blocco(uint32_t st[16], unsigned char out[64])
{
    uint32_t x[16];
    int      i;

    for (i = 0; i < 16; i++) x[i] = st[i];
    for (i = 0; i < 10; i++) {
        ARC4_QR(x[0], x[4], x[ 8], x[12]);
        ARC4_QR(x[1], x[5], x[ 9], x[13]);
        ARC4_QR(x[2], x[6], x[10], x[14]);
        ARC4_QR(x[3], x[7], x[11], x[15]);
        ARC4_QR(x[0], x[5], x[10], x[15]);
        ARC4_QR(x[1], x[6], x[11], x[12]);
        ARC4_QR(x[2], x[7], x[ 8], x[13]);
        ARC4_QR(x[3], x[4], x[ 9], x[14]);
    }
    for (i = 0; i < 16; i++) {
        uint32_t v = x[i] + st[i];
        out[4 * i]     = (unsigned char)v;
        out[4 * i + 1] = (unsigned char)(v >> 8);
        out[4 * i + 2] = (unsigned char)(v >> 16);
        out[4 * i + 3] = (unsigned char)(v >> 24);
    }
    st[12]++;
}

static uint32_t arc4_le32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Chiave (32 byte) e nonce (12 byte) nello stato; il contatore riparte.
 * Esposta col nome riservato solo per la prova coi vettori di RFC 7539. */
void __exos_chacha20_imposta(uint32_t st[16], const unsigned char chiave[32],
                             uint32_t contatore, const unsigned char nonce[12])
{
    int i;

    st[0] = 0x61707865u; st[1] = 0x3320646eu;
    st[2] = 0x79622d32u; st[3] = 0x6b206574u;
    for (i = 0; i < 8; i++) st[4 + i] = arc4_le32(chiave + 4 * i);
    st[12] = contatore;
    for (i = 0; i < 3; i++) st[13 + i] = arc4_le32(nonce + 4 * i);
}

void __exos_chacha20_blocco(uint32_t st[16], unsigned char out[64])
{
    arc4_blocco(st, out);
}

/* Mescola 40 byte nella chiave e nel nonce correnti (XOR) e riparte. */
static void arc4_mescola(const unsigned char seme[40])
{
    unsigned char k[40];
    int           i;

    for (i = 0; i < 8; i++) {
        k[4 * i]     = (unsigned char)g_arc4_stato[4 + i];
        k[4 * i + 1] = (unsigned char)(g_arc4_stato[4 + i] >> 8);
        k[4 * i + 2] = (unsigned char)(g_arc4_stato[4 + i] >> 16);
        k[4 * i + 3] = (unsigned char)(g_arc4_stato[4 + i] >> 24);
    }
    for (i = 0; i < 2; i++) {
        k[32 + 4 * i]     = (unsigned char)g_arc4_stato[14 + i];
        k[32 + 4 * i + 1] = (unsigned char)(g_arc4_stato[14 + i] >> 8);
        k[32 + 4 * i + 2] = (unsigned char)(g_arc4_stato[14 + i] >> 16);
        k[32 + 4 * i + 3] = (unsigned char)(g_arc4_stato[14 + i] >> 24);
    }
    for (i = 0; i < 40; i++) k[i] ^= seme[i];
    {
        unsigned char nonce[12] = {0};
        for (i = 0; i < 8; i++) nonce[4 + i] = k[32 + i];
        __exos_chacha20_imposta(g_arc4_stato, k, 0, nonce);
    }
    memset(k, 0, sizeof k);
}

static void arc4_semina(void)
{
    unsigned char seme[40];
    int           tentativi;

    for (tentativi = 0; getentropy(seme, sizeof seme) != 0; tentativi++) {
        struct timespec pausa = { 0, 10 * 1000 * 1000 };
        if (tentativi >= 6000) {
            static const char msg[] =
                "arc4random: il sistema non da' entropia dopo un minuto\n";
            write(2, msg, sizeof msg - 1);
            abort();
        }
        nanosleep(&pausa, NULL);
    }
    arc4_mescola(seme);
    memset(seme, 0, sizeof seme);
    g_arc4_seminato = 1;
    g_arc4_prodotti = 0;
}

static void arc4_controlla_seme(size_t n)
{
    if (!g_arc4_seminato) {
        arc4_semina();
    } else if (g_arc4_prodotti > ARC4_RESEME) {
        unsigned char seme[40];
        if (getentropy(seme, sizeof seme) == 0) arc4_mescola(seme);
        memset(seme, 0, sizeof seme);
        g_arc4_prodotti = 0;
    }
    g_arc4_prodotti += (uint32_t)(n > 0xffffu ? 0xffffu : n);
}

/* Dopo ogni richiesta: un blocco nuovo diventa la chiave seguente. */
static void arc4_ricambia(void)
{
    unsigned char b[64];

    arc4_blocco(g_arc4_stato, b);
    arc4_mescola(b);
    memset(b, 0, sizeof b);
}

void arc4random_buf(void *buf, size_t n)
{
    unsigned char *p = (unsigned char *)buf;
    unsigned char  b[64];

    mutex_prendi(&g_arc4_lucchetto);
    arc4_controlla_seme(n);
    while (n > 0) {
        size_t m = n < 64 ? n : 64;
        arc4_blocco(g_arc4_stato, b);
        memcpy(p, b, m);
        p += m; n -= m;
        if (g_arc4_stato[12] == 0) arc4_ricambia();   /* contatore girato */
    }
    arc4_ricambia();
    mutex_lascia(&g_arc4_lucchetto);
    memset(b, 0, sizeof b);
}

uint32_t arc4random(void)
{
    uint32_t v;
    arc4random_buf(&v, sizeof v);
    return v;
}

/* Uniforme in [0, limite): si scartano i valori sotto 2^32 mod limite. */
uint32_t arc4random_uniform(uint32_t limite)
{
    uint32_t minimo, v;

    if (limite < 2) return 0;
    minimo = (uint32_t)(-limite) % limite;
    do { v = arc4random(); } while (v < minimo);
    return v % limite;
}
#endif /* !EXOS_LIBC_SO */

/* =============================================================================
 * Configurazione e identita' del sistema — vedi libc.h per il contratto
 * ============================================================================= */

/* ! IL SECONDO ARGOMENTO SI IGNORA, ed e' li' per la firma di POSIX.
 * EX-OS non ha permessi (vedi chmod piu' sopra), quindi non c'e' niente da
 * applicare. Fino ad agosto 2026 la firma era a UN argomento — piu'
 * onesta e incompatibile: `mkdir(nome, 0755)` non compilava, ed e' cio'
 * che scrive ogni programma portato da un Unix (bucomm.c di binutils fra
 * i primi). I due chiamanti interni sono stati aggiornati. */
int mkdir(const char *path, mode_t modo)
{
    /* the mode with EXOS_MODO_DATO, the umask taken away by the kernel (0.388) */
    return (int)err_posix(_syscall2(SYS_MKDIR, (uintptr_t)path, 0xE0D00000u | ((uint32_t)modo & 07777u)));
}

int rmdir(const char *path)
{
    return (int)err_posix(_syscall1(SYS_RMDIR, (uintptr_t)path));
}

int unlink(const char *path)
{
    return (int)err_posix(_syscall1(SYS_UNLINK, (uintptr_t)path));
}

/* remove() e' unlink() con il nome che usa il C standard. Sui sistemi
 * veri i due differiscono sulle directory (remove chiama rmdir); qui la
 * syscall di cancellazione e' una sola, e chi cancella una directory
 * riceve l'errore che il VFS ritiene giusto. */
int remove(const char *path)
{
    return unlink(path);
}

/* =============================================================================
 * execv / execvp — sostituire il proprio programma con un altro
 *
 * SYS_EXEC prende (percorso, argv, envp) e rimpiazza il processo che la
 * chiama: e' l'exec di POSIX, non una spawn. Se va a buon fine NON
 * RITORNA, e chi la chiama deve trattare ogni ritorno come un errore —
 * il valore negativo dice quale.
 *
 * envp e' sempre NULL: l'ambiente di EX-OS non e' un vettore sullo stack
 * ma la sezione [env] di /boot/kernel.cfg, che il nuovo programma legge
 * da se' con getconf(). Passare un vettore che il kernel ignorerebbe
 * darebbe l'impressione sbagliata che l'ambiente si erediti.
 * ============================================================================= */
int execv(const char *path, char *const argv[])
{
    /* the environment goes along, as POSIX wants (kernel 0.274 reads it) */
    return err_posix(_syscall3(SYS_EXEC, (uintptr_t)path, (uintptr_t)argv, (uintptr_t)environ));
}

int execvp(const char *file, char *const argv[])
{
    /* La 'p' sta per "cerca nel percorso di ricerca". Un nome che contiene
     * una barra non e' un nome da cercare: e' gia' un percorso, e cercarlo
     * altrove sarebbe sbagliato oltre che inutile. */
    if (file == NULL || *file == '\0') return -2;    /* -ENOENT */
    if (strchr(file, '/') != NULL) return execv(file, argv);

    static const char *dirs[] = { "/bin/", "/usr/bin/", NULL };
    char percorso[256];

    for (int i = 0; dirs[i]; i++) {
        size_t dl = strlen(dirs[i]), fl = strlen(file);
        if (dl + fl + 1 > sizeof(percorso)) continue;
        memcpy(percorso, dirs[i], dl);
        memcpy(percorso + dl, file, fl + 1);

        /* Se il file non c'e' si passa al prossimo; se c'e' ed exec
         * fallisce lo stesso, l'errore e' quello vero e va riportato. */
        int fd = open(percorso, O_RDONLY);
        if (fd < 0) continue;
        close(fd);
        return execv(percorso, argv);
    }
    return -2;      /* -ENOENT: nessuna directory di ricerca lo contiene */
}

/* execl, execlp: the list into a vector, then execv/execvp (64 at most). */
#define EXECL_MAX 64
static int lista_argv(const char *arg, __builtin_va_list ap, char **v)
{
    int n = 0;

    v[n++] = (char *)arg;
    while (arg != NULL) {
        if (n >= EXECL_MAX) return -1;
        arg = __builtin_va_arg(ap, const char *);
        v[n++] = (char *)arg;
    }
    return 0;
}

int execl(const char *path, const char *arg, ...)
{
    char *v[EXECL_MAX + 1];
    __builtin_va_list ap;
    int r;

    __builtin_va_start(ap, arg);
    r = lista_argv(arg, ap, v);
    __builtin_va_end(ap);
    if (r < 0) { errno = E2BIG; return -1; }
    return execv(path, v);
}

int execlp(const char *file, const char *arg, ...)
{
    char *v[EXECL_MAX + 1];
    __builtin_va_list ap;
    int r;

    __builtin_va_start(ap, arg);
    r = lista_argv(arg, ap, v);
    __builtin_va_end(ap);
    if (r < 0) { errno = E2BIG; return -1; }
    return execvp(file, v);
}

int getconf(const char *key, char *buf, size_t size)
{
    return (int)_syscall3(SYS_GETENV, (uintptr_t)key, (uintptr_t)buf,
                          (uint32_t)size);
}

/* =============================================================================
 * getenv — la facciata POSIX su getconf()
 *
 * Le "variabili d'ambiente" di EX-OS sono la sezione [env] di
 * /boot/kernel.cfg, lette dal kernel e chieste con una syscall: non c'e'
 * un vettore `environ` in fondo allo stack del processo, come su Unix.
 * getconf() e' l'interfaccia onesta di quel meccanismo (scrive in un
 * buffer di chi chiama, dice quanto ha scritto) ed e' quella da preferire
 * nel codice nuovo — il commento sopra la sua dichiarazione lo diceva gia'
 * quando getenv() non esisteva.
 *
 * getenv() esiste perche' il codice di terzi la chiama e basta.
 *
 * ! IL PUNTATORE RITORNATO VALE FINO ALLA CHIAMATA SUCCESSIVA. Su Unix
 * punta dentro l'ambiente del processo e resta valido; qui punta a un
 * buffer statico riusato, perche' l'alternativa — allocare — vorrebbe dire
 * una perdita di memoria a ogni chiamata, dato che nessuno libera cio' che
 * getenv ritorna. Chi deve conservare il valore ne fa una strdup.
 * ============================================================================= */
static char getenv_buf[128];

/* =============================================================================
 * L'AMBIENTE DEL PROCESSO
 *
 * `environ` arriva dal padre attraverso sys_spawn (le stringhe stanno
 * sullo stack del figlio) e da li' in poi e' roba del processo: putenv() e
 * setenv() lavorano su una copia in heap, perche' la tabella iniziale sta
 * sullo stack e non si puo' allungare.
 *
 * ! getenv() RIPIEGA su /boot/kernel.cfg per le chiavi che non trova.
 * Non e' una comodita': e' cio' che tiene in piedi il comportamento di
 * prima, quando l'ambiente non esisteva e PATH/HOME/TERM venivano dalla
 * configurazione del kernel. Il primo processo (la shell, che la lancia il
 * kernel) non ha un padre da cui ereditare, e senza il ripiego si
 * troverebbe senza PATH.
 *
 * L'ordine e' quello giusto: quello che il padre ha passato VINCE sulla
 * configurazione di sistema, se no un figlio non potrebbe mai cambiare
 * niente al proprio ambiente — che e' esattamente cio' che serve a un
 * driver di compilatore per dire a cc1 dove sono gli header.
 * ============================================================================= */
char **environ = NULL;

/* =============================================================================
 * DOVE STANNO LE CINQUE VARIABILI GLOBALI — accessori per la libc condivisa
 *
 * ! UNA FUNZIONE NON PUO' AVVOLGERE UNA VARIABILE. Le 313 funzioni della libc
 * si raggiungono con un salto indiretto, che non ha bisogno di conoscerne la
 * firma; `errno`, `stdin`, `stdout`, `stderr` ed `environ` no: un programma
 * che scrive `errno = 0` scrive nella PROPRIA copia, e la libc leggerebbe la
 * sua — due variabili con lo stesso nome e nessun errore da nessuna parte.
 *
 * La soluzione e' quella di ogni libc vera: si esporta l'INDIRIZZO, e
 * l'header trasforma il nome in una lettura di quell'indirizzo (vedi le macro
 * in lib/include/libc.h). Il sorgente di chi le usa non cambia: `errno = 0` e
 * `if (errno == ENOENT)` continuano a scriversi cosi'.
 *
 * ! VALGONO ANCHE COLLEGANDO LA libc STATICAMENTE, e apposta: un solo
 * comportamento invece di due che divergono. Il costo e' una chiamata in piu'
 * per accesso, e a errno non ci si accede in un ciclo stretto.
 * ============================================================================= */
/* =============================================================================
 * errno PER FILO — trovato dal thread pointer (4 settembre 2026)
 *
 * ! DENTRO libc.so NON SI PUO' SCRIVERE `__thread`, e non e' una scelta: il
 * TLS dinamico non c'e' (lo dice kernel/include/sched.h). Le variabili
 * thread-local funzionano nei PROGRAMMI, che sono collegati staticamente e
 * usano il modello local-exec; una libreria condivisa vorrebbe
 * __tls_get_addr, che qui non esiste.
 *
 * ! MA IL THREAD POINTER SI PUO' LEGGERE, ed e' l'unica cosa che serve: ogni
 * filo ha il suo blocco TLS, e `%gs:0` contiene l'indirizzo del suo TCB — un
 * numero diverso per ogni filo, buono come chiave. La tabella qui sotto
 * associa quel numero a un errno, e la sua misura e' quella dei fili possibili
 * per processo con qualcosa di margine.
 *
 * ! IL POSTO SI PRENDE CON UN xchg, non con «se e' libero allora scrivilo»:
 * due fili che nascono insieme guarderebbero lo stesso posto vuoto e
 * scriverebbero tutti e due. Lo scambio atomico rende il valore di prima: chi
 * si ritrova in mano lo zero ha vinto, gli altri passano oltre.
 *
 * ! E IL BLOCCO C'E' SEMPRE, anche nei programmi senza variabili __thread: da
 * oggi elf_load ne fa uno del solo TCB a tutti, apposta per questa lettura.
 * Il ramo `tp == 0` resta per i casi che quel caricatore non ha preparato — un
 * task del kernel — dove un errno condiviso e' comunque meglio di un fault.
 * ============================================================================= */
/* ! A CHAIN OF BLOCKS SINCE 28 OCTOBER 2026 (kernel 0.282: no ceiling on
 * threads). The first block is static; the next ones come from SYS_MMAP
 * (pagine_tabella) when a thread finds them all taken. A block is never
 * freed, so a reader walks the chain without a lock. */
#define ERRNO_POSTI  64          /* places per block */

typedef struct ErrnoBlocco {
    struct ErrnoBlocco *volatile succ;
    struct { volatile int tp; int valore; } p[ERRNO_POSTI];
} ErrnoBlocco;

static ErrnoBlocco  g_errno_posti;
static volatile int g_errno_m = 0;     /* only to link a new block */

/* ! QUI DENTRO LA MACRO SI SPEGNE, o `&errno_condiviso` diventerebbe
 * `&(*__errno_dove())` — cioe' questa funzione che chiama se stessa. Si
 * riaccende subito dopo, perche' tutto il resto del file la vuole. */
#undef errno
int *__errno_dove(void)
{
    unsigned int tp;
    ErrnoBlocco *b;
    int          i;

    {
        TcbExos *t = tcb_mio();                  /* voce 180 J: one read */

        if (t) return &t->err;
    }
    TP_LEGGI(tp);
    if (tp == 0) return &errno_condiviso;        /* nessun blocco: quello di scorta */

    for (b = &g_errno_posti; b; b = b->succ)
        for (i = 0; i < ERRNO_POSTI; i++)
            if ((unsigned int)b->p[i].tp == tp) return &b->p[i].valore;

    for (;;) {
        ErrnoBlocco *ultimo = NULL, *nuovo;

        for (b = &g_errno_posti; b; ultimo = b, b = b->succ)
            for (i = 0; i < ERRNO_POSTI; i++)
                /* ! COMPARE AND SWAP, NOT xchg (8 November 2026): xchg
                 * writes whatever was there. Two threads on two processors
                 * (kernel 0.321) saw the same empty place, the second
                 * overwrote the first one's tp, and that thread found no
                 * place of its own any more and took a new one at 0: its
                 * errno lost. (The errno that tools/prova_moltifili.sh
                 * found changed came from the locks: see futex_dormi.) */
                if (b->p[i].tp == 0 &&
                    mutex_cmpxchg(&b->p[i].tp, 0, (int)tp) == 0) {
                    b->p[i].valore = 0;
                    return &b->p[i].valore;
                }
        /* all taken: one more block. Whoever links it first wins; the other
         * gives its pages back and looks again. */
        nuovo = (ErrnoBlocco *)pagine_tabella(sizeof(ErrnoBlocco));
        /* Tabella piena e niente memoria: si torna a quello di scorta invece
         * di rifiutare. Un errno condiviso e' impreciso; non averne uno e'
         * un puntatore nullo. */
        if (nuovo == NULL) return &errno_condiviso;
        while (mutex_xchg(&g_errno_m, 1) != 0) ;
        if (ultimo->succ == NULL) { ultimo->succ = nuovo; nuovo = NULL; }
        g_errno_m = 0;
        if (nuovo) _syscall2(SYS_MUNMAP, (uintptr_t)nuovo, sizeof(ErrnoBlocco));
    }
}

/* Un filo che finisce lascia libero il suo posto: senza, un programma che crea
 * e aspetta fili in un ciclo riempirebbe la tabella e da li' in poi tornerebbe
 * all'errno condiviso senza dirlo a nessuno. */
#define errno (*__errno_dove())

static void errno_posto_lascia(void)
{
    unsigned int tp;
    ErrnoBlocco *b;
    int          i;

    TP_LEGGI(tp);
    if (tp == 0) return;
    for (b = &g_errno_posti; b; b = b->succ)
        for (i = 0; i < ERRNO_POSTI; i++)
            if ((unsigned int)b->p[i].tp == tp) {
                b->p[i].valore = 0;
                b->p[i].tp     = 0;
                return;
            }
}

FILE  **__stdin_dove(void)   { return &stdin; }
FILE  **__stdout_dove(void)  { return &stdout; }
FILE  **__stderr_dove(void)  { return &stderr; }
char ***__environ_dove(void) { return &environ; }

/* =============================================================================
 * I DISTRUTTORI GLOBALI SONO DEL PROGRAMMA, NON DELLA LIBRERIA
 *
 * ! _libc_distruttori() percorre __fini_array, che e' un vettore del BINARIO
 * in cui si trova. Dentro la libc condivisa percorrerebbe quello della
 * LIBRERIA — vuoto — e i distruttori degli oggetti globali del programma non
 * girerebbero mai. Il programma registra il suo, e exit() chiama quello.
 *
 * Collegando staticamente non si registra niente e si chiama quello locale,
 * che e' lo stesso: il comportamento di sempre.
 * ============================================================================= */
void __libc_distruttori_registra(void (*f)(void))
{
    g_distruttori_prog = f;
}


/* Copia di environ in heap: nasce alla prima modifica. */
static char **g_env_mio  = NULL;
static int    g_env_n    = 0;    /* voci usate, escluso il NULL finale */
static int    g_env_max  = 0;

/* ! THE ENVIRONMENT FROM SEVERAL THREADS (voce 180 E): putenv, setenv and
 * unsetenv change it under g_env_m (fork takes it too); getenv reads without
 * it, as glibc's, so it must never find freed memory: the table grows into a
 * new one and the old one is NOT freed (a thread may be walking it), and no
 * string is ever freed (a pointer getenv gave stays good). The doubling keeps
 * what is left behind smaller than the live table. */
static volatile int g_env_m = 0;

static int env_lunghezza_nome(const char *voce)
{
    int i = 0;
    while (voce[i] && voce[i] != '=') i++;
    return i;
}

/* Vero se `voce` e' della forma "nome=..." per questo nome. */
static int env_combacia(const char *voce, const char *nome, int len_nome)
{
    int i;
    if (env_lunghezza_nome(voce) != len_nome) return 0;
    for (i = 0; i < len_nome; i++)
        if (voce[i] != nome[i]) return 0;
    return 1;
}

/* Porta l'ambiente in heap, una volta sola. Ritorna 0, o -1 se manca
 * memoria — nel qual caso l'ambiente resta quello di partenza, in sola
 * lettura, che e' meglio di un ambiente a meta'. */
static int env_prendi_possesso(void)
{
    int n = 0, i;

    if (g_env_mio != NULL) return 0;

    if (environ != NULL)
        while (environ[n] != NULL) n++;

    g_env_max = n + 8;
    g_env_mio = (char **)malloc((size_t)(g_env_max + 1) * sizeof(char *));
    if (g_env_mio == NULL) { g_env_max = 0; return -1; }

    /* the strings stay where they are (the initial ones on the stack, never
     * freed): a pointer getenv already gave keeps pointing at them */
    for (i = 0; i < n; i++) g_env_mio[i] = environ[i];
    g_env_mio[n] = NULL;
    g_env_n      = n;
    environ      = g_env_mio;
    return 0;
}

/* The values of the kernel's configuration getenv falls back on (see
 * getenv_buf): one copy per name and value, kept for ever - the static buffer
 * was overwritten by the next call from any thread.
 * ! ITS OWN LOCK AND ITS OWN PAGES, NO malloc: malloc itself calls getenv
 * (EXOS_MALLOC_CONTROLLA) with the heap's lock held, and setenv holds
 * g_env_m while it mallocs - one lock for both would deadlock. Nothing is
 * called while g_env_conf_m is held but a copy; fork's child frees it. */
typedef struct EnvConf { struct EnvConf *succ; char *nome; char *valore; } EnvConf;
static EnvConf     *g_env_conf    = NULL;
static char        *g_env_arena   = NULL;   /* the page being filled */
static size_t       g_env_arena_l = 0;      /* bytes left in it */
static volatile int g_env_conf_m  = 0;

static char *env_conf(const char *nome)
{
    char     val[sizeof(getenv_buf)];
    EnvConf *c;
    size_t   ln, lv, serve;

    if (getconf(nome, val, sizeof(val)) < 0) return NULL;
    val[sizeof(val) - 1] = '\0';
    ln    = strlen(nome) + 1;
    lv    = strlen(val) + 1;
    serve = (sizeof(EnvConf) + ln + lv + 7) & ~(size_t)7;
    mutex_prendi(&g_env_conf_m);
    for (c = g_env_conf; c; c = c->succ)
        if (strcmp(c->nome, nome) == 0 && strcmp(c->valore, val) == 0) break;
    if (c == NULL) {
        if (serve > g_env_arena_l) {
            size_t pag = (serve + 4095) & ~(size_t)4095;
            char  *n   = (char *)pagine_tabella(pag);

            if (n) { g_env_arena = n; g_env_arena_l = pag; }
        }
        if (serve <= g_env_arena_l) {
            c = (EnvConf *)g_env_arena;
            c->nome   = g_env_arena + sizeof(EnvConf);
            c->valore = c->nome + ln;
            memcpy(c->nome, nome, ln);
            memcpy(c->valore, val, lv);
            g_env_arena   += serve;
            g_env_arena_l -= serve;
            c->succ    = g_env_conf;
            g_env_conf = c;             /* linked whole: a reader sees all of it */
        }
    }
    mutex_lascia(&g_env_conf_m);
    if (c) return c->valore;
    /* no memory: the old way, good until the next call */
    memcpy(getenv_buf, val, sizeof(val));
    return getenv_buf;
}

char *getenv(const char *nome)
{
    int len;

    if (nome == NULL || *nome == '\0') return NULL;

    len = (int)strlen(nome);
    if (environ != NULL) {
        int i;
        for (i = 0; environ[i] != NULL; i++)
            if (env_combacia(environ[i], nome, len))
                return environ[i] + len + 1;
    }

    /* Ripiego sulla configurazione del kernel: vedi sopra. */
    return env_conf(nome);
}

/* putenv with g_env_m held; sovrascrivi 0 leaves a name already there. */
static int env_metti(char *voce, int len, int sovrascrivi)
{
    int i;

    if (env_prendi_possesso() != 0) return -1;
    for (i = 0; i < g_env_n; i++) {
        if (env_combacia(g_env_mio[i], voce, len)) {
            if (sovrascrivi) g_env_mio[i] = voce;
            return sovrascrivi ? 0 : 1;
        }
    }

    if (g_env_n + 1 >= g_env_max) {
        int    nuovo_max = g_env_max * 2 + 8;
        char **nuovo = (char **)malloc((size_t)(nuovo_max + 1) * sizeof(char *));

        if (nuovo == NULL) return -1;
        memcpy(nuovo, g_env_mio, (size_t)(g_env_n + 1) * sizeof(char *));
        g_env_mio = nuovo;              /* the old table is not freed: above */
        g_env_max = nuovo_max;
    }

    g_env_mio[g_env_n + 1] = NULL;      /* the end first: a reader never runs off */
    g_env_mio[g_env_n]     = voce;
    g_env_n++;
    environ = g_env_mio;
    return 0;
}

/* La voce passata a putenv() diventa parte dell'ambiente COM'E', senza
 * copia: e' il contratto di POSIX, e chi passa un buffer che poi
 * riutilizza si trova l'ambiente cambiato sotto. setenv() invece copia. */
int putenv(char *voce)
{
    int len, r;

    if (voce == NULL) return -1;
    len = env_lunghezza_nome(voce);
    if (len == 0 || voce[len] != '=') return -1;
    mutex_prendi(&g_env_m);
    r = env_metti(voce, len, 1);
    mutex_lascia(&g_env_m);
    return r;
}

int setenv(const char *nome, const char *valore, int sovrascrivi)
{
    char *voce;
    size_t ln, lv;
    int    r;

    if (nome == NULL || *nome == '\0' || valore == NULL) return -1;
    if (env_lunghezza_nome(nome) != (int)strlen(nome)) return -1;  /* '=' nel nome */

    if (!sovrascrivi && getenv(nome) != NULL) return 0;

    ln = strlen(nome);
    lv = strlen(valore);
    voce = (char *)malloc(ln + lv + 2);
    if (voce == NULL) return -1;

    memcpy(voce, nome, ln);
    voce[ln] = '=';
    memcpy(voce + ln + 1, valore, lv);
    voce[ln + lv + 1] = '\0';

    /* the check again under the lock: another thread may have set it */
    mutex_prendi(&g_env_m);
    r = env_metti(voce, (int)ln, sovrascrivi);
    mutex_lascia(&g_env_m);
    if (r != 0) free(voce);             /* never seen by anybody */
    return r < 0 ? -1 : 0;
}

int unsetenv(const char *nome)
{
    int len, i;

    if (nome == NULL || *nome == '\0') return -1;
    mutex_prendi(&g_env_m);
    if (env_prendi_possesso() != 0) { mutex_lascia(&g_env_m); return -1; }

    len = (int)strlen(nome);
    for (i = 0; i < g_env_n; ) {
        /* every copy of the name (putenv on environ's own table may leave
         * two), the string not freed: a getenv pointer may be on it */
        if (env_combacia(g_env_mio[i], nome, len)) {
            int j;
            for (j = i; j < g_env_n; j++) g_env_mio[j] = g_env_mio[j + 1];
            g_env_n--;
        } else i++;
    }
    mutex_lascia(&g_env_m);
    return 0;
}

int osversion(char *buf, size_t size)
{
    return (int)_syscall2(SYS_VERSION, (uintptr_t)buf, (uint32_t)size);
}

int verboseboot(void)
{
    char val[8];

    /* Default "parla": se la chiave manca o la lettura fallisce, meglio
     * un programma rumoroso di uno che tace per un errore. */
    if (getconf("verboseboot", val, sizeof(val)) < 0) return 1;
    return val[0] != '0';
}

/* =============================================================================
 * POSIZIONAMENTO E INFORMAZIONI SUI FILE
 *
 * Le syscall c'erano gia' (SYS_LSEEK 19, SYS_STAT 106) ma la libc non le
 * esponeva, e fino ad agosto 2026 il kernel rispondeva ENOSYS a entrambe
 * nei casi che contano: SEEK_END non sapeva quanto fosse lungo il file e
 * stat() non era mai stata scritta. Senza quelle due, nessun FILE* puo'
 * offrire ftell()/fseek() sulla fine — cioe' il modo con cui ogni
 * programma misura un file prima di leggerlo.
 * ============================================================================= */

/* sbrk — sposta la cima dell'heap e ritorna la posizione VECCHIA.
 *
 * L'allocatore la usa gia' internamente; esporla serve a chi porta una
 * libreria scritta per un altro sistema (newlib e picolibc chiedono
 * esattamente questa funzione, e nient'altro, per far funzionare il
 * proprio malloc) e a chi vuole misurare quanto heap sta consumando. */
void *sbrk(int incr)
{
    int32_t r = _syscall1(SYS_SBRK, (uint32_t)incr);
    /* Oltre i 2 GB l'indirizzo e' negativo come int: errore e' -4095..-1. */
    if (r == 0 || (uint32_t)r >= 0xFFFFF001u) {
        errno = (r != 0) ? -r : 12 /* ENOMEM */;
        return (void *)-1;
    }
    return (void *)(uintptr_t)(uint32_t)r;      /* non il segno: sopra i 2 GB r e' negativo */
}

long lseek(int fd, long offset, int whence)
{
    if (E_PRESA(fd)) { errno = 29; return -1; }   /* ESPIPE: un socket non ha posizione */
    if (FUORI_32(offset)) { errno = EOVERFLOW; return -1; }
    int32_t r = _syscall3(SYS_LSEEK, (uint32_t)fd, (uint32_t)offset,
                          (uint32_t)whence);
    if (r < 0) { errno = -r; return -1; }
    return (long)r;
}

int statraw(const char *path, Stat *st)
{
    int32_t r = _syscall2(SYS_STAT, (uintptr_t)path, (uintptr_t)st);
    if (r < 0) errno = -r;
    return (int)r;
}

/* =============================================================================
 * stat / fstat nella forma POSIX
 *
 * Dalla 0.339 il kernel da' gia' modo, proprietario, collegamenti e tempi
 * Unix (la data FAT la converte il VFS, unix_da_fat in kernel/fs/vfs.c):
 * qui si copiano i campi nella forma che si aspetta il codice di terzi.
 * ============================================================================= */
static void stat_da_grezzo(const Stat *g, struct stat *st)
{
    /* (0.339) tutto dal kernel: fino alla 0.338 la Stat aveva solo misura,
     * identita', attributi FAT e una data FAT, e qui si inventavano
     * st_mode, st_nlink, st_uid e st_gid. */
    memset(st, 0, sizeof(*st));
    /* st_dev resta 0: il volume e' gia' dentro st_ident (stat_interno in
     * kernel/fs/vfs.c), quindi st_ino da solo distingue due file. */
    st->st_ino     = g->st_ident;
    st->st_mode    = (mode_t)g->st_mode;
    st->st_nlink   = (nlink_t)g->st_nlink;
    st->st_uid     = (uid_t)g->st_uid;
    st->st_gid     = (gid_t)g->st_gid;
    st->st_size    = (off_t)g->st_size;
    /* 512: il settore, l'unita' vera di tutti i filesystem di EX-OS */
    st->st_blksize = 512;
    st->st_blocks  = (blkcnt_t)((g->st_size + 511u) / 512u);
    st->st_mtime   = (time_t)g->st_mtime;
    st->st_atime   = (time_t)g->st_atime;
    st->st_ctime   = (time_t)g->st_ctime;
    st->st_rdev    = (g->st_attr & 0x40) ? (dev_t)g->st_ident : 0;
    st->st_atim.tv_sec = st->st_atime;      /* tv_nsec 0, from the memset */
    st->st_mtim.tv_sec = st->st_mtime;
    st->st_ctim.tv_sec = st->st_ctime;
}

/* (kernel 0.395, D57) the struct stat straight from the kernel, into the
 * caller's buffer: the size says the layout. -38 = an older kernel, then
 * SYS_STAT and stat_da_grezzo as before. */
static int stat_kernel(int dirfd, const char *path, void *st, int flag, unsigned int dim)
{
    return (int)_syscall5(SYS_STATAT, (uintptr_t)(long)dirfd, (uintptr_t)path,
                          (uintptr_t)st, (uintptr_t)(unsigned int)flag, dim);
}

int stat(const char *path, struct stat *st)
{
    Stat g;
    int  r;

    /* ! -1 E errno, COME VUOLE POSIX (29 settembre 2026). Rendeva -errno —
     * -2 per un file che non c'e' — la convenzione vecchia che fstat aveva
     * gia' lasciato ad agosto. Chi controllava `< 0` non se ne accorgeva; la
     * std di Rust guarda `== -1`, e per lei ogni percorso esisteva:
     * fs::metadata di un file cancellato rispondeva Ok, create_dir_all non
     * creava niente. statraw imposta gia' errno. */
    if (st == NULL) { errno = EFAULT; return -1; }
    r = stat_kernel(-100, path, st, 0, sizeof(*st));
    if (r != -38) {
        if (r < 0) { errno = -r; return -1; }
        return 0;
    }

    r = statraw(path, &g);
    if (r < 0) return -1;

    stat_da_grezzo(&g, st);
    return 0;
}

/* SYMBOLIC LINKS (kernel 0.382, voce 144 - the user's choice: real links).
 * Until 0.381 lstat was stat, because no link existed; now ext2/ext4 have
 * them and lstat says S_IFLNK for the link itself. A kernel before 0.382
 * answers ENOSYS: then it is stat again, as it was. */
#define SYS_COLLEGAMENTO 296
#define COLL_READLINK    0
#define COLL_SYMLINK     1
#define COLL_LINK        2
#define COLL_LSTAT       3

int lstat(const char *path, struct stat *st)
{
    Stat    g;
    int32_t r;

    if (st == NULL) { errno = EFAULT; return -1; }
    r = stat_kernel(-100, path, st, 0x100 /* AT_SYMLINK_NOFOLLOW */, sizeof(*st));
    if (r != -38) {
        if (r < 0) { errno = -r; return -1; }
        return 0;
    }
    r = _syscall3(SYS_COLLEGAMENTO, COLL_LSTAT, (uintptr_t)path, (uintptr_t)&g);
    if (r == -38) return stat(path, st);
    if (r < 0) { errno = -r; return -1; }
    stat_da_grezzo(&g, st);
    return 0;
}

int fstat(int fd, struct stat *st)
{
    long dim;

    /* ! ERA `return -14`, cioe' -EFAULT: l'ultima funzione POSIX rimasta
     * con la convenzione vecchia, sfuggita alla conversione di agosto 2026
     * perche' non passa da err_posix(). Vedi il commento su errno in testa
     * al file per cosa e' costato altrove. `fsize` invece rendeva gia' -1,
     * quindi il ramo sotto era corretto per caso. */
    if (st == NULL) { errno = EFAULT; return -1; }

#ifndef EXOS_LIBC_SO
    if (E_SHMFD(fd) && g_shm_fstat) return g_shm_fstat(fd, st);
#endif
    if (E_PRESA(fd)) {                            /* un socket: tipo e basta */
        if (fcntl(fd, 1 /* F_GETFD */) < 0) return -1;
        memset(st, 0, sizeof(*st));
        st->st_mode    = 0140000u | 0666u;        /* S_IFSOCK */
        st->st_nlink   = 1;
        st->st_blksize = 512;
        return 0;
    }

    /* Un file: lo dice il kernel (SYS_FSTAT, dal 0.228), con la stessa
     * identita' e la stessa data che stat() da' per il suo percorso.
     *
     * ! PRIMA st_ino QUI VALEVA 0, «perche' un descrittore non porta con se'
     * il percorso». SQLite prende l'identita' con fstat all'apertura e prima
     * di ogni scrittura la confronta con stat sul percorso: 0 contro un
     * numero vero voleva dire «il file e' stato spostato», e rifiutava di
     * scriverci — il database delle chiavi di NSS restava senza password.
     * Vedi sys_fstat in kernel/syscall/syscall_impl.c. */
    /* (0.395) the kernel writes the struct itself; on any error the old
     * way below, which knows the console of an older kernel */
    if (stat_kernel(fd, "", st, 0x1000 /* AT_EMPTY_PATH */, sizeof(*st)) == 0) return 0;
    {
        Stat g;

        if (_syscall2(SYS_FSTAT, (uint32_t)fd, (uintptr_t)&g) == 0) {
            stat_da_grezzo(&g, st);
            return 0;
        }
    }

    /* ! THE CONSOLE IS A TERMINAL (1 December 2026, CPython): SYS_FSTAT
     * answers ENOSYS for fds 0-2 on the console, and lseek fails there too,
     * so fstat(1) gave -1. CPython checks fds 0-2 with fstat at start and,
     * seeing them "closed", set sys.stdout and sys.stderr to None: print and
     * tracebacks went nowhere, without a word. A terminal is a character
     * device, as /dev/tty and a pty are for the kernel (stat_dispositivo);
     * TIOCGWINSZ is the same question isatty asks. */
    {
        unsigned short ws[4];
        int            e = errno;

        if (ioctl(fd, 0x5413 /* TIOCGWINSZ */, ws) == 0) {
            memset(st, 0, sizeof(*st));
            st->st_ino     = 0xFFF00002u;         /* the console, apart from /dev/ptmx (1) */
            st->st_mode    = S_IFCHR | 0620u;
            st->st_nlink   = 1;
            st->st_blksize = 1024;
            return 0;
        }
        errno = e;
    }

    dim = fsize(fd);
    if (dim < 0) return -1;
    memset(st, 0, sizeof(*st));

    /* Il resto (console, pipe, un kernel piu' vecchio del 0.228) e' quello
     * che si puo' dire di un descrittore senza SYS_FSTAT: la dimensione e'
     * vera, il tipo e' un'ipotesi ragionevole, identita' e tempi non ci
     * sono. */
    st->st_dev   = 0;
    st->st_ino   = 0;
    st->st_mode  = S_IFREG | 0644u;
    st->st_nlink = 1;
    st->st_uid   = 0;
    st->st_gid   = 0;
    st->st_size  = (off_t)dim;
    st->st_blksize = 512;
    st->st_blocks  = (blkcnt_t)((dim + 511) / 512);
    st->st_atime = 0;
    st->st_mtime = 0;
    st->st_ctime = 0;
    st->st_rdev  = 0;
    return 0;
}

/* fstat() non ha una syscall propria, e non serve: la dimensione di un
 * file aperto si ottiene posizionandosi alla fine e tornando indietro.
 * Aggiungere un numero di syscall per una cosa che si compone di due
 * esistenti avrebbe allargato l'ABI senza aggiungere informazione. */
long fsize(int fd)
{
    long ora = lseek(fd, 0, SEEK_CUR);
    long fine;

    if (ora < 0) return -1;
    fine = lseek(fd, 0, SEEK_END);
    if (fine < 0) return -1;

    if (lseek(fd, ora, SEEK_SET) < 0) return -1;
    return fine;
}

/* =============================================================================
 * setjmp / longjmp
 *
 * Sono in assembly perche' NON si possono scrivere in C: salvare e
 * ripristinare esattamente i registri che la convenzione di chiamata
 * dichiara conservati (ebx, esi, edi, ebp, esp e l'indirizzo di ritorno)
 * e' proprio cio' che il compilatore ha il permesso di riorganizzare.
 *
 * Servono a qualunque compilatore o interprete per uscire da una
 * ricorsione profonda quando trova un errore, senza far tornare a mano
 * ogni livello. Sono la ragione per cui questa coppia sta qui prima ancora
 * che TCC arrivi: e' il pezzo che non si puo' aggirare scrivendo il
 * programma "meglio".
 *
 * ! Non salvano la maschera dei segnali perche' EX-OS non ha segnali, e
 * non salvano lo stato della FPU. jmp_buf e' di sei parole: chi lo
 * dichiara deve usare il tipo, non un array di interi scelto a occhio.
 * ============================================================================= */
#if defined(__x86_64__)
/* @EXOS-64: jmp_buf in RDI, il valore in ESI. Si salvano i registri che una
 * funzione deve ritrovare (RBX, RBP, R12..R15), la pila e il ritorno. */
__asm__(
".text\n"
".globl setjmp\n"
".type setjmp, @function\n"
"setjmp:\n"
"    movq %rbx,  0(%rdi)\n"
"    movq %rbp,  8(%rdi)\n"
"    movq %r12, 16(%rdi)\n"
"    movq %r13, 24(%rdi)\n"
"    movq %r14, 32(%rdi)\n"
"    movq %r15, 40(%rdi)\n"
"    leaq 8(%rsp), %rax\n"      /* rsp come sara' DOPO il ret */
"    movq %rax, 48(%rdi)\n"
"    movq 0(%rsp), %rax\n"      /* indirizzo di ritorno */
"    movq %rax, 56(%rdi)\n"
"    xorl %eax, %eax\n"
"    ret\n"
".globl longjmp\n"
".type longjmp, @function\n"
"longjmp:\n"
"    movl %esi, %eax\n"
"    testl %eax, %eax\n"
"    jnz 1f\n"
"    movl $1, %eax\n"           /* longjmp(buf,0) deve valere 1 */
"1:\n"
"    movq  0(%rdi), %rbx\n"
"    movq  8(%rdi), %rbp\n"
"    movq 16(%rdi), %r12\n"
"    movq 24(%rdi), %r13\n"
"    movq 32(%rdi), %r14\n"
"    movq 40(%rdi), %r15\n"
"    movq 48(%rdi), %rsp\n"
"    jmp *56(%rdi)\n"
);
#else
__asm__(
".text\n"
".globl setjmp\n"
".type setjmp, @function\n"
"setjmp:\n"
"    movl 4(%esp), %eax\n"      /* jmp_buf */
"    movl %ebx,  0(%eax)\n"
"    movl %esi,  4(%eax)\n"
"    movl %edi,  8(%eax)\n"
"    movl %ebp, 12(%eax)\n"
"    leal 4(%esp), %ecx\n"      /* esp come sara' DOPO il ret */
"    movl %ecx, 16(%eax)\n"
"    movl 0(%esp), %ecx\n"      /* indirizzo di ritorno */
"    movl %ecx, 20(%eax)\n"
"    xorl %eax, %eax\n"         /* la prima volta si ritorna 0 */
"    ret\n"
".globl longjmp\n"
".type longjmp, @function\n"
"longjmp:\n"
"    movl 4(%esp), %edx\n"      /* jmp_buf */
"    movl 8(%esp), %eax\n"      /* valore da restituire */
"    testl %eax, %eax\n"
"    jnz 1f\n"
"    movl $1, %eax\n"           /* longjmp(buf,0) deve valere 1 */
"1:\n"
"    movl  0(%edx), %ebx\n"
"    movl  4(%edx), %esi\n"
"    movl  8(%edx), %edi\n"
"    movl 12(%edx), %ebp\n"
"    movl 16(%edx), %esp\n"
"    movl 20(%edx), %ecx\n"
"    jmp *%ecx\n"
);
#endif

/* =============================================================================
 * ctype — classificazione dei caratteri
 *
 * Funzioni e non tabella: una tabella da 256 byte costerebbe piu' di
 * questi confronti in ogni binario che ne usa una sola. Valgono per l'ASCII
 * a sette bit; EX-OS non ha locale e i byte oltre 127 dipendono dalla code
 * page della console, quindi dichiararli "lettere" sarebbe una scelta
 * arbitraria travestita da informazione.
 * ============================================================================= */
int isdigit(int c)  { return c >= '0' && c <= '9'; }
int isxdigit(int c) { return isdigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
int islower(int c)  { return c >= 'a' && c <= 'z'; }
int isupper(int c)  { return c >= 'A' && c <= 'Z'; }
int isalpha(int c)  { return islower(c) || isupper(c); }
int isalnum(int c)  { return isalpha(c) || isdigit(c); }
int isspace(int c)  { return c == ' ' || (c >= '\t' && c <= '\r'); }
int isprint(int c)  { return c >= 32 && c < 127; }

/* isascii e toascii non sono del C standard — sono di POSIX, e da POSIX
 * 2008 sono pure deprecate — ma il codice di terzi le chiama lo stesso:
 * la printf di GMP le usa per decidere se un carattere si puo' stampare.
 * Nella locale "C", l'unica che EX-OS ha, "ASCII" e "sotto il 128" sono
 * la stessa cosa. isblank invece e' del C99 e mancava per svista. */
int isascii(int c) { return (unsigned)c < 128; }
int toascii(int c) { return c & 0x7F; }
int isblank(int c) { return c == ' ' || c == '\t'; }
int isgraph(int c)  { return c > 32 && c < 127; }
int ispunct(int c)  { return isgraph(c) && !isalnum(c); }
int iscntrl(int c)  { return (c >= 0 && c < 32) || c == 127; }
int tolower(int c)  { return isupper(c) ? c - 'A' + 'a' : c; }
int toupper(int c)  { return islower(c) ? c - 'a' + 'A' : c; }

/* =============================================================================
 * Stringhe — il resto di <string.h>
 * ============================================================================= */

char *strncat(char *dst, const char *src, size_t n)
{
    char *d = dst;
    while (*d) d++;
    while (n-- > 0 && *src) *d++ = *src++;
    *d = '\0';
    return dst;
}

void *memchr(const void *s, int c, size_t n)
{
    const uint8_t *p = (const uint8_t *)s;
    while (n--) {
        if (*p == (uint8_t)c) return (void *)p;
        p++;
    }
    return NULL;
}

/* strcasestr (GNU and the BSDs; D58, alsa-lib's UCM): strstr ignoring the
 * case of ASCII letters, as glibc in the C locale */
char *strcasestr(const char *fieno, const char *ago)
{
    size_t n = strlen(ago);

    if (n == 0) return (char *)fieno;
    for (; *fieno; fieno++)
        if (strncasecmp(fieno, ago, n) == 0) return (char *)fieno;
    return NULL;
}

char *strstr(const char *fieno, const char *ago)
{
    size_t n;

    if (ago[0] == '\0') return (char *)fieno;

    n = strlen(ago);
    for (; *fieno; fieno++) {
        if (strncmp(fieno, ago, n) == 0) return (char *)fieno;
    }
    return NULL;
}

char *strdup(const char *s)
{
    size_t n;
    char  *p;

    if (s == NULL) return NULL;
    n = strlen(s) + 1u;
    p = (char *)malloc(n);
    if (p) memcpy(p, s, n);
    return p;
}

size_t strspn(const char *s, const char *accetta)
{
    size_t n = 0;
    while (s[n] && strchr(accetta, s[n]) != NULL) n++;
    return n;
}

size_t strcspn(const char *s, const char *rifiuta)
{
    size_t n = 0;
    while (s[n] && strchr(rifiuta, s[n]) == NULL) n++;
    return n;
}

/* strtok mantiene uno stato fra una chiamata e l'altra: e' l'interfaccia
 * del C standard, con il difetto del C standard — una sola scansione per
 * volta in tutto il programma. */
static char *strtok_stato = NULL;

char *strtok(char *s, const char *sep)
{
    char *inizio;

    if (s == NULL) s = strtok_stato;
    if (s == NULL) return NULL;

    s += strspn(s, sep);
    if (*s == '\0') { strtok_stato = NULL; return NULL; }

    inizio = s;
    s += strcspn(s, sep);
    if (*s != '\0') { *s = '\0'; strtok_stato = s + 1; }
    else            { strtok_stato = NULL; }

    return inizio;
}

/* strtok with the state in the caller's hands (POSIX), for code that splits
 * two strings at once or runs in threads. Added on 27 September 2026 for the
 * BASIC interpreter (@RUNBAS): without it the compiler assumed an int, and
 * a pointer cut to an int is a crash waiting for the right address. */
char *strtok_r(char *s, const char *sep, char **stato)
{
    char *inizio;

    if (s == NULL) s = *stato;
    if (s == NULL) return NULL;

    s += strspn(s, sep);
    if (*s == '\0') { *stato = NULL; return NULL; }

    inizio = s;
    s += strcspn(s, sep);
    if (*s != '\0') { *s = '\0'; *stato = s + 1; }
    else            { *stato = NULL; }

    return inizio;
}

/* =============================================================================
 * Conversioni numeriche
 *
 * strtol e strtoul fanno cio' che atoi() non sa fare e che serve a
 * chiunque legga un file di testo: dire DOVE si sono fermate (`fine`) e
 * riconoscere la base da sole (0x -> 16, 0 -> 8) quando base vale 0.
 * ============================================================================= */

static int cifra_valore(int c)
{
    if (isdigit(c)) return c - '0';
    if (islower(c)) return c - 'a' + 10;
    if (isupper(c)) return c - 'A' + 10;
    return -1;
}

/* Il convertitore vero e' a 64 bit e le tre versioni piu' strette gli
 * girano intorno. Non e' generalita' gratuita: TCC chiede strtoull per
 * leggere le costanti intere dei sorgenti che compila, e tenere due
 * copie della stessa scansione — una a 32 bit e una a 64 — vuol dire due
 * posti dove sbagliare il riconoscimento della base. */
unsigned long long strtoull(const char *s, char **fine, int base)
{
    unsigned long long v = 0;
    int           neg = 0, cifre = 0;
    const char   *p = s;

    while (isspace((unsigned char)*p)) p++;

    if (*p == '+' || *p == '-') { neg = (*p == '-'); p++; }

    if ((base == 0 || base == 16) && p[0] == '0' &&
        (p[1] == 'x' || p[1] == 'X') && cifra_valore((unsigned char)p[2]) >= 0 &&
        cifra_valore((unsigned char)p[2]) < 16) {
        p += 2; base = 16;
    } else if (base == 0 && p[0] == '0') {
        base = 8;
    } else if (base == 0) {
        base = 10;
    }

    for (;;) {
        int c = cifra_valore((unsigned char)*p);
        if (c < 0 || c >= base) break;
        v = v * (unsigned long long)base + (unsigned long long)c;
        p++; cifre++;
    }

    /* Nessuna cifra: la conversione non e' avvenuta, e `fine` deve
     * riportare il punto di PARTENZA. Chi controlla `fine == s` e' l'unico
     * modo di distinguere "zero" da "non era un numero". */
    if (fine) *fine = (char *)(cifre ? p : s);

    return neg ? (unsigned long long)(-(long long)v) : v;
}

long long strtoll(const char *s, char **fine, int base)
{
    return (long long)strtoull(s, fine, base);
}

unsigned long strtoul(const char *s, char **fine, int base)
{
    return (unsigned long)strtoull(s, fine, base);
}

long strtol(const char *s, char **fine, int base)
{
    return (long)strtoull(s, fine, base);
}

long atol(const char *s) { return strtol(s, NULL, 10); }
int  abs(int v)          { return (v < 0) ? -v : v; }
long labs(long v)        { return (v < 0) ? -v : v; }

/* =============================================================================
 * div, ldiv — quoziente e resto insieme
 *
 * ! IL TRONCAMENTO E' VERSO LO ZERO, non verso il basso: div(-7, 2) da'
 * quot = -3 e rem = -1, non -4 e +1. E' quello che dice lo standard C dal
 * C99, ed e' anche quello che fa `idiv` dell'x86, quindi qui l'operatore
 * del C basta e non c'e' niente da correggere. Su una macchina dove non
 * fosse cosi', queste due funzioni sarebbero il posto in cui rimediare —
 * e' per questo che esistono invece di essere due divisioni scritte a
 * mano dal chiamante.
 * ============================================================================= */
div_t div(int num, int den)
{
    div_t r;
    r.quot = num / den;
    r.rem  = num % den;
    return r;
}

ldiv_t ldiv(long num, long den)
{
    ldiv_t r;
    r.quot = num / den;
    r.rem  = num % den;
    return r;
}

long long llabs(long long v) { return (v < 0) ? -v : v; }

/* =============================================================================
 * lldiv — e la divisione a 64 bit che il compilatore non puo' fare
 *
 * ! QUI NON SI PUO' SCRIVERE `num / den`. Sull'i386 una divisione fra due
 * interi a 64 bit non e' un'istruzione: il compilatore la trasforma in una
 * chiamata a `__divmoddi4` di libgcc, e i programmi di EX-OS si linkano
 * con -nostdlib e SENZA libgcc. L'errore non sarebbe a runtime, sarebbe al
 * link — «undefined reference to __divmoddi4» — su qualunque programma che
 * includa questa funzione, anche senza chiamarla mai.
 *
 * E' la stessa ragione per cui la printf ha la sua div64 (vedi piu'
 * sopra); quella pero' divide per una BASE PICCOLA e tiene il resto in 32
 * bit, quindi non serve qui. Questa e' la versione completa, a
 * spostamenti: un bit per giro, dal piu' alto.
 *
 * ! DIVISIONE PER ZERO: l'hardware solleverebbe #DE, qui non c'e' niente
 * che possa sollevare niente. Si ritorna quot = 0 e rem = num, che e' un
 * risultato falso ma prevedibile — e resta un difetto del chiamante. Non
 * si finge un errore in errno: lo standard dice che e' comportamento
 * indefinito, e inventare una convenzione che nessun altro ha renderebbe
 * il codice che ci si appoggia non portabile.
 * ============================================================================= */
static unsigned long long u64_divmod(unsigned long long n, unsigned long long d,
                                     unsigned long long *resto)
{
    unsigned long long q = 0, r = 0;
    int i;

    if (d == 0) { if (resto) *resto = n; return 0; }

    for (i = 63; i >= 0; i--) {
        r = (r << 1) | ((n >> i) & 1ull);
        if (r >= d) { r -= d; q |= (1ull << i); }
    }
    if (resto) *resto = r;
    return q;
}

/* Il valore assoluto di un long long come unsigned, senza traboccare sul
 * minimo: -LLONG_MIN non ci sta in un long long, e scriverlo cosi' e'
 * comportamento indefinito che su i386 di solito funziona — finche' un
 * giorno non funziona. */
static unsigned long long ll_assoluto(long long v)
{
    return (v < 0) ? (unsigned long long)(-(v + 1)) + 1ull
                   : (unsigned long long)v;
}

lldiv_t lldiv(long long num, long long den)
{
    lldiv_t  r;
    unsigned long long q, resto;
    int      neg_q = ((num < 0) != (den < 0));

    q = u64_divmod(ll_assoluto(num), ll_assoluto(den), &resto);

    /* ! Il troncamento e' verso lo ZERO e il resto prende il segno del
     * DIVIDENDO — non del divisore. lldiv(-9000000000, 7) da'
     * (-1285714285, -5), non (-1285714286, +2). E' cio' che dice lo
     * standard C dal C99, ed e' anche cio' che fa `idiv` dell'x86: qui va
     * riprodotto a mano perche' la divisione la stiamo facendo noi. */
    r.quot = neg_q ? -(long long)q : (long long)q;
    r.rem  = (num < 0) ? -(long long)resto : (long long)resto;
    return r;
}

long long atoll(const char *s) { return strtoll(s, NULL, 10); }

/* =============================================================================
 * La famiglia <inttypes.h>: intmax_t e' `long long` su questo bersaglio
 *
 * Sono gli stessi calcoli delle `ll*`, con i nomi che usa chi scrive
 * codice indipendente dalla larghezza dei tipi. ! imaxdiv NON puo' usare
 * l'operatore `/` per la stessa ragione di lldiv: la divisione a 64 bit
 * diventa una chiamata a libgcc, che non colleghiamo.
 * ============================================================================= */
intmax_t imaxabs(intmax_t v) { return (v < 0) ? -v : v; }

imaxdiv_t imaxdiv(intmax_t num, intmax_t den)
{
    imaxdiv_t r;
    lldiv_t   l = lldiv((long long)num, (long long)den);
    r.quot = (intmax_t)l.quot;
    r.rem  = (intmax_t)l.rem;
    return r;
}

intmax_t strtoimax(const char *s, char **fine, int base)
{
    return (intmax_t)strtoll(s, fine, base);
}

uintmax_t strtoumax(const char *s, char **fine, int base)
{
    return (uintmax_t)strtoull(s, fine, base);
}

/* =============================================================================
 * rand, srand
 *
 * Il generatore congruenziale lineare dell'esempio del K&R, con le
 * costanti di POSIX. ! NON E' CASUALE: si ripete, e da un seme noto da'
 * sempre la stessa sequenza. Va bene per mescolare o per una prova; non va
 * bene per una chiave ne' per un identificativo che qualcuno abbia
 * interesse a indovinare. Il giorno che servisse quello servira' una
 * sorgente di entropia vera, che il kernel non ha.
 *
 * Il seme parte da 1 e non dall'orologio, come dice lo standard: un
 * programma che non chiama srand deve vedere sempre la stessa sequenza,
 * o le sue prove non si ripetono.
 * ============================================================================= */
static unsigned long rand_seme = 1;

void srand(unsigned int seme) { rand_seme = seme; }

/* POSIX: the same generator kind as rand(), with the state in the caller's hands. */
int rand_r(unsigned int *seme)
{
    *seme = *seme * 1103515245u + 12345u;
    return (int)((*seme >> 16) & 0x7FFF);
}

int rand(void)
{
    rand_seme = rand_seme * 1103515245ul + 12345ul;
    /* Si scartano i bit bassi: in un LCG sono i meno casuali di tutti —
     * il bit 0 alterna e basta. */
    return (int)((rand_seme >> 16) & 0x7FFF);
}

/* =============================================================================
 * system e popen — un comando lo esegue la shell, non noi
 *
 * ! FINO AD AGOSTO 2026 system() RITORNAVA -1 CON ENOSYS, e la nota che
 * c'era qui diceva perche': /bin/sh aveva un `_start(void)`, non vedeva i
 * propri argomenti, e non c'era niente a cui passare la stringa. Adesso
 * la shell accetta `-c` (vedi bin/sh/start.S, scritto apposta), quindi si
 * puo' fare la cosa giusta.
 *
 * ! E LA COSA GIUSTA E' PASSARE DALLA SHELL, non spezzare il comando qui.
 * Una stringa di comando puo' contenere virgolette, redirezioni, pipe e
 * variabili: chi sa interpretarle e' la shell, e ne abbiamo una. Una
 * seconda mezza implementazione dentro la libc divergerebbe dalla prima
 * il giorno stesso, e la differenza si vedrebbe come un comando che
 * funziona dal prompt e non da un programma.
 *
 * Il codice di uscita e' quello del comando: la shell lo riporta con
 * `sh_exit(g_ultimo_stato)`, e 127 vuol dire «non trovato», come
 * dappertutto.
 * ============================================================================= */

#define SHELL_PERCORSO "/bin/sh"

/* (D44) system and pclose twice: the old symbols give the old status, the
 * new ones (__exos_system_u, __exos_pclose_u: libc.h) the status as Unix */
static int sistema(const char *comando, int (*attendi)(int, int *, int))
{
    char *argv[4];
    int   pid, stato;

    /* system(NULL) chiede «esiste un interprete?». Adesso la risposta e'
     * si', e va data guardando se il file c'e' davvero: su un sistema
     * avviato da un supporto senza /bin/sh sarebbe no. */
    if (comando == NULL) return (access(SHELL_PERCORSO, X_OK) == 0);

    argv[0] = (char *)SHELL_PERCORSO;
    argv[1] = (char *)"-c";
    argv[2] = (char *)comando;
    argv[3] = NULL;

    pid = spawn(SHELL_PERCORSO, argv);
    /* spawn() ha gia' messo il codice in errno e reso -1: qui non c'e'
     * piu' niente da tradurre. */
    if (pid < 0) return -1;

    if (attendi(pid, &stato, 0) < 0) return -1;
    return stato;
}
int system(const char *comando)          { return sistema(comando, waitpid); }
int __exos_system_u(const char *comando) { return sistema(comando, __exos_waitpid_u); }

/* -----------------------------------------------------------------------------
 * popen / pclose
 *
 * ! UNA SOLA DIREZIONE PER VOLTA, e "r+" non esiste: servirebbero due
 * pipe e un processo che non si blocchi a riempirne una mentre l'altro
 * aspetta sull'altra. E' un problema vero (lo stallo classico delle
 * coprocessi), non una svista: chi ne ha bisogno usi pipe() e spawn_ex()
 * e decida lui l'ordine delle letture.
 *
 * ! IL PADRE CHIUDE SUBITO L'ESTREMITA' CHE HA PASSATO AL FIGLIO. Se non
 * lo facesse, la pipe conterebbe ancora uno scrittore vivo — lui — e la
 * lettura non vedrebbe mai la fine dei dati: aspetterebbe per sempre byte
 * che nessuno scrivera'. E' l'errore classico con le pipe, ed e' scritto
 * anche in testa a pipe() in lib/include/libc.h.
 * --------------------------------------------------------------------------- */

/* Il PID del figlio di ogni popen(): pclose() deve sapere chi aspettare, e
 * FILE non ha un posto dove tenerlo.
 * ! A LIST THAT GROWS, KEYED BY THE FILE (voce 180 L): it was a table of 32
 * by descriptor, from when the kernel had 32 descriptors - a popen on fd 32
 * or more lost its pid, pclose said ECHILD and the child stayed a zombie.
 * Under a lock: threads popen too. A child of fork keeps the parent's list,
 * as glibc's (its pclose of an inherited stream waits for nobody's child). */
typedef struct { FILE *f; int pid; } TuboVoce;
static TuboVoce     *g_tubi;
static int           g_tubi_n, g_tubi_posti;
static volatile int  g_tubi_m;

static int tubo_metti(FILE *f, int pid)
{
    int r = 0;

    mutex_prendi(&g_tubi_m);
    if (g_tubi_n == g_tubi_posti) {
        int       posti = g_tubi_posti ? g_tubi_posti * 2 : 16;
        TuboVoce *n = (TuboVoce *)realloc(g_tubi, (size_t)posti * sizeof(TuboVoce));

        if (n == NULL) r = -1;
        else { g_tubi = n; g_tubi_posti = posti; }
    }
    if (r == 0) { g_tubi[g_tubi_n].f = f; g_tubi[g_tubi_n].pid = pid; g_tubi_n++; }
    mutex_lascia(&g_tubi_m);
    return r;
}

static int tubo_togli(FILE *f)
{
    int i, pid = 0;

    mutex_prendi(&g_tubi_m);
    for (i = 0; i < g_tubi_n; i++)
        if (g_tubi[i].f == f) {
            pid = g_tubi[i].pid;
            g_tubi[i] = g_tubi[--g_tubi_n];
            break;
        }
    mutex_lascia(&g_tubi_m);
    return pid;
}

FILE *popen(const char *comando, const char *modo)
{
    char       *argv[4];
    SpawnRedir  redir;
    int         p[2], pid, fd_mio, fd_suo;
    int         lettura;
    FILE       *f;

    if (comando == NULL || modo == NULL) { errno = EINVAL; return NULL; }

    if      (modo[0] == 'r') lettura = 1;
    else if (modo[0] == 'w') lettura = 0;
    else                     { errno = EINVAL; return NULL; }

    if (pipe(p) != 0) return NULL;

    if (lettura) {
        fd_mio = p[0];              /* noi leggiamo cio' che il figlio stampa */
        fd_suo = p[1];
        redir.fd = 1;               /* il suo stdout */
    } else {
        fd_mio = p[1];              /* noi scriviamo, lui legge */
        fd_suo = p[0];
        redir.fd = 0;               /* il suo stdin */
    }
    redir.flags    = 0;
    redir.percorso = NULL;          /* NULL = passa un descrittore gia' aperto */
    redir.fd_padre = fd_suo;

    argv[0] = (char *)SHELL_PERCORSO;
    argv[1] = (char *)"-c";
    argv[2] = (char *)comando;
    argv[3] = NULL;

    pid = spawn_ex(SHELL_PERCORSO, argv, NULL, &redir, 1);

    /* Subito, sia se e' andata sia se no: vedi il ! qui sopra. */
    close(fd_suo);

    if (pid < 0) { int e = errno; close(fd_mio); errno = e; return NULL; }

    f = fdopen(fd_mio, lettura ? "r" : "w");
    if (f == NULL) { close(fd_mio); return NULL; }

    if (tubo_metti(f, pid) != 0) {
        /* no memory to remember it: closed first, so the child cannot hang
         * on a full pipe, then waited for - never a zombie left behind */
        int st;

        fclose(f);
        waitpid(pid, &st, 0);
        errno = ENOMEM;
        return NULL;
    }
    return f;
}

static int chiudi_tubo(FILE *f, int (*attendi)(int, int *, int))
{
    int pid, stato;

    if (f == NULL) { errno = EINVAL; return -1; }

    pid = tubo_togli(f);

    /* ! PRIMA SI CHIUDE, POI SI ASPETTA. Al contrario, un figlio che
     * scrive piu' di quanto sta nella pipe resterebbe fermo sulla write
     * con noi fermi ad aspettarlo: uno stallo perfetto, e per giunta
     * intermittente, perche' si vede solo quando l'output supera il
     * buffer. */
    fclose(f);

    if (pid <= 0) { errno = ECHILD; return -1; }
    if (attendi(pid, &stato, 0) < 0) return -1;
    return stato;
}
int pclose(FILE *f)          { return chiudi_tubo(f, waitpid); }
int __exos_pclose_u(FILE *f) { return chiudi_tubo(f, __exos_waitpid_u); }

/* atof e' strtod senza il puntatore alla fine, e fabs e' abs in virgola
 * mobile. Nessuna delle due aggiunge niente a quello che c'e' gia': ci
 * sono perche' il codice di terzi le nomina — stabs.c di binutils la
 * prima, gprof la seconda. */
double atof(const char *s)  { return strtod(s, NULL); }

/* =============================================================================
 * ! QUATTRO FUNZIONI `weak`, E IL MOTIVO SI VEDE SOLO LINKANDO cc1
 *
 * fabs, sqrt, ldexp e frexp esistono qui perche' il codice di terzi le
 * nomina e perche' quando sono state scritte openlibm non c'era. Adesso
 * c'e', e le definisce anche lui: un programma che linka libc.a E libm.a
 * — cc1 lo fa, per via di MPFR e MPC — trova due definizioni dello stesso
 * simbolo e il link fallisce.
 *
 *     ld: libc.a(libc.o): in function `fabs':
 *         multiple definition of `fabs';
 *         libm.a(s_fabs.c.o): first defined here
 *
 * Toglierle da qui non si puo': i programmi di EX-OS linkano solo libc, e
 * resterebbero senza. Marcarle `weak` risolve entrambi i casi con una
 * regola sola — chi linka anche libm prende la versione di openlibm, che
 * e' quella giusta (arrotondamenti IEEE, casi limite, denormali); chi
 * linka solo libc prende queste, che bastano a quello che fanno.
 *
 * ! NON E' UNA SCELTA FRA DUE VERSIONI EQUIVALENTI. Quella di openlibm e'
 * migliore: frexp qui perde precisione sui denormali (lo dice il suo
 * commento), ldexp fa moltiplicazioni ripetute invece di toccare
 * l'esponente. `weak` significa proprio «se c'e' di meglio, usa quello».
 * ============================================================================= */
__attribute__((weak))
double fabs(double v)       { return (v < 0.0) ? -v : v; }

/* =============================================================================
 * Virgola mobile
 *
 * PERCHE' ESISTE QUESTA SEZIONE. Un compilatore deve leggere i letterali
 * numerici dei sorgenti che compila: `float x = 1.5;` passa da strtod, e
 * una strtod che ritorna zero non da' un errore — da' un programma
 * compilato con la costante sbagliata. E' il motivo per cui il kernel ha
 * dovuto imparare a inizializzare la FPU e a salvarne lo stato nel cambio
 * di contesto (kernel/include/fpu.h): senza, due processi che fanno conti
 * in virgola mobile si sovrascrivono i registri x87 a vicenda.
 *
 * QUANTO E' PRECISA. La mantissa si accumula in `double` cifra per cifra
 * e poi si scala per una potenza di dieci. Fino a 15-16 cifre
 * significative il risultato coincide con quello di una libc seria; oltre,
 * l'ultimo bit puo' differire, perche' l'arrotondamento avviene due volte
 * (accumulo e scala) invece che una. Non e' correttamente arrotondata a
 * mezzo ULP come pretende lo standard, e chi ci costruisce sopra un
 * calcolo numerico serio deve saperlo.
 *
 * PERCHE' NON in `unsigned long long`, che sarebbe piu' preciso: la
 * conversione da intero a 64 bit verso double e' una chiamata a
 * __floatundidf di libgcc, e i programmi di EX-OS si linkano con
 * -nostdlib e senza libgcc — la stessa ragione per cui la printf divide
 * con div64() invece che con l'operatore.
 *
 * NON riconosce gli esadecimali del C99 (`0x1p3`) ne' "inf"/"nan". TCC
 * converte i primi da se' (e' l'unica cosa per cui chiama ldexp); il
 * giorno che servissero davvero, il posto e' questo.
 * ============================================================================= */

/* Potenze di dieci ESATTE in doppia precisione: 10^22 e' l'ultima che lo
 * e', perche' 5^23 non entra piu' nei 53 bit di mantissa. Oltre, si
 * moltiplica piu' volte e si accetta l'errore. */
static const double pot10[] = {
    1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
    1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22
};
#define POT10_MAX  22

static double scala10(double v, int e)
{
    if (e > 0) {
        while (e > POT10_MAX) { v *= pot10[POT10_MAX]; e -= POT10_MAX; }
        v *= pot10[e];
    } else if (e < 0) {
        e = -e;
        /* Si DIVIDE invece di moltiplicare per 10^-e: le potenze negative
         * di dieci non sono rappresentabili esattamente, quindi
         * moltiplicare per una di esse aggiungerebbe un errore in piu'
         * rispetto a una sola divisione per una potenza esatta. */
        while (e > POT10_MAX) { v /= pot10[POT10_MAX]; e -= POT10_MAX; }
        v /= pot10[e];
    }
    return v;
}

double strtod(const char *s, char **fine)
{
    const char *p = s;
    double      v = 0.0;
    int         neg = 0, cifre = 0, sig = 0, exp10 = 0;

    while (isspace((unsigned char)*p)) p++;
    if (*p == '+' || *p == '-') { neg = (*p == '-'); p++; }

    /* Parte intera. Oltre la 17esima cifra significativa il valore non
     * cambia piu' (il double non le distingue): le cifre in piu' si
     * contano solo come scala, altrimenti l'accumulo perde il controllo. */
    for (; isdigit((unsigned char)*p); p++) {
        cifre++;
        if (sig < 17) { v = v * 10.0 + (double)(*p - '0'); sig++; }
        else          { exp10++; }
    }

    if (*p == '.') {
        p++;
        for (; isdigit((unsigned char)*p); p++) {
            cifre++;
            if (sig < 17) { v = v * 10.0 + (double)(*p - '0'); sig++; exp10--; }
        }
    }

    /* Nessuna cifra: non era un numero. `fine` torna al punto di partenza,
     * che e' l'unico modo che ha il chiamante di accorgersene. */
    if (cifre == 0) {
        if (fine) *fine = (char *)s;
        return 0.0;
    }

    if (*p == 'e' || *p == 'E') {
        const char *q = p + 1;
        int         eneg = 0, ecifre = 0;
        long        ev = 0;

        if (*q == '+' || *q == '-') { eneg = (*q == '-'); q++; }
        for (; isdigit((unsigned char)*q); q++) {
            ecifre++;
            if (ev < 100000L) ev = ev * 10 + (*q - '0');   /* satura: oltre
                                        e' comunque infinito o zero */
        }
        /* Una 'e' senza cifre dietro NON fa parte del numero: "1e" vale 1
         * e `fine` deve fermarsi sulla 'e'. */
        if (ecifre) { exp10 += eneg ? -(int)ev : (int)ev; p = q; }
    }

    v = scala10(v, exp10);
    if (fine) *fine = (char *)p;
    return neg ? -v : v;
}

/* Le due varianti sono conversioni della stessa scansione. In particolare
 * strtold NON e' piu' precisa di strtod: il risultato passa comunque per
 * un double, quindi si ferma a 53 bit di mantissa invece dei 64 che l'x87
 * saprebbe tenere. E' dichiarato qui perche' chi legge il codice non
 * debba dedurlo. */
float strtof(const char *s, char **fine)
{
    return (float)strtod(s, fine);
}

long double strtold(const char *s, char **fine)
{
    return (long double)strtod(s, fine);
}

/* x * 2^e, per esponenziazione binaria: log2(e) moltiplicazioni invece di
 * e. L'ultima elevazione al quadrato si salta di proposito — servirebbe
 * solo a traboccare a infinito un valore che poi non verrebbe usato. */
__attribute__((weak))   /* vedi la nota su fabs */
double ldexp(double x, int e)
{
    double f = 1.0, p = 2.0;
    int    n = (e < 0) ? -e : e;

    while (n) {
        if (n & 1) f *= p;
        n >>= 1;
        if (n) p *= p;
    }
    return (e < 0) ? (x / f) : (x * f);
}

/* =============================================================================
 * sqrt — l'unica funzione di libm che si puo' scrivere senza scendere a patti
 *
 * <math.h> dice, e continua a dire, che qui non c'e' una libm: una sqrt
 * "quasi giusta" sarebbe peggio di nessuna sqrt, perche' sbaglia in
 * silenzio. Questa non e' quasi giusta — e' **esatta**.
 *
 * `fsqrt` dell'x87 e' una delle cinque operazioni che l'IEEE 754 obbliga a
 * essere correttamente arrotondate (le altre quattro sono +, -, *, /):
 * il risultato e' il numero rappresentabile piu' vicino alla radice vera,
 * a mezzo ULP. Non c'e' un'approssimazione da giudicare, c'e' un'istruzione
 * da chiamare — ed e' il motivo per cui questa entra e log, exp, sin non
 * entrano.
 *
 * ! SU ARGOMENTO NEGATIVO l'x87 solleva l'eccezione "operazione non
 * valida" e produce un NaN. Il kernel inizializza la FPU con le eccezioni
 * mascherate, quindi il NaN esce e basta; qui si imposta anche errno, che
 * e' cio' che si aspetta chi scrive codice per POSIX.
 *
 * La chiede MPC, che stima con la sqrt in doppia precisione quanti bit
 * servono prima di lavorare in precisione arbitraria.
 * ============================================================================= */
__attribute__((weak))   /* vedi la nota su fabs */
double sqrt(double x)
{
    double r;

    if (x < 0.0) { errno = EDOM; }

    __asm__ ("fsqrt" : "=t" (r) : "0" (x));
    return r;
}

/* L'inversa di ldexp: separa x in mantissa (in [0.5, 1) ) ed esponente.
 *
 * Serve a chi manipola i numeri in virgola mobile invece di calcolarci —
 * il primo a chiederla e' stato floatformat.c di libiberty, che converte
 * fra i formati IEEE dei vari bersagli e ha bisogno dei due pezzi separati.
 *
 * Si scala per moltiplicazioni invece di leggere i bit dell'esponente: due
 * cicli invece di uno, ma nessuna ipotesi su come e' fatto un `double` in
 * memoria, e quindi niente da rivedere il giorno che si compilasse altrove.
 *
 * ! I DENORMALI PERDONO PRECISIONE. Un valore sotto ~2.2e-308 viene
 * moltiplicato fino a rientrare nell'intervallo, e i bit gia' persi nella
 * rappresentazione denormale non tornano indietro. Zero, infiniti e NaN
 * escono come sono, con esponente 0, che e' cio' che dice lo standard. */
__attribute__((weak))   /* vedi la nota su fabs */
double frexp(double x, int *e)
{
    int n = 0;

    /* x != x e' vero solo per NaN; il confronto con se stesso e' il modo
     * di riconoscerlo senza isnan(), che qui non c'e'. */
    if (x == 0.0 || x != x || x > 1.7976931348623157e308
                           || x < -1.7976931348623157e308) {
        if (e) *e = 0;
        return x;
    }

    while (x >= 1.0 || x <= -1.0) { x /= 2.0; n++; }
    while (x > -0.5 && x < 0.5)   { x *= 2.0; n--; }

    if (e) *e = n;
    return x;
}

/* =============================================================================
 * Ordinamento e ricerca
 *
 * qsort e' uno shell sort, non un quicksort: niente ricorsione (quindi
 * nessun consumo di stack che dipende dai dati, su un sistema dove lo
 * stack utente cresce su fault), nessun caso peggiore quadratico
 * sull'input gia' ordinato — che e' esattamente il caso frequente — e
 * venti righe invece di sessanta. Su vettori grandi e' piu' lento di un
 * quicksort fatto bene; su quelli che si ordinano dentro EX-OS non si
 * misura.
 * ============================================================================= */
void qsort(void *base, size_t n, size_t dim, int (*cmp)(const void *, const void *))
{
    char  *v = (char *)base;
    size_t salto;

    if (base == NULL || cmp == NULL || dim == 0) return;

    for (salto = n / 2; salto > 0; salto /= 2) {
        size_t i;
        for (i = salto; i < n; i++) {
            size_t j;
            for (j = i; j >= salto; j -= salto) {
                char *a = v + (j - salto) * dim;
                char *b = v + j * dim;
                size_t k;

                if (cmp(a, b) <= 0) break;

                for (k = 0; k < dim; k++) {
                    char t = a[k]; a[k] = b[k]; b[k] = t;
                }
            }
        }
    }
}

void *bsearch(const void *chiave, const void *base, size_t n, size_t dim,
              int (*cmp)(const void *, const void *))
{
    size_t basso = 0, alto = n;

    while (basso < alto) {
        size_t mezzo = basso + (alto - basso) / 2;
        char  *p = (char *)base + mezzo * dim;
        int    r = cmp(chiave, p);

        if (r == 0) return p;
        if (r < 0)  alto = mezzo;
        else        basso = mezzo + 1;
    }
    return NULL;
}

/* =============================================================================
 * Messaggi di errore
 *
 * I codici sono quelli di kernel/include/syscall.h. Un numero che non e'
 * in elenco non diventa "errore sconosciuto" e basta: il chiamante ha
 * comunque il numero in mano, e perderlo nel messaggio sarebbe togliere
 * l'unica informazione utile.
 *
 * ! IL RITORNO E' `char *`, NON `const char *`, ed e' voluto anche se
 * sembra il contrario. Lo standard dichiara `char *strerror(int)`: la
 * versione con const e' piu' sicura ma NON e' compatibile, e il codice di
 * terzi che ridichiara la funzione — xstrerror.c di libiberty lo fa —
 * smette di compilare con "conflicting types". Nessun cast serve: in C un
 * letterale di stringa ha tipo `char[]`, non `const char[]`. Il messaggio
 * resta comunque immodificabile davvero, perche' sta in .rodata; e' il
 * tipo che dice meno della verita', non il contrario.
 * ============================================================================= */
char *strerror(int err)
{
    if (err < 0) err = -err;

    switch (err) {
        case 0:   return "nessun errore";
        case 1:   return "operazione non permessa";
        case 2:   return "file o directory inesistente";
        case 3:   return "processo inesistente";
        case 4:   return "interrotto";
        case 5:   return "errore di I/O";
        case 6:   return "dispositivo o indirizzo inesistente";
        case 7:   return "riga di comando troppo lunga";
        case 8:   return "formato eseguibile non valido";
        case 9:   return "descrittore non valido";
        case 10:  return "nessun figlio";
        case 11:  return "risorsa temporaneamente non disponibile";
        case 12:  return "memoria esaurita";
        case 13:  return "accesso negato";
        case 14:  return "indirizzo non valido";
        case 16:  return "risorsa occupata";
        case 17:  return "esiste gia'";
        case 18:  return "collegamento fra dispositivi diversi";
        case 19:  return "dispositivo assente";
        case 20:  return "non e' una directory";
        case 21:  return "e' una directory";
        case 22:  return "argomento non valido";
        case 23:  return "troppi file aperti nel sistema";
        case 24:  return "troppi file aperti";
        case 25:  return "non e' un terminale";
        case 26:  return "file eseguibile in uso";
        case 27:  return "file troppo grande";
        case 28:  return "spazio esaurito";
        case 29:  return "posizionamento non consentito";
        case 30:  return "filesystem in sola lettura";
        case 31:  return "troppi collegamenti";
        case 32:  return "pipe interrotta";
        case 33:  return "argomento fuori dominio";
        case 34:  return "risultato fuori intervallo";
        case 35:  return "stallo evitato";
        case 36:  return "nome troppo lungo";
        case 37:  return "nessun lucchetto disponibile";
        case 38:  return "funzione non implementata";
        case 39:  return "directory non vuota";
        case 40:  return "troppi collegamenti simbolici";
        case 42:  return "nessun messaggio del tipo voluto";
        case 43:  return "identificativo rimosso";
        case 60:  return "non e' un flusso";
        case 61:  return "nessun dato disponibile";
        case 62:  return "tempo scaduto";
        case 63:  return "risorse di flusso esaurite";
        case 67:  return "collegamento interrotto";
        case 71:  return "errore di protocollo";
        case 72:  return "tentativo multihop";
        case 74:  return "messaggio non valido";
        case 75:  return "valore troppo grande per il tipo";
        case 77:  return "descrittore in uno stato sbagliato";
        case 84:  return "sequenza di byte non valida";
        case 88:  return "non e' un socket";
        case 89:  return "manca l'indirizzo di destinazione";
        case 90:  return "messaggio troppo lungo";
        case 91:  return "protocollo sbagliato per il socket";
        case 92:  return "protocollo non disponibile";
        case 93:  return "protocollo non supportato";
        case 95:  return "operazione non supportata";
        case 96:  return "famiglia di protocolli non supportata";
        case 97:  return "famiglia di indirizzi non supportata";
        case 98:  return "indirizzo gia' in uso";
        case 99:  return "indirizzo non disponibile";
        case 100: return "rete spenta";
        case 101: return "rete irraggiungibile";
        case 102: return "connessione interrotta dalla rete";
        case 103: return "connessione abbandonata";
        case 104: return "connessione chiusa dall'altra parte";
        case 105: return "spazio dei buffer esaurito";
        case 106: return "socket gia' connesso";
        case 107: return "socket non connesso";
        case 109: return "troppi riferimenti";
        case 110: return "attesa scaduta";
        case 111: return "connessione rifiutata";
        case 112: return "host spento";
        case 113: return "host irraggiungibile";
        case 114: return "operazione gia' in corso";
        case 115: return "operazione in corso";
        case 123: return "nessun disco nel lettore";
        case 125: return "operazione annullata";
        case 130: return "il proprietario e' morto";
        case 131: return "stato non recuperabile";
        default:  return "errore";
    }
}

/* strerror_r, la forma XSI di POSIX (quella che rende un int): il messaggio di
 * strerror copiato in `buf`. ERANGE se non ci sta — il pezzo che ci sta c'e'
 * comunque, terminato. La chiede la std di Rust (@RUST-STD, 29 settembre 2026)
 * per io::Error, e la usa il codice C di terzi che vuole essere sicuro coi
 * fili: qui strerror e' gia' rientrante (stringhe costanti), la copia no. */
int strerror_r(int err, char *buf, size_t n)
{
    const char *m = strerror(err);
    size_t      k = strlen(m);

    if (buf == NULL || n == 0) return ERANGE;
    if (k >= n) {
        memcpy(buf, m, n - 1);
        buf[n - 1] = '\0';
        return ERANGE;
    }
    memcpy(buf, m, k + 1);
    return 0;
}

void perror(const char *msg)
{
    const char *e = strerror(errno);

    flockfile(stderr);              /* one line, not four pieces */
    if (msg != NULL && msg[0] != '\0') {
        fputs(msg, stderr);
        fputs(": ", stderr);
    }
    fputs(e, stderr);
    fputc('\n', stderr);
    funlockfile(stderr);
}

#ifndef EXOS_LIBC_SO    /* the floppy's libc.so: no room for what only ports call */
/* <err.h>, as BSD and glibc (1 December 2026, libepoxy in LibreOffice):
 * "program: message: error" on stderr, err/errx then exit(code). The
 * program's name is argv[0] without its directory, as
 * program_invocation_short_name. */
static void err_scrivi(int con_errno, int e, const char *fmt, __builtin_va_list ap)
{
    const char *nome = __exos_argv0 ? __exos_argv0 : "";
    const char *b = strrchr(nome, '/');

    flockfile(stderr);
    fputs(b ? b + 1 : nome, stderr);
    fputs(": ", stderr);
    if (fmt) {
        vfprintf(stderr, fmt, ap);
        if (con_errno) fputs(": ", stderr);
    }
    if (con_errno) fputs(strerror(e), stderr);
    fputc('\n', stderr);
    funlockfile(stderr);
}

void vwarn(const char *fmt, __builtin_va_list ap)  { err_scrivi(1, errno, fmt, ap); }
void vwarnx(const char *fmt, __builtin_va_list ap) { err_scrivi(0, 0, fmt, ap); }
void verr(int code, const char *fmt, __builtin_va_list ap)  { err_scrivi(1, errno, fmt, ap); exit(code); }
void verrx(int code, const char *fmt, __builtin_va_list ap) { err_scrivi(0, 0, fmt, ap); exit(code); }

void warn(const char *fmt, ...)
{
    __builtin_va_list ap;
    int e = errno;

    __builtin_va_start(ap, fmt); err_scrivi(1, e, fmt, ap); __builtin_va_end(ap);
}

void warnx(const char *fmt, ...)
{
    __builtin_va_list ap;

    __builtin_va_start(ap, fmt); err_scrivi(0, 0, fmt, ap); __builtin_va_end(ap);
}

void err(int code, const char *fmt, ...)
{
    __builtin_va_list ap;
    int e = errno;

    __builtin_va_start(ap, fmt); err_scrivi(1, e, fmt, ap); __builtin_va_end(ap);
    exit(code);
}

void errx(int code, const char *fmt, ...)
{
    __builtin_va_list ap;

    __builtin_va_start(ap, fmt); err_scrivi(0, 0, fmt, ap); __builtin_va_end(ap);
    exit(code);
}
#endif /* !EXOS_LIBC_SO: err.h */

/* =============================================================================
 * Caratteri larghi — <wchar.h> e <wctype.h>
 *
 * ! FINO AD AGOSTO 2026 QUI NON C'ERA NIENTE, E C'ERA UNA RAGIONE.
 * <wchar.h> diceva a chiare lettere «nessuna funzione»: EX-OS lavora a
 * byte, la console e' una VGA con una code page a 8 bit e l'unica locale
 * e' "C". Le ha fatte entrare la RUNTIME DI FREEBASIC, che di caratteri
 * larghi ha un tipo di dato intero (WSTRING) e non se ne puo' fare a
 * meno: senza queste, meta' di src/rtlib non compila.
 *
 * ! LA CODIFICA E' LATIN-1, cioe' un wchar_t E' un byte esteso a 32 bit.
 * Non e' UTF-32 e non fa finta di esserlo: sopra 255 la conversione verso
 * i byte FALLISCE invece di troncare (vedi wcstombs e wctomb qui sopra),
 * perche' un troncamento silenzioso e' un carattere sbagliato che sembra
 * giusto. Chi vuole Unicode vero deve prima decidere in che codifica
 * stanno i nomi di file gia' scritti sui volumi — quella e' la parte
 * difficile, non queste funzioni.
 *
 * Le funzioni isw* e tow* seguono la locale "C" e quindi non convertono niente sopra
 * il 127, esattamente come le loro sorelle strette in <ctype.h>.
 * ============================================================================= */

size_t wcslen(const wchar_t *s)
{
    const wchar_t *p = s;
    while (*p) p++;
    return (size_t)(p - s);
}

wchar_t *wcschr(const wchar_t *s, wchar_t c)
{
    for (; *s; s++) if (*s == c) return (wchar_t *)s;
    return (c == 0) ? (wchar_t *)s : NULL;
}

wchar_t *wcsrchr(const wchar_t *s, wchar_t c)
{
    const wchar_t *ultimo = NULL;
    for (;; s++) {
        if (*s == c) ultimo = s;
        if (*s == 0) break;
    }
    return (wchar_t *)ultimo;
}

int wcscmp(const wchar_t *a, const wchar_t *b)
{
    while (*a && *a == *b) { a++; b++; }
    /* Il confronto e' fra valori SENZA segno: wchar_t su i386 e' `int`,
     * e un carattere sopra 0x7FFFFFFF non esiste, ma la regola giusta e'
     * comunque quella dello standard. */
    return (*a < *b) ? -1 : (*a > *b) ? 1 : 0;
}

int wcsncmp(const wchar_t *a, const wchar_t *b, size_t n)
{
    while (n && *a && *a == *b) { a++; b++; n--; }
    if (n == 0) return 0;
    return (*a < *b) ? -1 : (*a > *b) ? 1 : 0;
}

wchar_t *wcscpy(wchar_t *dst, const wchar_t *src)
{
    wchar_t *d = dst;
    while ((*d++ = *src++) != 0) { }
    return dst;
}

wchar_t *wcsncpy(wchar_t *dst, const wchar_t *src, size_t n)
{
    wchar_t *d = dst;
    while (n && (*d = *src) != 0) { d++; src++; n--; }
    /* Riempimento con zeri fino a n: e' lo standard, ed e' anche la parte
     * che tutti dimenticano. */
    while (n--) *d++ = 0;
    return dst;
}

wchar_t *wcscat(wchar_t *dst, const wchar_t *src)
{
    wchar_t *d = dst;
    while (*d) d++;
    while ((*d++ = *src++) != 0) { }
    return dst;
}

wchar_t *wcsncat(wchar_t *dst, const wchar_t *src, size_t n)
{
    wchar_t *d = dst;
    while (*d) d++;
    while (n && *src) { *d++ = *src++; n--; }
    *d = 0;
    return dst;
}

wchar_t *wcsstr(const wchar_t *ago, const wchar_t *pagliaio)
{
    size_t n;

    if (*pagliaio == 0) return (wchar_t *)ago;
    n = wcslen(pagliaio);
    for (; *ago; ago++)
        if (wcsncmp(ago, pagliaio, n) == 0) return (wchar_t *)ago;
    return NULL;
}

size_t wcsspn(const wchar_t *s, const wchar_t *ammessi)
{
    const wchar_t *p = s;
    for (; *p; p++) if (wcschr(ammessi, *p) == NULL) break;
    return (size_t)(p - s);
}

size_t wcscspn(const wchar_t *s, const wchar_t *rifiutati)
{
    const wchar_t *p = s;
    for (; *p; p++) if (wcschr(rifiutati, *p) != NULL) break;
    return (size_t)(p - s);
}

wchar_t *wcspbrk(const wchar_t *s, const wchar_t *cercati)
{
    for (; *s; s++) if (wcschr(cercati, *s) != NULL) return (wchar_t *)s;
    return NULL;
}

wchar_t *wmemchr(const wchar_t *s, wchar_t c, size_t n)
{
    for (; n--; s++) if (*s == c) return (wchar_t *)s;
    return NULL;
}

int wmemcmp(const wchar_t *a, const wchar_t *b, size_t n)
{
    for (; n--; a++, b++)
        if (*a != *b) return (*a < *b) ? -1 : 1;
    return 0;
}

wchar_t *wmemcpy(wchar_t *dst, const wchar_t *src, size_t n)
{
    wchar_t *d = dst;
    while (n--) *d++ = *src++;
    return dst;
}

/* ! Copia all'indietro quando le due zone si sovrappongono e la
 * destinazione sta dopo l'origine: e' l'unica differenza da wmemcpy, ed
 * e' tutta la ragione per cui questa funzione esiste. Il ciclo e' scritto
 * qui invece di appoggiarsi a memmove() perche' questo file e'
 * autosufficiente e memmove e' definita piu' sotto. */
wchar_t *wmemmove(wchar_t *dst, const wchar_t *src, size_t n)
{
    if (dst < src) {
        wchar_t *d = dst;
        while (n--) *d++ = *src++;
    } else if (dst > src) {
        wchar_t       *d = dst + n;
        const wchar_t *s = src + n;
        while (n--) *--d = *--s;
    }
    return dst;
}

wchar_t *wmemset(wchar_t *dst, wchar_t c, size_t n)
{
    wchar_t *d = dst;
    while (n--) *d++ = c;
    return dst;
}

/* --- Classificazione, locale "C" -------------------------------------------
 *
 * ! SOPRA IL 127 RISPONDONO SEMPRE NO (e tow* non convertono). Non e'
 * una semplificazione: nella locale "C" e' proprio cosi', ed e' l'unica
 * locale che EX-OS ha. Delegano alle <ctype.h> strette, cosi' la
 * definizione di «lettera» e' UNA SOLA in tutta la libc. */

int iswalnum(wint_t c)  { return (c < 128) ? isalnum((int)c)  : 0; }
int iswalpha(wint_t c)  { return (c < 128) ? isalpha((int)c)  : 0; }
int iswblank(wint_t c)  { return (c == L' ' || c == L'\t'); }
int iswcntrl(wint_t c)  { return (c < 128) ? iscntrl((int)c)  : 0; }
int iswdigit(wint_t c)  { return (c < 128) ? isdigit((int)c)  : 0; }
int iswgraph(wint_t c)  { return (c < 128) ? isgraph((int)c)  : 0; }
int iswlower(wint_t c)  { return (c < 128) ? islower((int)c)  : 0; }
int iswprint(wint_t c)  { return (c < 128) ? isprint((int)c)  : 0; }
int iswpunct(wint_t c)  { return (c < 128) ? ispunct((int)c)  : 0; }
int iswspace(wint_t c)  { return (c < 128) ? isspace((int)c)  : 0; }
int iswupper(wint_t c)  { return (c < 128) ? isupper((int)c)  : 0; }
int iswxdigit(wint_t c) { return (c < 128) ? isxdigit((int)c) : 0; }

wint_t towlower(wint_t c) { return (c < 128) ? (wint_t)tolower((int)c) : c; }
wint_t towupper(wint_t c) { return (c < 128) ? (wint_t)toupper((int)c) : c; }

/* --- Numeri ----------------------------------------------------------------
 *
 * ! PASSANO DALLA VERSIONE STRETTA, e non e' pigrizia: un numero e'
 * fatto di cifre, segni, punti e 'e' — tutti sotto il 128 — quindi
 * restringere la stringa e chiamare strtol() da' esattamente lo stesso
 * risultato, con UNA sola implementazione da tenere giusta invece di due.
 * Il carattere sopra 255 ferma la copia: li' il numero e' finito
 * comunque, e `fine` viene riportato al punto giusto dell'originale. */

#define WNUM_MAX 128

static size_t w_restringi(const wchar_t *s, char *buf, size_t dim)
{
    size_t i = 0;
    while (s[i] != 0 && i < dim - 1 && (unsigned long)s[i] <= 0xFF) {
        buf[i] = (char)(unsigned char)s[i];
        i++;
    }
    buf[i] = '\0';
    return i;
}

long wcstol(const wchar_t *s, wchar_t **fine, int base)
{
    char buf[WNUM_MAX], *f = NULL;
    long v;
    size_t n = w_restringi(s, buf, sizeof buf);
    v = strtol(buf, &f, base);
    if (fine) *fine = (wchar_t *)s + (f ? (size_t)(f - buf) : n);
    return v;
}

unsigned long wcstoul(const wchar_t *s, wchar_t **fine, int base)
{
    char buf[WNUM_MAX], *f = NULL;
    unsigned long v;
    size_t n = w_restringi(s, buf, sizeof buf);
    v = strtoul(buf, &f, base);
    if (fine) *fine = (wchar_t *)s + (f ? (size_t)(f - buf) : n);
    return v;
}

long long wcstoll(const wchar_t *s, wchar_t **fine, int base)
{
    char buf[WNUM_MAX], *f = NULL;
    long long v;
    size_t n = w_restringi(s, buf, sizeof buf);
    v = strtoll(buf, &f, base);
    if (fine) *fine = (wchar_t *)s + (f ? (size_t)(f - buf) : n);
    return v;
}

unsigned long long wcstoull(const wchar_t *s, wchar_t **fine, int base)
{
    char buf[WNUM_MAX], *f = NULL;
    unsigned long long v;
    size_t n = w_restringi(s, buf, sizeof buf);
    v = strtoull(buf, &f, base);
    if (fine) *fine = (wchar_t *)s + (f ? (size_t)(f - buf) : n);
    return v;
}

double wcstod(const wchar_t *s, wchar_t **fine)
{
    char buf[WNUM_MAX], *f = NULL;
    double v;
    size_t n = w_restringi(s, buf, sizeof buf);
    v = strtod(buf, &f);
    if (fine) *fine = (wchar_t *)s + (f ? (size_t)(f - buf) : n);
    return v;
}

/* --- Formattazione ---------------------------------------------------------
 *
 * ! %ls E %lc NON SONO SUPPORTATE, e la funzione lo DICE tornando -1 con
 * EILSEQ invece di stampare qualcosa di sbagliato.
 *
 * Il perche': qui si restringe il formato, si chiama vsnprintf() — cioe'
 * l'UNICA implementazione di printf che EX-OS ha, gia' collaudata — e si
 * riallarga il risultato. Funziona per ogni conversione i cui ARGOMENTI
 * sono stretti (%d, %u, %x, %g, %s...). Per %ls e %lc l'argomento e'
 * largo, e restringerlo vorrebbe dire camminare da soli sui varargs: si
 * riscriverebbe printf da capo per due conversioni che nessuno qui usa.
 * FreeBASIC, che e' chi ha portato queste funzioni dentro EX-OS, chiama
 * swprintf solo con %d, %u, %o, %lld, %llu, %llo e %g.
 * ============================================================================= */

int vswprintf(wchar_t *buf, size_t dim, const wchar_t *fmt, __builtin_va_list ap)
{
    char stretto[1024], fmt_stretto[256];
    int  n, i;

    for (i = 0; fmt[i] != 0; i++) {
        if ((size_t)i >= sizeof fmt_stretto - 1) { errno = EOVERFLOW; return -1; }
        if ((unsigned long)fmt[i] > 0xFF)        { errno = EILSEQ;    return -1; }
        /* Il rifiuto esplicito di %ls / %lc: vedi il commento sopra. */
        if (fmt[i] == L'%') {
            const wchar_t *p = &fmt[i] + 1;
            while (*p && wcschr(L"-+ #0123456789.*hljzt", *p) != NULL) {
                if (*p == L'l' && (p[1] == L's' || p[1] == L'c')) {
                    errno = EILSEQ;
                    return -1;
                }
                p++;
            }
        }
        fmt_stretto[i] = (char)(unsigned char)fmt[i];
    }
    fmt_stretto[i] = '\0';

    n = vsnprintf(stretto, sizeof stretto, fmt_stretto, ap);
    if (n < 0) return -1;

    /* ! swprintf NON e' snprintf: quando non ci sta, torna -1 (contenuto
     * del buffer indeterminato), NON la lunghezza che sarebbe servita.
     * Sono due contratti diversi, e chi li confonde scrive un ciclo di
     * riallocazione che non termina mai. */
    if (dim == 0) return -1;
    if ((size_t)n >= dim) { buf[0] = 0; return -1; }

    for (i = 0; i < n; i++) buf[i] = (wchar_t)(unsigned char)stretto[i];
    buf[n] = 0;
    return n;
}

int swprintf(wchar_t *buf, size_t dim, const wchar_t *fmt, ...)
{
    __builtin_va_list ap;
    int               n;

    /* __builtin_va_* e non <stdarg.h>: e' la convenzione di tutto questo
     * file, che non include header di libreria. Il tipo e' lo stesso che
     * <stdarg.h> chiama va_list, quindi il prototipo in wchar.h combacia. */
    __builtin_va_start(ap, fmt);
    n = vswprintf(buf, dim, fmt, ap);
    __builtin_va_end(ap);
    return n;
}

/* =============================================================================
 * SHA-256 (FIPS 180-4)
 *
 * Sta qui e non in un file a parte perche' la libc di EX-OS e' UN SOLO
 * file: ogni programma la compila insieme al proprio sorgente, e una
 * traduzione in piu' vorrebbe dire toccare le trenta regole del Makefile
 * che la nominano.
 *
 * ! NON E' UNA FUNZIONE DI DERIVAZIONE DI CHIAVI. SHA-256 e' veloce per
 * costruzione, ed e' esattamente cio' che non si vuole da un'impronta di
 * password: chi si porta via /boot/utenti puo' provare milioni di
 * candidati al secondo. Il sale che /bin/login ci mette davanti impedisce
 * le tabelle precalcolate e rende diverse due password uguali, ma non
 * rallenta chi attacca un singolo conto. Una vera KDF (molte iterazioni,
 * o memoria dura) e' il passo successivo, e va fatto sapendo che si
 * cambia il formato del file.
 * ============================================================================= */

static uint32_t sha_ruotad(uint32_t x, unsigned n)
{
    return (x >> n) | (x << (32 - n));
}

/* ! IL GIRO DI COMPRESSIONE, UNA VOLTA SOLA. Fino al 15 settembre 2026 stava
 * scritto DUE VOLTE dentro sha256(): una per i blocchi normali e una,
 * copiata riga per riga, per il blocco di coda che serve quando la lunghezza
 * non entra nell'ultimo. Sessanta righe identiche in due posti sono due posti
 * dove sbagliarle, e nessun modo di accorgersi se divergono. */
static void sha_blocco(uint32_t h[8], const uint8_t b[64])
{
    static const uint32_t K[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,
        0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,
        0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,
        0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,
        0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,
        0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,
        0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,
        0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,
        0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
    };
    uint32_t w[64], a, bb, c, d, e, f, g, hh, t1, t2;
    int      t;

    for (t = 0; t < 16; t++)
        w[t] = ((uint32_t)b[t*4] << 24) | ((uint32_t)b[t*4+1] << 16) |
               ((uint32_t)b[t*4+2] << 8) | ((uint32_t)b[t*4+3]);
    for (t = 16; t < 64; t++) {
        uint32_t s0 = sha_ruotad(w[t-15],7) ^ sha_ruotad(w[t-15],18) ^ (w[t-15] >> 3);
        uint32_t s1 = sha_ruotad(w[t-2],17) ^ sha_ruotad(w[t-2],19) ^ (w[t-2] >> 10);
        w[t] = w[t-16] + s0 + w[t-7] + s1;
    }

    a=h[0]; bb=h[1]; c=h[2]; d=h[3]; e=h[4]; f=h[5]; g=h[6]; hh=h[7];
    for (t = 0; t < 64; t++) {
        uint32_t S1 = sha_ruotad(e,6) ^ sha_ruotad(e,11) ^ sha_ruotad(e,25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t S0 = sha_ruotad(a,2) ^ sha_ruotad(a,13) ^ sha_ruotad(a,22);
        uint32_t mj = (a & bb) ^ (a & c) ^ (bb & c);

        t1 = hh + S1 + ch + K[t] + w[t];
        t2 = S0 + mj;
        hh=g; g=f; f=e; e=d+t1; d=c; c=bb; bb=a; a=t1+t2;
    }
    h[0]+=a; h[1]+=bb; h[2]+=c; h[3]+=d;
    h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
}

/* ! LO STATO DELL'IMPRONTA A PEZZI, RIPETUTO QUI. Questo file non include
 * lib/include/libc.h — e' autosufficiente per costruzione — quindi il tipo
 * che l'header dichiara va riscritto, campo per campo e nello stesso
 * ordine: e' la stessa convenzione gia' usata per DirEntry e MemInfo.
 * Se cambia uno dei due, cambia l'altro. */
typedef struct {
    uint32_t      h[8];       /* lo stato, otto parole                  */
    uint8_t       resto[64];  /* il blocco incompleto                   */
    uint32_t      n_resto;    /* quanti byte ci sono dentro             */
    uint64_t      bit;        /* quanti BIT in tutto: va nella coda     */
} Sha256;

void sha256_avvia(Sha256 *s)
{
    s->h[0]=0x6a09e667; s->h[1]=0xbb67ae85; s->h[2]=0x3c6ef372; s->h[3]=0xa54ff53a;
    s->h[4]=0x510e527f; s->h[5]=0x9b05688c; s->h[6]=0x1f83d9ab; s->h[7]=0x5be0cd19;
    s->n_resto = 0;
    s->bit     = 0;
}

void sha256_dai(Sha256 *s, const void *dati, size_t len)
{
    const uint8_t *p = (const uint8_t *)dati;
    size_t i;

    s->bit += (unsigned long long)len * 8;

    /* Prima si finisce il blocco lasciato a meta' dalla consegna precedente:
     * chi consegna a pezzi non ha nessun motivo di farlo a multipli di 64. */
    if (s->n_resto > 0) {
        while (len > 0 && s->n_resto < 64) { s->resto[s->n_resto++] = *p++; len--; }
        if (s->n_resto < 64) return;
        sha_blocco(s->h, s->resto);
        s->n_resto = 0;
    }

    while (len >= 64) {
        /* ! SI COPIA INVECE DI PASSARE p COM'E', e non e' pigrizia: quel che
         * arriva dalla rete non e' allineato a niente. La copia costa poco e
         * toglie di mezzo la domanda. */
        for (i = 0; i < 64; i++) s->resto[i] = p[i];
        sha_blocco(s->h, s->resto);
        p   += 64;
        len -= 64;
    }

    for (i = 0; i < len; i++) s->resto[i] = p[i];
    s->n_resto = (unsigned int)len;
}

void sha256_fine(Sha256 *s, uint8_t out[32])
{
    unsigned long long bit = s->bit;
    unsigned int       n   = s->n_resto;
    int i;

    /* L'imbottitura: un bit a uno, poi zeri, poi la lunghezza in bit su otto
     * byte. Se la lunghezza non ci sta in questo blocco, il blocco va com'e' e
     * la coda si prende un blocco tutto suo. */
    s->resto[n++] = 0x80;
    if (n > 56) {
        while (n < 64) s->resto[n++] = 0;
        sha_blocco(s->h, s->resto);
        n = 0;
    }
    while (n < 56) s->resto[n++] = 0;
    for (i = 0; i < 8; i++)
        s->resto[56 + i] = (uint8_t)(bit >> (56 - 8 * i));
    sha_blocco(s->h, s->resto);

    for (i = 0; i < 8; i++) {
        out[i*4]   = (uint8_t)(s->h[i] >> 24);
        out[i*4+1] = (uint8_t)(s->h[i] >> 16);
        out[i*4+2] = (uint8_t)(s->h[i] >> 8);
        out[i*4+3] = (uint8_t)(s->h[i]);
    }
}

static const char sha_cifre[] = "0123456789abcdef";

void sha256_fine_esa(Sha256 *s, char out[65])
{
    uint8_t d[32];
    int i;

    sha256_fine(s, d);
    for (i = 0; i < 32; i++) {
        out[i*2]   = sha_cifre[d[i] >> 4];
        out[i*2+1] = sha_cifre[d[i] & 0x0F];
    }
    out[64] = '\0';
}

/* ! E LE DUE DI SEMPRE SONO QUATTRO RIGHE SOPRA QUELLE. Stessa firma, stesso
 * risultato: chi ha il messaggio intero in mano continua a chiamarle come
 * prima e non deve sapere che esista uno stato. */
void sha256(const void *dati, size_t len, uint8_t out[32])
{
    Sha256 s;

    sha256_avvia(&s);
    sha256_dai(&s, dati, len);
    sha256_fine(&s, out);
}

/* L'impronta in esadecimale minuscolo, 64 caratteri piu' il terminatore. */
void sha256_esa(const void *dati, size_t len, char out[65])
{
    Sha256 s;

    sha256_avvia(&s);
    sha256_dai(&s, dati, len);
    sha256_fine_esa(&s, out);
}

/* =============================================================================
 * ! L'AVVIO E' IN UN FILE A PARTE, E LO SI INCLUDE QUI. Il perche' — e perche'
 * si include un .c invece di collegarlo — sta scritto in cima a libc_avvio.c.
 * In breve: quelle funzioni toccano `main` e i vettori dei costruttori, che
 * appartengono al programma e non alla libreria; e la libc la compilano venti
 * regole del Makefile, quindi un oggetto in piu' sarebbe stato venti modifiche
 * e almeno una dimenticanza.
 * ============================================================================= */
/* =============================================================================
 * CIO' CHE LA SHELL DI SPIDERMONKEY CHIEDE ALLA LIBC (@EXILLA-JS, 30 settembre
 * 2026, tappa 4 di Exilla). Le dichiarazioni stanno in <string.h>, <time.h>,
 * <wchar.h>, <sys/mman.h>, <sys/resource.h>, <sys/syscall.h> e <libgen.h>.
 *
 * ! SOLO NELLA libc.a, come i socket, i segnali e dlopen: il floppy non ha
 * posto, e i programmi del sistema non le chiedono.
 * ============================================================================= */
#ifndef EXOS_LIBC_SO
struct rlimit { unsigned long rlim_cur, rlim_max; };

size_t strnlen(const char *s, size_t n)
{
    size_t i = 0;

    while (i < n && s[i]) i++;
    return i;
}

/* (0.340) The zone of the kernel (fuso_aggiorna fills them): a program
 * that reads them without tzset gets the default until its first date. */
long  timezone = -3600;
int   daylight = 1;
char *tzname[2] = { "CET", "CEST" };

void tzset(void) { g_fuso_letto = 0; fuso_aggiorna(); }

/* ! MADV_DONTNEED AND MADV_FREE GIVE THE RAM BACK (kernel 0.388, SYS_SCARTA
 * 300, D29): a private anonymous page reads zeros at the next touch, as on
 * Linux; until then madvise did nothing and the GC's freed memory stayed
 * taken. The other advice (NORMAL, RANDOM, SEQUENTIAL, WILLNEED...) is a
 * hint the kernel has no use for: 0, as POSIX allows. An older kernel
 * (ENOSYS) keeps the pages as they are, which POSIX allows for DONTNEED. */
int madvise(void *addr, size_t lung, int consiglio)
{
    long r;

    if ((uintptr_t)addr & 4095u) { errno = EINVAL; return -1; }
    if (consiglio != 4 && consiglio != 8) return 0;        /* DONTNEED, FREE */
    r = _syscall2(300, (uintptr_t)addr, (uintptr_t)lung);
    /* an older kernel's ENOSYS: advice not taken, as before; any other
     * error is the caller's (a seccomp filter's ERRNO too) */
    if (r < 0 && r != -ENOSYS) { errno = (int)-r; return -1; }
    return 0;
}

/* which pages are in RAM (kernel 0.388, SYS_RESIDENTI 301): one byte per
 * page, 1 = in RAM; ENOMEM where nothing is mapped. An older kernel: ENOSYS,
 * which HotSpot takes as "cannot tell". */
int mincore(void *addr, size_t lung, unsigned char *vec)
{
    long r = _syscall3(301, (uintptr_t)addr, (uintptr_t)lung, (uintptr_t)vec);

    if (r < 0) { errno = (r == -ENOMEM || r == -EINVAL || r == -EFAULT) ? (int)-r : ENOSYS; return -1; }
    return 0;
}

/* the kernel's shared mappings first (0.388, D20a: SYS_MSYNC 298); an older
 * kernel has no such syscall and no such mapping - then only the libc's own
 * copies, written back here */
int msync(void *addr, size_t lung, int flag)
{
    long r = _syscall3(298, (uintptr_t)addr, (uintptr_t)lung, (uintptr_t)flag);

#ifndef EXOS_LIBC_SO
    (void)mappe_riscrivi(addr, lung, 0);
#endif
    if (r == -EIO || r == -ENOMEM) { errno = (int)-r; return -1; }
    return 0;
}

/* flock sits on the locks of fcntl (kernel 0.291): the whole file, per process
 * and not per open as on Linux, so two descriptors of one program do not
 * exclude each other. */
int flock(int fd, int come)
{
    KFlock k;

    if (come & 8 /* LOCK_UN */) k.tipo = 2;
    else if (come & 2 /* LOCK_EX */) k.tipo = 1;
    else if (come & 1 /* LOCK_SH */) k.tipo = 0;
    else { errno = EINVAL; return -1; }
    k.pid = 0; k.inizio = 0; k.lung = 0;
    return luc_chiedi(fd, (come & 4 /* LOCK_NB */) ? 6 : 7, 0, &k);
}

/* lockf (POSIX, XSI): write locks of fcntl from the current offset for
 * `lung` bytes (0: to the end and past it, negative: the bytes before);
 * F_TEST says EACCES when another process holds a part, as glibc. libcups
 * locks its files with it (D58: OpenJDK's printing). */
static int lockf_lungo(int fd, int cmd, long long lung)
{
    KFlock k;
    int    r;

    k.tipo = 1 /* F_WRLCK */; k.pid = 0; k.inizio = 0; k.lung = lung;
    switch (cmd) {
    case 0 /* F_ULOCK */: k.tipo = 2; return luc_chiedi(fd, 6, 1, &k);
    case 1 /* F_LOCK */:  return luc_chiedi(fd, 7, 1, &k);
    case 2 /* F_TLOCK */: return luc_chiedi(fd, 6, 1, &k);
    case 3 /* F_TEST */:
        r = luc_chiedi(fd, 5 /* F_GETLK */, 1, &k);
        if (r < 0) return r;
        if (k.tipo == 2 /* F_UNLCK */ || k.pid == getpid()) return 0;
        errno = EACCES;
        return -1;
    default:
        errno = EINVAL;
        return -1;
    }
}

/* lockf64: the same with a 64-bit length (_FILE_OFFSET_BITS=64 at 32 bit) */
int lockf(int fd, int cmd, long lung) { return lockf_lungo(fd, cmd, lung); }
int lockf64(int fd, int cmd, long long lung) { return lockf_lungo(fd, cmd, lung); }

int posix_madvise(void *addr, size_t lung, int consiglio)
{
    (void)addr; (void)lung; (void)consiglio;
    return 0;
}

/* I limiti che ci sono per costruzione: vedi <sys/resource.h>. */
int getrlimit(int risorsa, struct rlimit *r)
{
    if (!r) { errno = EFAULT; return -1; }
    switch (risorsa) {
    case 3:  r->rlim_cur = r->rlim_max = 8ul * 1024 * 1024; return 0;   /* RLIMIT_STACK: USER_STACK_MAX (0.229) */
    case 7: {
        /* RLIMIT_NOFILE: the kernel's since 0.281 (SYS_FD_LIMITE: fdmax in
         * kernel.cfg, or from the RAM). An older kernel: 4096, every number
         * there was (files below 128, sockets 1024-2047, shm, epoll). */
        unsigned int l[2];

        if (_syscall2(SYS_FD_LIMITE, 0, (uintptr_t)l) == 0) {
            r->rlim_cur = l[0];
            r->rlim_max = l[1];
        } else r->rlim_cur = r->rlim_max = 4096ul;
        return 0;
    }
    case 8: {
        /* RLIMIT_MEMLOCK: the kernel's (0.393, memlock in kernel.cfg; root
         * none); an older kernel locks nothing and says so */
        int32_t k = _syscall3(316 /* SYS_BLOCCA */, 4, 0, 0);

        if (k == -38) r->rlim_cur = r->rlim_max = 0;
        else if ((uint32_t)k == 0xFFFFFFFFu) r->rlim_cur = r->rlim_max = ~0ul;
        else r->rlim_cur = r->rlim_max = (unsigned long)(uint32_t)k * 1024ul;
        return 0;
    }
    case 0: case 1: case 2: case 4: case 5: case 6: case 9:
        r->rlim_cur = r->rlim_max = ~0ul;                      /* RLIM_INFINITY */
        return 0;
    default: errno = EINVAL; return -1;
    }
}

int setrlimit(int risorsa, const struct rlimit *r)
{
    struct rlimit ora;

    if (getrlimit(risorsa, &ora) != 0) return -1;
    if (!r) { errno = EFAULT; return -1; }
    if (risorsa == 7 /* RLIMIT_NOFILE */) {
        /* the kernel keeps it (0.281): lower freely, raise cur up to max,
         * max only as root and up to fdmax */
        unsigned int l[2];
        int32_t      e;

        l[0] = r->rlim_cur > 0xFFFFFFFFul ? 0xFFFFFFFFu : (unsigned int)r->rlim_cur;
        l[1] = r->rlim_max > 0xFFFFFFFFul ? 0xFFFFFFFFu : (unsigned int)r->rlim_max;
        e = _syscall2(SYS_FD_LIMITE, 1, (uintptr_t)l);
        if (e != -38 /* ENOSYS: an older kernel, as below */) return (int)err_posix(e);
    }
    if (r->rlim_cur > ora.rlim_max || r->rlim_max > ora.rlim_max) {
        errno = 1;                                   /* EPERM: non si allarga */
        return -1;
    }
    return 0;                                        /* stringere: si accetta e basta */
}

/* ! LA VARIANTE «LOCALE» DI __stack_chk_fail: GCC su i386 la chiama nel
 * codice non-PIC compilato con -fstack-protector (lo fa Firefox). Fa la stessa
 * cosa: il canarino e' rotto, il programma finisce. */
void __stack_chk_fail(void);
__attribute__((visibility("hidden"))) void __stack_chk_fail_local(void)
{
    __stack_chk_fail();
}

/* =============================================================================
 * ! LE ATOMICHE A 64 BIT (@EXILLA-JS, 30 settembre 2026). Senza SSE non c'e'
 * un'istruzione che legga otto byte in un colpo, e GCC chiama queste funzioni
 * di libatomic, che la toolchain non ha (--disable-libatomic). Sono tutte
 * sopra `lock cmpxchg8b`, che il Pentium ha: si confronta e si scambia finche'
 * nessuno si e' messo in mezzo. Il nome e' dato con asm: con il nome vero GCC
 * le prenderebbe per le sue funzioni interne e protesterebbe per la firma.
 * ============================================================================= */
#if !defined(__x86_64__)     /* a 64 bit sono un'istruzione, e GCC la scrive da solo */
typedef unsigned long long u64_at;

static u64_at cas8(volatile u64_at *p, u64_at atteso, u64_at nuovo)
{
    __asm__ __volatile__("lock; cmpxchg8b %1"
                         : "+A"(atteso), "+m"(*p)
                         : "b"((unsigned int)nuovo), "c"((unsigned int)(nuovo >> 32))
                         : "memory", "cc");
    return atteso;                          /* cio' che c'era */
}

u64_at at_load8(const volatile void *p, int m) __asm__("__atomic_load_8");
u64_at at_load8(const volatile void *p, int m)
{
    (void)m;
    return cas8((volatile u64_at *)p, 0, 0);
}

u64_at at_xchg8(volatile void *p, u64_at v, int m) __asm__("__atomic_exchange_8");
u64_at at_xchg8(volatile void *p, u64_at v, int m)
{
    u64_at vecchio = *(volatile u64_at *)p, visto;

    (void)m;
    while ((visto = cas8((volatile u64_at *)p, vecchio, v)) != vecchio) vecchio = visto;
    return vecchio;
}

void at_store8(volatile void *p, u64_at v, int m) __asm__("__atomic_store_8");
void at_store8(volatile void *p, u64_at v, int m)
{
    at_xchg8(p, v, m);
}

_Bool at_cmpxchg8(volatile void *p, void *atteso, u64_at v, _Bool debole, int ms, int mf)
    __asm__("__atomic_compare_exchange_8");
_Bool at_cmpxchg8(volatile void *p, void *atteso, u64_at v, _Bool debole, int ms, int mf)
{
    u64_at a = *(u64_at *)atteso;
    u64_at visto = cas8((volatile u64_at *)p, a, v);

    (void)debole; (void)ms; (void)mf;
    if (visto == a) return 1;
    *(u64_at *)atteso = visto;
    return 0;
}

#define AT_OP8(nome, simbolo, espr, rende)                              \
    u64_at nome(volatile void *p, u64_at v, int m) __asm__(simbolo);    \
    u64_at nome(volatile void *p, u64_at v, int m)                      \
    {                                                                   \
        u64_at vecchio = *(volatile u64_at *)p, nuovo, visto;           \
        (void)m;                                                        \
        for (;;) {                                                      \
            nuovo = (espr);                                             \
            visto = cas8((volatile u64_at *)p, vecchio, nuovo);         \
            if (visto == vecchio) return (rende);                       \
            vecchio = visto;                                            \
        }                                                               \
    }
AT_OP8(at_fadd8, "__atomic_fetch_add_8", vecchio + v, vecchio)
AT_OP8(at_fsub8, "__atomic_fetch_sub_8", vecchio - v, vecchio)
AT_OP8(at_fand8, "__atomic_fetch_and_8", vecchio & v, vecchio)
AT_OP8(at_for8,  "__atomic_fetch_or_8",  vecchio | v, vecchio)
AT_OP8(at_fxor8, "__atomic_fetch_xor_8", vecchio ^ v, vecchio)
AT_OP8(at_addf8, "__atomic_add_fetch_8", vecchio + v, nuovo)
AT_OP8(at_subf8, "__atomic_sub_fetch_8", vecchio - v, nuovo)
#endif /* !__x86_64__ */

/* =============================================================================
 * POSIX a meta' (vedi <unistd.h>)
 * ============================================================================= */
int getppid(void)
{
    return (int)_syscall1(SYS_GETPPID, 0);
}

/* ! pread AND pwrite ARE ONE SYSCALL EACH (kernel 0.277, 24 October 2026).
 * They were lseek + read + lseek, and the position belongs to every thread of
 * the program: two threads reading one descriptor at once read each other's
 * place. Firefox (fonts, SQLite, the cache) got bytes from elsewhere in the
 * file - text that did not appear, «file is not a database». On an older
 * kernel (ENOSYS) the old way is kept, under one lock for the whole libc so
 * at least two pread do not cross. */
static volatile int g_pread_m = 0;

ssize_t pread(int fd, void *buf, size_t n, long pos)
{
    int32_t r;
    long    prima;

    if (pos < 0) { errno = EINVAL; return -1; }
    if (FUORI_32(pos)) return 0;                /* past any file: the end */
    r = _syscall4(SYS_PREAD, (uint32_t)fd, (uintptr_t)buf, (uint32_t)n, (uint32_t)pos);
    if (r != -38) return err_posix(r);          /* -ENOSYS: a kernel before 0.277 */
    mutex_prendi(&g_pread_m);
    prima = lseek(fd, 0, 1);                    /* SEEK_CUR */
    if (prima < 0 || lseek(fd, pos, 0) < 0) { mutex_lascia(&g_pread_m); return -1; }
    r = read(fd, buf, n);
    lseek(fd, prima, 0);
    mutex_lascia(&g_pread_m);
    return r;
}

ssize_t pwrite(int fd, const void *buf, size_t n, long pos)
{
    int32_t r;
    long    prima;

    if (pos < 0) { errno = EINVAL; return -1; }
    if (FUORI_32(pos)) { errno = EFBIG; return -1; }
    r = _syscall4(SYS_PWRITE, (uint32_t)fd, (uintptr_t)buf, (uint32_t)n, (uint32_t)pos);
    if (r != -38) return err_posix(r);
    mutex_prendi(&g_pread_m);
    prima = lseek(fd, 0, 1);
    if (prima < 0 || lseek(fd, pos, 0) < 0) { mutex_lascia(&g_pread_m); return -1; }
    r = write(fd, buf, n);
    lseek(fd, prima, 0);
    mutex_lascia(&g_pread_m);
    return r;
}

/* fsync is the kernel's since 0.284 (SYS_FSYNC): the file's volume writes
 * out what it keeps and the disk empties its write cache. Before, this
 * answered 0 at once, believing every write was already on the disk: it was
 * in the disk's cache, and on FAT in the kernel's. A kernel before 0.284
 * answers ENOSYS and gets the old behaviour. */
#define SYS_FSYNC 258
int fsync(int fd)
{
    int32_t r = _syscall1(SYS_FSYNC, (uint32_t)fd);

    if (r == -38) return fcntl(fd, 1 /* F_GETFD */) < 0 ? -1 : 0;
    return err_posix(r);
}

int fdatasync(int fd) { return fsync(fd); }

ssize_t readlink(const char *percorso, char *buf, size_t n)
{
    struct stat st;
    size_t      l = percorso ? strlen(percorso) : 0;

    /* ! THE ONLY LINKS THERE ARE: /proc/.../exe, cwd and fd/N are files that
     * hold their target, because the filesystems have no symlinks. Firefox,
     * gcc and Rust's current_exe ask for /proc/self/exe. */
    if (l > 6 && memcmp(percorso, "/proc/", 6) == 0 &&
        ((l > 4 && strcmp(percorso + l - 4, "/exe") == 0) ||
         (l > 4 && strcmp(percorso + l - 4, "/cwd") == 0) ||
         strstr(percorso, "/fd/") != NULL)) {
        int     fd = open(percorso, O_RDONLY);
        ssize_t r;

        if (fd < 0) return -1;
        r = read(fd, buf, n);
        close(fd);
        return r;
    }
    /* (0.382) the symbolic links of ext2/ext4 */
    if (percorso == NULL) { errno = EFAULT; return -1; }
    if (n == 0) { errno = EINVAL; return -1; }
    {
        int32_t r = _syscall4(SYS_COLLEGAMENTO, COLL_READLINK, (uintptr_t)percorso,
                              (uintptr_t)buf, (uint32_t)(n > 0x7fffffffu ? 0x7fffffffu : n));

        if (r != -38) return r < 0 ? (errno = -r, -1) : (ssize_t)r;
    }
    if (stat(percorso, &st) != 0) return -1;    /* a kernel before 0.382 */
    errno = EINVAL;                             /* esiste, e non e' un link */
    return -1;
}

/* (0.382) only ext2/ext4 hold links: EPERM on FAT and on the CD, as Linux
 * on vfat. The target is text, kept as given (relative stays relative). */
int symlink(const char *bersaglio, const char *p)
{
    if (bersaglio == NULL || p == NULL) { errno = EFAULT; return -1; }
    return err_posix(_syscall3(SYS_COLLEGAMENTO, COLL_SYMLINK, (uintptr_t)bersaglio, (uintptr_t)p));
}

/* (0.382) a second name for a file of the same volume (EXDEV otherwise) */
int link(const char *esistente, const char *nuovo)
{
    if (esistente == NULL || nuovo == NULL) { errno = EFAULT; return -1; }
    return err_posix(_syscall3(SYS_COLLEGAMENTO, COLL_LINK, (uintptr_t)esistente, (uintptr_t)nuovo));
}
int linkat(int a, const char *p1, int b, const char *p2, int f)
{
#ifdef EXOS_DIRFD
    char *p, *q;
    int   r;

    if (f & ~0x400) { errno = EINVAL; return -1; }
    if (!(p = at_percorso(a, p1))) return -1;
    if (!(q = at_percorso(b, p2))) { free(p); return -1; }
    if (f & 0x400) {                          /* AT_SYMLINK_FOLLOW: link what it points to */
        char *v = realpath(p, NULL);

        if (v == NULL) { free(p); free(q); return -1; }
        free(p);
        p = v;
    }
    r = link(p, q);
    free(p);
    free(q);
    return r;
#else
    (void)a; (void)p1; (void)b; (void)p2; (void)f; errno = ENOSYS; return -1;
#endif
}
int lchown(const char *p, unsigned int u, unsigned int g)   { return chown(p, u, g); }
/* ! fstat says owner 0:0 for every file (see stat_da_grezzo): giving a file
 * that same owner changes nothing anyone can see, and succeeds. It is what
 * xz, tar and cp -p do to keep the owner of what they copy (25 October 2026:
 * "xz: Cannot set the file owner"). Any other owner needs a path: ENOSYS. */
int fchown(int fd, unsigned int u, unsigned int g)
{
    struct stat st;
    int32_t r = _syscall3(SYS_FCHOWN, (uintptr_t)fd, (uintptr_t)u, (uintptr_t)g);

    /* (kernel 0.367) a terminal, (0.388) a file for real; on an older
     * kernel a file only when nothing changes */
    if (r == 0) return 0;
    if (r != -EOPNOTSUPP && r != -ENOSYS) { errno = -r; return -1; }
    if (fstat(fd, &st) != 0) return -1;
    if ((u == (unsigned int)-1 || u == st.st_uid) && (g == (unsigned int)-1 || g == st.st_gid))
        return 0;
    errno = ENOSYS;
    return -1;
}
/* chroot (kernel 0.397, SYS_CHROOT 319, vsftpd): an older kernel answers
 * ENOSYS. Root only; the current directory stays where it was. */
int chroot(const char *p)                                   { return (int)err_posix(_syscall1(319, (uintptr_t)p)); }

/* mknod, mkfifo (kernel 0.388, SYS_MKNOD 302): see libc.h; an older kernel
 * answers ENOSYS. The device number has no use: EX-OS makes no device nodes. */
int mknod(const char *p, mode_t m, dev_t d)
{
    (void)d;
    return (int)err_posix(_syscall2(302, (uintptr_t)p, (uint32_t)m));
}
int mkfifo(const char *p, mode_t m)                         { return mknod(p, (m & 07777u) | 0010000u, 0); }
#ifdef EXOS_DIRFD
int mknodat(int dirfd, const char *path, mode_t m, dev_t d)
{
    char *p;
    int   r;

    if (!(p = at_percorso(dirfd, path))) return -1;
    r = mknod(p, m, d);
    free(p);
    return r;
}
int mkfifoat(int dirfd, const char *path, mode_t m)         { return mknodat(dirfd, path, (m & 07777u) | 0010000u, 0); }
#endif /* EXOS_DIRFD */

/* extended attributes (kernel 0.388, SYS_XATTR 303): <sys/xattr.h>; the
 * request is the kernel's XattrChiesta, the same at 32 and 64 bit. On FAT
 * and older kernels ENOTSUP (ENOSYS becomes it), as Linux on a filesystem
 * without them. */
struct xa_chiesta {
    uint32_t op;
    int32_t  fd;
    uint32_t segui, flags;
    uint64_t percorso, nome, buf, dim;
};

static ssize_t xa_chiedi(int op, int fd, int segui, const char *p, const char *n,
                         const void *buf, size_t dim, int flags)
{
    struct xa_chiesta c;
    int32_t r;

    c.op = (uint32_t)op;  c.fd = fd;  c.segui = (uint32_t)segui;  c.flags = (uint32_t)flags;
    c.percorso = (uintptr_t)p;  c.nome = (uintptr_t)n;  c.buf = (uintptr_t)buf;  c.dim = dim;
    r = _syscall1(303, (uintptr_t)&c);
    if (r == -ENOSYS) r = -EOPNOTSUPP;
    return (ssize_t)err_posix(r);
}

ssize_t getxattr(const char *p, const char *n, void *v, size_t s)        { return xa_chiedi(0, -1, 1, p, n, v, s, 0); }
ssize_t lgetxattr(const char *p, const char *n, void *v, size_t s)       { return xa_chiedi(0, -1, 0, p, n, v, s, 0); }
ssize_t fgetxattr(int fd, const char *n, void *v, size_t s)              { return xa_chiedi(0, fd, 1, NULL, n, v, s, 0); }
int setxattr(const char *p, const char *n, const void *v, size_t s, int f)  { return (int)xa_chiedi(1, -1, 1, p, n, v, s, f); }
int lsetxattr(const char *p, const char *n, const void *v, size_t s, int f) { return (int)xa_chiedi(1, -1, 0, p, n, v, s, f); }
int fsetxattr(int fd, const char *n, const void *v, size_t s, int f)        { return (int)xa_chiedi(1, fd, 1, NULL, n, v, s, f); }
ssize_t listxattr(const char *p, char *l, size_t s)                      { return xa_chiedi(2, -1, 1, p, NULL, l, s, 0); }
ssize_t llistxattr(const char *p, char *l, size_t s)                     { return xa_chiedi(2, -1, 0, p, NULL, l, s, 0); }
ssize_t flistxattr(int fd, char *l, size_t s)                            { return xa_chiedi(2, fd, 1, NULL, NULL, l, s, 0); }
int removexattr(const char *p, const char *n)                            { return (int)xa_chiedi(3, -1, 1, p, n, NULL, 0, 0); }
int lremovexattr(const char *p, const char *n)                           { return (int)xa_chiedi(3, -1, 0, p, n, NULL, 0, 0); }
int fremovexattr(int fd, const char *n)                                  { return (int)xa_chiedi(3, fd, 1, NULL, n, NULL, 0, 0); }

/* =============================================================================
 * Per NSPR (@EXILLA-NSPR, 30 settembre 2026): execve, uname, i protocolli,
 * gethostbyaddr. Vedi libc.h e <sys/utsname.h>.
 * ============================================================================= */
int execve(const char *percorso, char *const argv[], char *const envp[])
{
    return err_posix(_syscall3(SYS_EXEC, (uintptr_t)percorso, (uintptr_t)argv,
                               (uintptr_t)envp));
}

struct utsname { char sysname[65], nodename[65], release[65], version[65], machine[65]; };

int uname(struct utsname *u)
{
    const char *n = getenv("HOSTNAME"), *v = getenv("OSVER");

    if (!u) { errno = EFAULT; return -1; }
    memset(u, 0, sizeof(*u));
    strcpy(u->sysname, "EX-OS");
    strncpy(u->nodename, (n && *n) ? n : "exos", 64);
    strncpy(u->release, (v && *v) ? v : "0", 64);
    strcpy(u->version, "EX-OS");
    strcpy(u->machine, "i386");
    return 0;
}

int h_errno = 0;

const char *hstrerror(int e)
{
    switch (e) {
    case 1:  return "nome sconosciuto";
    case 2:  return "il DNS non risponde, riprovare";
    case 3:  return "errore del DNS";
    case 4:  return "il nome non ha un indirizzo";
    default: return "errore di risoluzione";
    }
}

struct protoent { char *p_name; char **p_aliases; int p_proto; };

static struct protoent *protocollo(const char *nome, int numero)
{
    static char           *niente[1] = { 0 };
    static struct protoent p;
    static const struct { const char *nome; int n; } noti[] = {
        { "ip", 0 }, { "icmp", 1 }, { "tcp", 6 }, { "udp", 17 },
    };
    unsigned int i;

    for (i = 0; i < sizeof(noti) / sizeof(noti[0]); i++)
        if ((nome && strcmp(nome, noti[i].nome) == 0) || (!nome && numero == noti[i].n)) {
            p.p_name = (char *)noti[i].nome;
            p.p_aliases = niente;
            p.p_proto = noti[i].n;
            return &p;
        }
    return NULL;
}

struct protoent *getprotobyname(const char *nome)  { return nome ? protocollo(nome, -1) : NULL; }
struct protoent *getprotobynumber(int numero)      { return protocollo(NULL, numero); }

/* =============================================================================
 * Per NSS e SQLite (@EXILLA-NSS): utimes, syslog, termios. Vedi gli header.
 * ============================================================================= */
/* utimes, futimes, lutimes: the BSD forms, microseconds. See tempi_k. */
static int tempi_tv(const char *path, int fd, const struct timeval tv[2])
{
    struct timespec ts[2];

    if (!tv) return tempi_k(path, fd, NULL, 1);
    if (tv[0].tv_usec < 0 || tv[0].tv_usec > 999999 ||
        tv[1].tv_usec < 0 || tv[1].tv_usec > 999999) { errno = EINVAL; return -1; }
    ts[0].tv_sec = tv[0].tv_sec; ts[0].tv_nsec = tv[0].tv_usec * 1000l;
    ts[1].tv_sec = tv[1].tv_sec; ts[1].tv_nsec = tv[1].tv_usec * 1000l;
    return tempi_k(path, fd, ts, 1);
}

int utimes(const char *percorso, const struct timeval tempi[2])
{
    if (!percorso) { errno = EFAULT; return -1; }
    return tempi_tv(percorso, -1, tempi);
}

int futimes(int fd, const struct timeval tempi[2]) { return tempi_tv(NULL, fd, tempi); }
int lutimes(const char *percorso, const struct timeval tempi[2]) { return utimes(percorso, tempi); }

static char g_syslog_nome[32] = "";

/* setlogmask: 0 only asks. All on by default, as POSIX says. */
static int g_syslog_maschera = 0xFF;

int setlogmask(int maschera)
{
    int prima = g_syslog_maschera;

    if (maschera != 0) g_syslog_maschera = maschera;
    return prima;
}

void openlog(const char *nome, int opzioni, int servizio)
{
    (void)opzioni; (void)servizio;
    strncpy(g_syslog_nome, nome ? nome : "", sizeof(g_syslog_nome) - 1);
}

void vsyslog(int priorita, const char *fmt, __builtin_va_list ap)
{
    char riga[200];
    int  n = 0;

    if (!(g_syslog_maschera & (1 << (priorita & 7)))) return;
    if (g_syslog_nome[0]) n = snprintf(riga, sizeof(riga), "%s: ", g_syslog_nome);
    vsnprintf(riga + n, sizeof(riga) - (size_t)n, fmt, ap);
    log_seriale(riga);
}

void syslog(int priorita, const char *fmt, ...)
{
    __builtin_va_list ap;

    __builtin_va_start(ap, fmt);
    vsyslog(priorita, fmt, ap);
    __builtin_va_end(ap);
}

void closelog(void) { g_syslog_nome[0] = '\0'; }

/* Columns of a character: enough for terminals; combining marks 0, the wide
 * East Asian blocks 2, control characters -1. */
int wcwidth(wchar_t c)
{
    unsigned long u = (unsigned long)c;

    if (u == 0) return 0;
    if (u < 32 || (u >= 0x7F && u < 0xA0)) return -1;
    if ((u >= 0x300 && u <= 0x36F) || (u >= 0x200B && u <= 0x200F) ||
        (u >= 0xFE00 && u <= 0xFE0F)) return 0;
    if ((u >= 0x1100 && u <= 0x115F) || (u >= 0x2E80 && u <= 0xA4CF) ||
        (u >= 0xAC00 && u <= 0xD7A3) || (u >= 0xF900 && u <= 0xFAFF) ||
        (u >= 0xFE30 && u <= 0xFE6F) || (u >= 0xFF00 && u <= 0xFF60) ||
        (u >= 0xFFE0 && u <= 0xFFE6) || (u >= 0x1F300 && u <= 0x1FAFF) ||
        (u >= 0x20000 && u <= 0x3FFFD)) return 2;
    return 1;
}

/* (18/11/2026, VLC's ncurses interface) the columns of n characters, or -1
 * if one of them cannot be printed */
int wcswidth(const wchar_t *s, size_t n)
{
    int t = 0, w;

    for (; s && n > 0 && *s; s++, n--) {
        if ((w = wcwidth(*s)) < 0) return -1;
        t += w;
    }
    return t;
}

/* =============================================================================
 * termios — the modes of a terminal, from kernel 0.279 (see <termios.h>)
 *
 * ! THE STRUCTURE TRAVELS AS IT IS: the kernel keeps the same four words and
 * NCCS bytes (PtyTermios in kernel/include/pty.h), with Linux's values.
 * ! ON AN OLDER KERNEL the ioctl says ENOTTY or ENOSYS, and so does
 * tcgetattr: «not a terminal», which is what the callers already handled.
 * The speeds are a convention: a pty has none, and B38400 is what it says.
 * ============================================================================= */
/* ! REPEATED BY HAND, as the rest of this file does (see the head): they
 * must match lib/include/termios.h and PtyTermios in kernel/include/pty.h. */
typedef unsigned int  tcflag_t;
typedef unsigned char cc_t;
typedef unsigned int  speed_t;
struct termios { tcflag_t c_iflag, c_oflag, c_cflag, c_lflag; cc_t c_cc[20]; };
#define TCSANOW   0
#define TCSAFLUSH 2
#define TCIFLUSH  0
#define TCIOFLUSH 2
#define VTIME     5
#define VMIN      6
#define IGNBRK  0x0001
#define BRKINT  0x0002
#define PARMRK  0x0008
#define ISTRIP  0x0020
#define INLCR   0x0040
#define IGNCR   0x0080
#define ICRNL   0x0100
#define IXON    0x0400
#define OPOST   0x0001
#define CBAUD   0x100F
#define CSIZE   0x0030
#define CS8     0x0030
#define PARENB  0x0100
#define ISIG    0x0001
#define ICANON  0x0002
#define ECHO    0x0008
#define ECHONL  0x0040
#define IEXTEN  0x8000
int isatty(int fd);

int tcgetattr(int fd, struct termios *t)
{
    int r = ioctl(fd, 0x5401 /* TCGETS */, t);
    if (r < 0 && errno == ENOSYS) errno = ENOTTY;
    return r < 0 ? -1 : 0;
}

int tcsetattr(int fd, int come, const struct termios *t)
{
    int r;
    if (come < TCSANOW || come > TCSAFLUSH) { errno = EINVAL; return -1; }
    r = ioctl(fd, 0x5402 + (unsigned)come /* TCSETS, TCSETSW, TCSETSF */, (void *)t);
    if (r < 0 && errno == ENOSYS) errno = ENOTTY;
    return r < 0 ? -1 : 0;
}

int tcflush(int fd, int coda)
{
    if (coda < TCIFLUSH || coda > TCIOFLUSH) { errno = EINVAL; return -1; }
    return ioctl(fd, 0x540B /* TCFLSH */, (void *)(uintptr_t)coda) < 0 ? -1 : 0;
}

/* Nothing waits in a pty or on the console: what is written is gone. */
int tcdrain(int fd)                 { return isatty(fd) ? 0 : -1; }
int tcflow(int fd, int azione)      { (void)azione; return isatty(fd) ? 0 : -1; }
int tcsendbreak(int fd, int durata) { (void)durata; return isatty(fd) ? 0 : -1; }

void cfmakeraw(struct termios *t)
{
    t->c_iflag &= ~(tcflag_t)(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON);
    t->c_oflag &= ~(tcflag_t)OPOST;
    t->c_lflag &= ~(tcflag_t)(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
    t->c_cflag &= ~(tcflag_t)(CSIZE | PARENB);
    t->c_cflag |= CS8;
    t->c_cc[VMIN]  = 1;
    t->c_cc[VTIME] = 0;
}

speed_t cfgetispeed(const struct termios *t) { return t->c_cflag & CBAUD; }
speed_t cfgetospeed(const struct termios *t) { return t->c_cflag & CBAUD; }
int cfsetospeed(struct termios *t, speed_t v)
{
    if (v & ~(speed_t)CBAUD) { errno = EINVAL; return -1; }
    t->c_cflag = (t->c_cflag & ~(tcflag_t)CBAUD) | v;
    return 0;
}
int cfsetispeed(struct termios *t, speed_t v) { return v ? cfsetospeed(t, v) : 0; }
int cfsetspeed(struct termios *t, speed_t v)  { return cfsetospeed(t, v); }

/* ! NO PROCESS GROUPS ON EX-OS: the foreground of a terminal is the pid
 * pty_ctl(PTY_CTL_FG) named. These answer with the caller, which is what a
 * program that asks «am I in the foreground?» needs to go on. */
int tcgetpgrp(int fd) { return isatty(fd) ? getpid() : -1; }
int tcsetpgrp(int fd, int pgrp) { (void)pgrp; return isatty(fd) ? 0 : -1; }
int tcgetsid(int fd)  { return isatty(fd) ? getpid() : -1; }

/* The name of a terminal. (kernel 0.318) A pseudo-terminal has one: the
 * slave of pair N is /dev/pts/N, a master /dev/ptmx (as Linux says), which
 * the kernel tells with PTY_EXOS_QUALE (0x54E0, (N << 1) | master). The
 * console has none in the file system: "/dev/tty", POSIX's name for "my
 * terminal". ENOTTY for what is not a terminal. */
int ttyname_r(int fd, char *buf, size_t n)
{
    char nome[24];
    int  q;
    size_t l;

    if (!isatty(fd)) return ENOTTY;
    q = ioctl(fd, 0x54E0 /* PTY_EXOS_QUALE */, (void *)0);
    if (q >= 0 && (q & 1))  strcpy(nome, "/dev/ptmx");
    else if (q >= 0)        snprintf(nome, sizeof nome, "/dev/pts/%d", q >> 1);
    else                    strcpy(nome, "/dev/tty");
    l = strlen(nome) + 1;
    if (n < l) return ERANGE;
    memcpy(buf, nome, l);
    return 0;
}
char *ttyname(int fd)
{
    static char nome[24];
    int e = ttyname_r(fd, nome, sizeof nome);

    if (e) { errno = e; return NULL; }
    return nome;
}

/* posix_openpt, grantpt, unlockpt, ptsname (kernel 0.318): the master
 * from /dev/ptmx, the slave by its name /dev/pts/N (TIOCGPTN), locked until
 * unlockpt (TIOCSPTLCK), as on Linux. grantpt has nothing to do: there are
 * no owners of terminals here. */
int posix_openpt(int flag)
{
    return open("/dev/ptmx", flag);
}
int getpt(void) { return posix_openpt(0x0002 /* O_RDWR */); }

int grantpt(int fd)
{
    unsigned int n;

    /* only a master: EINVAL otherwise, as POSIX says */
    if (ioctl(fd, 0x80045430u /* TIOCGPTN */, &n) < 0) { errno = EINVAL; return -1; }
    return 0;
}

int unlockpt(int fd)
{
    int zero = 0;

    if (ioctl(fd, 0x40045431u /* TIOCSPTLCK */, &zero) < 0) { errno = EINVAL; return -1; }
    return 0;
}

int ptsname_r(int fd, char *buf, size_t dim)
{
    unsigned int n;
    char nome[24];
    size_t l;

    if (!buf) return EINVAL;
    if (ioctl(fd, 0x80045430u /* TIOCGPTN */, &n) < 0) return ENOTTY;
    snprintf(nome, sizeof nome, "/dev/pts/%u", n);
    l = strlen(nome) + 1;
    if (dim < l) return ERANGE;
    memcpy(buf, nome, l);
    return 0;
}

char *ptsname(int fd)
{
    static char nome[24];
    int e = ptsname_r(fd, nome, sizeof nome);

    if (e) { errno = e; return NULL; }
    return nome;
}

/* <pty.h> (glibc), <util.h> and <libutil.h> (BSD): openpty, login_tty,
 * forkpty, for terminals and for whoever drives a program through a pty
 * (script, expect, a terminal window, Qt's KPty). On top of SYS_PTY_APRI,
 * which gives both ends at once; `nome` gets the slave's name, /dev/pts/N
 * (kernel 0.318; before it "/dev/tty"). */
struct termios;
struct winsize;
int fork(void);
int setsid(void);
int openpty(int *master, int *slave, char *nome, const struct termios *t,
            const struct winsize *w)
{
    int fd[2];

    if (!master || !slave) { errno = EINVAL; return -1; }
    if (err_posix(pty_apri(fd)) < 0) return -1;
    if (t && tcsetattr(fd[1], 0 /* TCSANOW */, t) < 0) goto male;
    if (w && ioctl(fd[1], 0x5414 /* TIOCSWINSZ */, (void *)w) < 0) goto male;
    /* ! NO SIZE IS GIVEN FOR `nome`: BSD's interface; 24 bytes is what a
     * /dev/pts/N name can take, and every caller has at least 16 */
    if (nome && ttyname_r(fd[1], nome, 24) != 0) memcpy(nome, "/dev/tty", 9);
    *master = fd[0];
    *slave  = fd[1];
    return 0;
male:
    {
        int e = errno;
        close(fd[0]);
        close(fd[1]);
        errno = e;
    }
    return -1;
}

/* The slave becomes the standard input, output and error of this process,
 * which leads its own session (setsid: on EX-OS every process does). */
int login_tty(int fd)
{
    setsid();
    if (dup2(fd, 0) < 0 || dup2(fd, 1) < 0 || dup2(fd, 2) < 0) return -1;
    if (fd > 2) close(fd);
    return 0;
}

int forkpty(int *master, char *nome, const struct termios *t,
            const struct winsize *w)
{
    int m, sl, pid;

    if (openpty(&m, &sl, nome, t, w) < 0) return -1;
    pid = fork();
    if (pid < 0) {
        int e = errno;
        close(m);
        close(sl);
        errno = e;
        return -1;
    }
    if (pid == 0) {                     /* the child: its terminal is the slave */
        close(m);
        if (login_tty(sl) < 0) _exit(1);
        return 0;
    }
    /* ! THE PARENT TELLS THE PTY WHO Ctrl+C INTERRUPTS: EX-OS has no process
     * groups, PTY_CTL_FG is how a ^C written on the master reaches the child */
    pty_ctl(m, 1 /* PTY_CTL_FG */, (unsigned int)pid);
    close(sl);
    *master = m;
    return pid;
}

/* =============================================================================
 * fork, vfork, pthread_atfork (kernel 0.313, voce 33)
 *
 * SYS_FORK copies the process copy-on-write; what the kernel cannot know is
 * the libc's own state, and that is done here:
 *
 *   the locks      malloc's, the stream list's, the thread table's, the
 *                  loader's (dlopen, its TLS table) are TAKEN before the call
 *                  and let go after it, on both sides. The child has only the
 *                  thread that called fork: a lock another thread held at
 *                  that moment would stay held for ever in the child, and its
 *                  first malloc would wait for nobody.
 *   the streams    each FILE's own lock is NOT taken (see flussi_nel_figlio):
 *                  in the child the ones other threads held are freed.
 *   the threads    in the child the table keeps only the caller; the others
 *                  do not exist there (their stacks do, unused). The caller's
 *                  entry gets its new tid. Their errno places go too.
 *   getpid()       remembered after the first call: forgotten in the child.
 *   the handlers   pthread_atfork: `prima` newest first before, `genitore`
 *                  and `figlio` oldest first after (POSIX). A growing table.
 *
 * ! THE ORDER OF THE LOCKS IS ALWAYS THIS ONE (atfork, loader, its TLS, environment,
 * streams, threads, heap): a fork that took them in another order than a
 * thread that holds one and waits for the next would wait for ever.
 * ============================================================================= */
typedef struct {
    void (*prima)(void);
    void (*genitore)(void);
    void (*figlio)(void);
} AtFork;
static AtFork      *g_atfork       = NULL;
static int          g_atfork_n     = 0;
static int          g_atfork_posti = 0;
static volatile int g_atfork_m     = 0;

int pthread_atfork(void (*prima)(void), void (*genitore)(void), void (*figlio)(void))
{
    mutex_prendi(&g_atfork_m);
    if (g_atfork_n == g_atfork_posti) {
        int     posti = g_atfork_posti ? g_atfork_posti * 2 : 8;
        AtFork *n     = (AtFork *)realloc(g_atfork, (size_t)posti * sizeof(AtFork));

        if (n == NULL) { mutex_lascia(&g_atfork_m); return ENOMEM; }
        g_atfork       = n;
        g_atfork_posti = posti;
    }
    g_atfork[g_atfork_n].prima    = prima;
    g_atfork[g_atfork_n].genitore = genitore;
    g_atfork[g_atfork_n].figlio   = figlio;
    g_atfork_n++;
    mutex_lascia(&g_atfork_m);
    return 0;
}

/* The child: only this thread exists (see above). */
static void fork_nel_figlio(void)
{
    unsigned int tp = tp_mio();
    FiliBlocco  *b;
    ErrnoBlocco *e;
    int          i;

    g_mio_pid = 0;
    for (b = &g_fili; b; b = b->succ)
        for (i = 0; i < PTHREAD_FILI; i++) {
            if (!b->f[i].usato) continue;
            if (tp != 0 && (unsigned int)b->f[i].tp == tp) {
                b->f[i].tid = filo_id();
                continue;
            }
            b->f[i].usato = 0;
            b->f[i].tp    = 0;
        }
    for (e = &g_errno_posti; e; e = e->succ)
        for (i = 0; i < ERRNO_POSTI; i++)
            if (e->p[i].tp != 0 && (unsigned int)e->p[i].tp != tp) {
                e->p[i].tp     = 0;
                e->p[i].valore = 0;
            }
    if (g_prese_figlio) g_prese_figlio();   /* the sockets: prese_nel_figlio */
}

int fork(void)
{
    int          r, i;
    int          attesa[2] = { -1, -1 };    /* the sockets: see prese_al_figlio */
    unsigned int io = flusso_chi();         /* the streams: flussi_nel_figlio */

    if (g_prese_padre != NULL && pipe(attesa) != 0) attesa[0] = attesa[1] = -1;
    mutex_prendi(&g_atfork_m);
    for (i = g_atfork_n - 1; i >= 0; i--)
        if (g_atfork[i].prima) g_atfork[i].prima();
#ifndef EXOS_LIBC_SO
    dl_prendi();
    mutex_prendi(&g_dl_tls_lucchetto);
#endif
    mutex_prendi(&g_env_m);             /* after the loader: dlopen calls getenv */
    mutex_prendi(&g_tubi_m);            /* popen's list: realloc inside, before the heap */
    mutex_prendi(&g_flussi_m);
    mutex_prendi(&g_fili_m);
    mutex_prendi(&g_heap_lucchetto);

    r = _syscall1(SYS_FORK, 0);

    if (r == 0) {
        /* nobody else is in this process to wait on them: just free */
        g_heap_lucchetto = 0;
        g_fili_m         = 0;
        flussi_nel_figlio(io);
        g_flussi_m       = 0;
        g_env_m          = 0;
        g_env_conf_m     = 0;
        g_tubi_m         = 0;
#ifndef EXOS_LIBC_SO
        g_dl_tls_lucchetto = 0;
        g_dl_lucchetto     = 0;
        g_dl_padrone       = 0;
        g_dl_conta         = 0;
#endif
        fork_nel_figlio();
        if (attesa[0] >= 0) {
            char c;

            close(attesa[1]);
            while (read(attesa[0], &c, 1) < 0 && errno == EINTR) { }
            close(attesa[0]);
        }
        g_atfork_m = 0;
        for (i = 0; i < g_atfork_n; i++)
            if (g_atfork[i].figlio) g_atfork[i].figlio();
        return 0;
    }

    mutex_lascia(&g_heap_lucchetto);
    mutex_lascia(&g_fili_m);
    mutex_lascia(&g_flussi_m);
    mutex_lascia(&g_tubi_m);
    mutex_lascia(&g_env_m);
#ifndef EXOS_LIBC_SO
    mutex_lascia(&g_dl_tls_lucchetto);
    dl_lascia();
#endif
    /* ! WITHOUT THE PIPE (no descriptor free) the child still gets its
     * sockets: it skipped them before (voce 180 C) and the child could use
     * none; now it only does not wait, and a request sent before the parent
     * is done may be refused once. */
    if (r > 0 && g_prese_padre != NULL) g_prese_padre(r);
    if (attesa[0] >= 0) {
        if (r > 0) (void)write(attesa[1], "", 1);
        close(attesa[0]);
        close(attesa[1]);
    }
    for (i = 0; i < g_atfork_n; i++)
        if (g_atfork[i].genitore) g_atfork[i].genitore();
    mutex_lascia(&g_atfork_m);

    if (r < 0) {
        /* a kernel before 0.313: the syscall does not exist (-ENOSYS) */
        errno = -r;
        return -1;
    }
    return r;
}

pid_t vfork(void) { return fork(); }

#if defined(EXOS_LIBC_SO) || !defined(EXOS_LIBC_PORTATI)
/* syscall() alla Linux: solo gettid, che su EX-OS e' il pid del filo. The
 * libc for ported software and ld-exos.so answer Linux's numbers (D45):
 * lib/libc_linux.c */
long syscall(long numero, ...)
{
    if (numero == 224) return filo_id();             /* SYS_gettid */
    errno = ENOSYS;
    return -1;
}
#endif

/* basename/dirname di POSIX: vedi <libgen.h>. */
char *basename(char *p)
{
    static char punto[] = ".";
    size_t      n;
    char       *b;

    if (!p || !*p) return punto;
    n = strlen(p);
    while (n > 1 && p[n - 1] == '/') p[--n] = '\0';
    b = strrchr(p, '/');
    return (b && b[1]) ? b + 1 : p;
}

char *dirname(char *p)
{
    static char punto[] = ".";
    size_t      n;

    if (!p || !*p) return punto;
    n = strlen(p);
    while (n > 1 && p[n - 1] == '/') n--;              /* le «/» in fondo */
    while (n > 0 && p[n - 1] != '/') n--;              /* l'ultimo nome */
    if (n == 0) return punto;
    while (n > 1 && p[n - 1] == '/') n--;              /* le «/» prima del nome */
    p[n] = '\0';
    return p;
}

/* fputwc, fputws — la stdio larga, quanto ne chiede fmt (dentro le stringhe
 * di Gecko, xpcom/string). Latin-1 come il resto: un carattere che non ci
 * sta diventa '?', perche' lo stream e' di byte e mezza riga persa e' peggio
 * di un punto interrogativo. */
wint_t fputwc(wchar_t c, FILE *f)
{
    unsigned char b = (unsigned int)c > 0xFFu ? '?' : (unsigned char)c;

    return fputc(b, f) == EOF ? WEOF : (wint_t)c;
}

int fputws(const wchar_t *s, FILE *f)
{
    int r = 0;

    flockfile(f);
    for (; *s; s++) {
        if (fputwc(*s, f) == WEOF) { r = -1; break; }
    }
    funlockfile(f);
    return r;
}

/* =============================================================================
 * La stdio larga e i suoi dintorni (30 settembre 2026, tappa 6 di Exilla)
 *
 * ! LA libstdc++ ACCENDE wchar_t SOLO SE <wchar.h> DICHIARA TUTTO QUESTO: il
 * suo configure prova ogni nome, e al primo che manca spegne std::wstring,
 * std::wostream e compagni. Gecko li usa nel suo nucleo (fmt dentro
 * xpcom/string). Latin-1 come il resto della parte larga: un carattere
 * largo e' un byte dello stream.
 *
 * ! LE scanf LARGHE LEGGONO IN STRETTO: il testo e il formato si
 * convertono in Latin-1 e decide vsscanf. Vale per i numeri e le parole;
 * %ls e %lc scriverebbero byte dove il chiamante aspetta wchar_t, quindi non
 * si usano (non li usa nessuno di cio' che gira qui).
 * ============================================================================= */
/* in UTF-8 a byte is a character only below 0x80 */
wint_t btowc(int c)
{
    if (c == EOF) return WEOF;
    if (mb_utf8() && (unsigned char)c >= 0x80) return WEOF;
    return (wint_t)(unsigned char)c;
}
int wctob(wint_t c)
{
    if (c == WEOF || (unsigned int)c > (mb_utf8() ? 0x7Fu : 0xFFu)) return EOF;
    return (int)c;
}
int    mbsinit(const mbstate_t *stato) { return stato == NULL || stato->__st == 0; }
static mbstate_t g_mbrlen_st;
size_t mbrlen(const char *s, size_t n, mbstate_t *stato)
{
    return mbrtowc(0, s, n, stato ? stato : &g_mbrlen_st);
}

wint_t fgetwc(FILE *f) { int c = fgetc(f); return c == EOF ? WEOF : (wint_t)(unsigned char)c; }
wint_t getwc(FILE *f) { return fgetwc(f); }
wint_t getwchar(void) { return fgetwc(stdin); }
wint_t ungetwc(wint_t c, FILE *f)
{
    if (c == WEOF || (unsigned int)c > 0xFFu) return WEOF;
    return ungetc((int)c, f) == EOF ? WEOF : c;
}
wint_t putwc(wchar_t c, FILE *f) { return fputwc(c, f); }
wint_t putwchar(wchar_t c) { return fputwc(c, stdout); }

wchar_t *fgetws(wchar_t *s, int n, FILE *f)
{
    int i = 0;

    if (n <= 0) return 0;
    flockfile(f);
    while (i < n - 1) {
        wint_t c = fgetwc(f);
        if (c == WEOF) break;
        s[i++] = (wchar_t)c;
        if (c == L'\n') break;
    }
    funlockfile(f);
    if (i == 0) return 0;
    s[i] = 0;
    return s;
}

/* Lo stream non ha un orientamento: si dice quello che si chiede. */
int fwide(FILE *f, int modo) { (void)f; return modo; }

int vfwprintf(FILE *f, const wchar_t *fmt, __builtin_va_list ap)
{
    wchar_t  corto[512];
    wchar_t *buf = corto;
    size_t   dim = 512;
    int      n;

    for (;;) {
        __builtin_va_list copia;
        __builtin_va_copy(copia, ap);
        n = vswprintf(buf, dim, fmt, copia);
        __builtin_va_end(copia);
        if (n >= 0 && (size_t)n < dim) break;
        if (buf != corto) free(buf);
        dim *= 4;
        if (dim > 1u << 20 || !(buf = malloc(dim * sizeof(wchar_t)))) return -1;
    }
    if (fputws(buf, f) < 0) n = -1;
    if (buf != corto) free(buf);
    return n;
}
int vwprintf(const wchar_t *fmt, __builtin_va_list ap) { return vfwprintf(stdout, fmt, ap); }
int fwprintf(FILE *f, const wchar_t *fmt, ...)
{
    __builtin_va_list ap; int n;
    __builtin_va_start(ap, fmt); n = vfwprintf(f, fmt, ap); __builtin_va_end(ap);
    return n;
}
int wprintf(const wchar_t *fmt, ...)
{
    __builtin_va_list ap; int n;
    __builtin_va_start(ap, fmt); n = vfwprintf(stdout, fmt, ap); __builtin_va_end(ap);
    return n;
}

/* Da largo a Latin-1, in un buffer allocato (0 se non ci sta). */
static char *largo_in_stretto(const wchar_t *w)
{
    size_t n = 0, i;
    char  *s;

    while (w[n]) n++;
    if (!(s = malloc(n + 1))) return 0;
    for (i = 0; i <= n; i++) s[i] = (unsigned int)w[i] > 0xFFu ? '?' : (char)w[i];
    return s;
}

int vswscanf(const wchar_t *s, const wchar_t *fmt, __builtin_va_list ap)
{
    char *ss = largo_in_stretto(s), *ff = largo_in_stretto(fmt);
    int   n = EOF;

    if (ss && ff) n = vsscanf(ss, ff, ap);
    free(ss); free(ff);
    return n;
}
int swscanf(const wchar_t *s, const wchar_t *fmt, ...)
{
    __builtin_va_list ap; int n;
    __builtin_va_start(ap, fmt); n = vswscanf(s, fmt, ap); __builtin_va_end(ap);
    return n;
}
/* Dallo stream: una riga alla volta, poi come sopra. */
int vfwscanf(FILE *f, const wchar_t *fmt, __builtin_va_list ap)
{
    wchar_t riga[1024];

    if (!fgetws(riga, 1024, f)) return EOF;
    return vswscanf(riga, fmt, ap);
}
int vwscanf(const wchar_t *fmt, __builtin_va_list ap) { return vfwscanf(stdin, fmt, ap); }
int fwscanf(FILE *f, const wchar_t *fmt, ...)
{
    __builtin_va_list ap; int n;
    __builtin_va_start(ap, fmt); n = vfwscanf(f, fmt, ap); __builtin_va_end(ap);
    return n;
}
int wscanf(const wchar_t *fmt, ...)
{
    __builtin_va_list ap; int n;
    __builtin_va_start(ap, fmt); n = vfwscanf(stdin, fmt, ap); __builtin_va_end(ap);
    return n;
}

/* La collazione della località C e' l'ordine dei codici. */
int wcscoll(const wchar_t *a, const wchar_t *b) { return wcscmp(a, b); }
size_t wcsxfrm(wchar_t *dst, const wchar_t *src, size_t n)
{
    size_t l = 0;

    while (src[l]) l++;
    if (n > 0) {
        size_t i, m = l < n - 1 ? l : n - 1;
        for (i = 0; i < m; i++) dst[i] = src[i];
        dst[m] = 0;
    }
    return l;
}

wchar_t *wcstok(wchar_t *s, const wchar_t *sep, wchar_t **resto)
{
    wchar_t *fine;

    if (!s) s = *resto;
    if (!s) return 0;
    s += wcsspn(s, sep);
    if (!*s) { *resto = 0; return 0; }
    fine = wcspbrk(s, sep);
    if (fine) { *fine = 0; *resto = fine + 1; } else *resto = 0;
    return s;
}

size_t wcsftime(wchar_t *dst, size_t max, const wchar_t *fmt, const struct tm *tm)
{
    char   *ff = largo_in_stretto(fmt);
    char    corto[512];
    size_t  n = 0, i;

    if (!ff) return 0;
    if (max > 0) {
        n = strftime(corto, max < sizeof(corto) ? max : sizeof(corto), ff, tm);
        for (i = 0; i <= n; i++) dst[i] = (wchar_t)(unsigned char)corto[i];
    }
    free(ff);
    return n;
}

/* <wctype.h> per nome: l'indice nell'elenco, 0 per un nome sconosciuto. */
static const char *const classi_larghe[] = {
    "alnum", "alpha", "blank", "cntrl", "digit", "graph",
    "lower", "print", "punct", "space", "upper", "xdigit", 0
};
unsigned int wctype(const char *nome)
{
    unsigned int i;

    for (i = 0; classi_larghe[i]; i++)
        if (strcmp(nome, classi_larghe[i]) == 0) return i + 1;
    return 0;
}
int iswctype(wint_t c, unsigned int classe)
{
    switch (classe) {
        case 1:  return iswalnum(c);
        case 2:  return iswalpha(c);
        case 3:  return iswblank(c);
        case 4:  return iswcntrl(c);
        case 5:  return iswdigit(c);
        case 6:  return iswgraph(c);
        case 7:  return iswlower(c);
        case 8:  return iswprint(c);
        case 9:  return iswpunct(c);
        case 10: return iswspace(c);
        case 11: return iswupper(c);
        case 12: return iswxdigit(c);
        default: return 0;
    }
}
unsigned int wctrans(const char *nome)
{
    if (strcmp(nome, "tolower") == 0) return 1;
    if (strcmp(nome, "toupper") == 0) return 2;
    return 0;
}
wint_t towctrans(wint_t c, unsigned int t)
{
    return t == 1 ? towlower(c) : t == 2 ? towupper(c) : c;
}

float       wcstof(const wchar_t *s, wchar_t **fine)  { return (float)wcstod(s, fine); }
long double wcstold(const wchar_t *s, wchar_t **fine) { return wcstod(s, fine); }

/* =============================================================================
 * Quello che Gecko chiede per nome (30 settembre 2026, tappa 6 di Exilla).
 * Le spiegazioni stanno accanto alle dichiarazioni in lib/include/libc.h.
 * ============================================================================= */
int faccessat(int dirfd, const char *path, int modo, int flag)
{
#ifdef EXOS_DIRFD
    char *p;
    int   r;

    /* AT_EACCESS: one user per process, real and effective are the same */
    if (flag & ~(0x200 | 0x100 | 0x1000)) { errno = EINVAL; return -1; }
    if (path && !*path && !(flag & 0x1000)) { errno = ENOENT; return -1; }
    if (!(p = at_percorso(dirfd, path))) return -1;
    r = access(p, modo);
    free(p);
    return r;
#else
    (void)flag;
    if (dirfd != -100 /* AT_FDCWD */ && (!path || path[0] != '/')) {
        errno = ENOSYS;
        return -1;
    }
    return access(path, modo);
#endif
}

#ifdef EXOS_DIRFD
/* =============================================================================
 * The *at functions on the libc's directory descriptors (1 December 2026):
 * the path through at_percorso (see DIRECTORY DESCRIPTORS), then the plain
 * function. AT_SYMLINK_NOFOLLOW changes nothing: EX-OS has no symbolic
 * links. AT_EMPTY_PATH with "" works on dirfd itself.
 * ============================================================================= */
int openat(int dirfd, const char *path, int flags, ...)
{
    int   modo = 0, r;
    char *p;

    if (flags & 0x40 /* O_CREAT */) {
        __builtin_va_list ap;
        __builtin_va_start(ap, flags);
        modo = __builtin_va_arg(ap, int);
        __builtin_va_end(ap);
    }
    if (path && !*path) { errno = ENOENT; return -1; }
    if (!(p = at_percorso(dirfd, path))) return -1;
    r = open(p, flags, modo);
    free(p);
    return r;
}

struct stat64;
int stat64(const char *path, struct stat64 *st);
int fstat64(int fd, struct stat64 *st);
static int fstatat_comune(int dirfd, const char *path, int flag)
{
    if (flag & ~(0x100 | 0x800 | 0x1000)) { errno = EINVAL; return -1; }
    if (!path) { errno = EFAULT; return -1; }
    if (!*path) return (flag & 0x1000) ? 1 : (errno = ENOENT, -1);
    return 0;
}

int __exos_fstatat3(int dirfd, const char *path, struct stat *st, int flag)
{
    char *p;
    int   r = fstatat_comune(dirfd, path, flag);

    if (r < 0) return -1;
    if (r == 1) return dirfd == -100 ? stat(".", st) : fstat(dirfd, st);
    r = stat_kernel(dirfd, path, st, flag, sizeof(*st));      /* 0.395 */
    if (r != -38) {
        if (r < 0) { errno = -r; return -1; }
        return 0;
    }
    if (!(p = at_percorso(dirfd, path))) return -1;
    r = (flag & 0x100 /* AT_SYMLINK_NOFOLLOW */) ? lstat(p, st) : stat(p, st);
    free(p);
    return r;
}

int __exos_fstatat64_3(int dirfd, const char *path, struct stat64 *st, int flag)
{
    char *p;
    int   r = fstatat_comune(dirfd, path, flag);

    if (r < 0) return -1;
    if (r == 1) return dirfd == -100 ? stat64(".", st) : fstat64(dirfd, st);
    r = stat_kernel(dirfd, path, st, flag, sizeof(*st));      /* 0.395 */
    if (r != -38) {
        if (r < 0) { errno = -r; return -1; }
        return 0;
    }
    if (!(p = at_percorso(dirfd, path))) return -1;
    r = (flag & 0x100 /* AT_SYMLINK_NOFOLLOW */) ? lstat64(p, st) : stat64(p, st);
    free(p);
    return r;
}

/* the plain names, for who links without the headers (Rust's libc crate) */
int fstatat(int dirfd, const char *path, struct stat *st, int flag)
{
    return __exos_fstatat3(dirfd, path, st, flag);
}

int fstatat64(int dirfd, const char *path, struct stat64 *st, int flag)
{
    return __exos_fstatat64_3(dirfd, path, st, flag);
}

int unlinkat(int dirfd, const char *path, int flag)
{
    char *p;
    int   r;

    if (flag & ~0x200) { errno = EINVAL; return -1; }
    if (!(p = at_percorso(dirfd, path))) return -1;
    r = (flag & 0x200 /* AT_REMOVEDIR */) ? rmdir(p) : unlink(p);
    free(p);
    return r;
}

int mkdirat(int dirfd, const char *path, mode_t modo)
{
    char *p;
    int   r;

    if (!(p = at_percorso(dirfd, path))) return -1;
    r = mkdir(p, modo);
    free(p);
    return r;
}

int renameat(int da_fd, const char *da, int a_fd, const char *a)
{
    char *p, *q;
    int   r;

    if (!(p = at_percorso(da_fd, da))) return -1;
    if (!(q = at_percorso(a_fd, a))) { free(p); return -1; }
    r = rename(p, q);
    free(p);
    free(q);
    return r;
}

/* RENAME_NOREPLACE (1): EEXIST if the target is there. RENAME_EXCHANGE (2)
 * swaps two names in one step, which the file systems of EX-OS cannot do:
 * EINVAL, as Linux on a file system without it. */
int renameat2(int da_fd, const char *da, int a_fd, const char *a, unsigned int flag)
{
    if (flag & ~1u) { errno = EINVAL; return -1; }
    if (flag & 1u) {
        struct stat st;
        char *q = at_percorso(a_fd, a);
        int   c;

        if (!q) return -1;
        c = stat(q, &st);
        free(q);
        if (c == 0) { errno = EEXIST; return -1; }
    }
    return renameat(da_fd, da, a_fd, a);
}

ssize_t readlinkat(int dirfd, const char *path, char *buf, size_t n)
{
    char   *p;
    ssize_t r;

    if (!(p = at_percorso(dirfd, path))) return -1;
    r = readlink(p, buf, n);
    free(p);
    return r;
}

int fchownat(int dirfd, const char *path, unsigned int uid, unsigned int gid, int flag)
{
    char *p;
    int   r;

    if (flag & ~(0x100 | 0x1000)) { errno = EINVAL; return -1; }
    if (path && !*path && (flag & 0x1000)) return fchown(dirfd, uid, gid);
    if (path && !*path) { errno = ENOENT; return -1; }
    if (!(p = at_percorso(dirfd, path))) return -1;
    r = chown(p, uid, gid);
    free(p);
    return r;
}

int symlinkat(const char *bersaglio, int dirfd, const char *path)
{
    char *p;
    int   r;

    if (!(p = at_percorso(dirfd, path))) return -1;
    r = symlink(bersaglio, p);
    free(p);
    return r;
}

int fchdir(int fd)
{
    char *p = at_percorso(fd, "");
    int   r;

    if (!p) return -1;
    r = chdir(p);
    free(p);
    return r;
}
#endif /* EXOS_DIRFD: the *at functions */

/* random: xorshift a 32 bit, con uno stato suo (rand() ha il proprio).
 * ! THE STATE IS IN A BUFFER THE CALLER MAY GIVE (1 December 2026,
 * fontconfig's FcRandom): initstate(seme, buf, n) makes buf the current
 * state, seeded, and gives back the previous one; setstate(buf) goes back to
 * a buffer initstate prepared. As POSIX: n < 8 is EINVAL, the first 8 bytes
 * hold the state (a mark and the 32-bit word), copied with memcpy, so any
 * alignment of buf is fine. */
#define RANDOM_SEGNO 0x52414e44u            /* "RAND": a buffer initstate prepared */
static unsigned int g_random_proprio[2] = { RANDOM_SEGNO, 1 };
static char *g_random_buf = (char *)g_random_proprio;
static unsigned int random_leggi(void)
{
    unsigned int s[2];
    memcpy(s, g_random_buf, sizeof s);
    return s[1];
}
static void random_scrivi(unsigned int x)
{
    unsigned int s[2] = { RANDOM_SEGNO, x };
    memcpy(g_random_buf, s, sizeof s);
}
void srandom(unsigned int seme) { random_scrivi(seme ? seme : 1); }
long random(void)
{
    unsigned int x = random_leggi();

    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    random_scrivi(x);
    return (long)(x & 0x7FFFFFFFu);
}
char *initstate(unsigned int seme, char *buf, size_t n)
{
    char *prima = g_random_buf;
    if (!buf || n < 8) { errno = EINVAL; return NULL; }
    g_random_buf = buf;
    srandom(seme);
    return prima;
}
char *setstate(char *buf)
{
    unsigned int s[2];
    char *prima = g_random_buf;
    if (!buf) { errno = EINVAL; return NULL; }
    memcpy(s, buf, sizeof s);
    if (s[0] != RANDOM_SEGNO) { errno = EINVAL; return NULL; }   /* not from initstate */
    g_random_buf = buf;
    return prima;
}

/* =============================================================================
 * alarm, setitimer, getitimer -- SIGALRM from the kernel (0.317)
 *
 * Up to 0.316 alarm() did nothing. SYS_ALLARME takes milliseconds: the first
 * signal and the interval; it gives back what was left of the old alarm.
 * Resolution 10 ms, the PIT tick. One alarm per process, as POSIX wants:
 * alarm and setitimer(ITIMER_REAL) are the same timer.
 *
 * ! ONLY ITIMER_REAL. ITIMER_VIRTUAL and ITIMER_PROF count CPU time, which
 * the kernel does not split per process at that grain: EINVAL, not a timer
 * that would measure something else.
 * ============================================================================= */
/* ! DUPLICATED FROM lib/include/libc.h, as everything here: keep identical. */
#define ITIMER_REAL     0
struct itimerval {
    struct timeval it_interval;
    struct timeval it_value;
};

static unsigned int tv_in_ms(const struct timeval *t)
{
    unsigned long long ms;

    if (t->tv_sec < 0 || t->tv_usec < 0) return 0;
    ms = (unsigned long long)t->tv_sec * 1000ULL +
         ((unsigned int)t->tv_usec + 999u) / 1000u;
    if (ms == 0 && t->tv_usec > 0) ms = 1;
    return ms > 0xFFFFFFF0ULL ? 0xFFFFFFF0u : (unsigned int)ms;
}

static void ms_in_tv(unsigned int ms, struct timeval *t)
{
    t->tv_sec  = (time_t)(ms / 1000u);
    t->tv_usec = (long)((ms % 1000u) * 1000u);
}

unsigned int alarm(unsigned int secondi)
{
    unsigned int prima[2] = { 0, 0 };
    unsigned int ms = secondi > 4294967u ? 4294967000u : secondi * 1000u;

    _syscall3(SYS_ALLARME, ms, 0, (uintptr_t)prima);
    /* rounded up, as Linux: an alarm still pending never reads as 0 */
    return (prima[0] + 999u) / 1000u;
}

int setitimer(int quale, const struct itimerval *nuovo, struct itimerval *vecchio)
{
    unsigned int prima[2] = { 0, 0 };
    int32_t r;

    if (quale != ITIMER_REAL || nuovo == NULL ||
        nuovo->it_value.tv_usec < 0 || nuovo->it_value.tv_usec >= 1000000 ||
        nuovo->it_interval.tv_usec < 0 || nuovo->it_interval.tv_usec >= 1000000) {
        errno = EINVAL;
        return -1;
    }
    r = _syscall3(SYS_ALLARME, tv_in_ms(&nuovo->it_value),
                  tv_in_ms(&nuovo->it_interval), (uintptr_t)prima);
    if (r < 0) { errno = -r; return -1; }
    if (vecchio) {
        ms_in_tv(prima[0], &vecchio->it_value);
        ms_in_tv(prima[1], &vecchio->it_interval);
    }
    return 0;
}

int getitimer(int quale, struct itimerval *ora)
{
    unsigned int prima[2] = { 0, 0 };
    int32_t r;

    if (quale != ITIMER_REAL || ora == NULL) { errno = EINVAL; return -1; }
    /* the kernel has no "read only": read by stopping, then re-arm */
    r = _syscall3(SYS_ALLARME, 0, 0, (uintptr_t)prima);
    if (r < 0) { errno = -r; return -1; }
    if (prima[0] != 0) _syscall3(SYS_ALLARME, prima[0], prima[1], 0);
    ms_in_tv(prima[0], &ora->it_value);
    ms_in_tv(prima[1], &ora->it_interval);
    return 0;
}

static const char *const nomi_mesi[12] = {
    "january", "february", "march", "april", "may", "june", "july",
    "august", "september", "october", "november", "december"
};
static const char *const nomi_giorni[7] = {
    "sunday", "monday", "tuesday", "wednesday", "thursday", "friday", "saturday"
};

/* Un numero di al piu' `cifre` cifre, fra min e max. */
static const char *sp_numero(const char *s, int cifre, int min, int max, int *v)
{
    int n = 0, letti = 0;

    while (*s == ' ') s++;
    while (letti < cifre && *s >= '0' && *s <= '9') { n = n * 10 + (*s++ - '0'); letti++; }
    if (letti == 0 || n < min || n > max) return 0;
    *v = n;
    return s;
}

/* Un nome dall'elenco, intero o abbreviato alle prime tre lettere. */
static const char *sp_nome(const char *s, const char *const *nomi, int quanti, int *v)
{
    int i;

    for (i = 0; i < quanti; i++) {
        size_t l = strlen(nomi[i]);
        if (strncasecmp(s, nomi[i], l) == 0) { *v = i; return s + l; }
        if (strncasecmp(s, nomi[i], 3) == 0) { *v = i; return s + 3; }
    }
    return 0;
}

char *strptime(const char *s, const char *fmt, struct tm *tm)
{
    int v;

    while (*fmt && s) {
        if (*fmt == ' ' || *fmt == '\t' || *fmt == '\n') {
            while (*s == ' ' || *s == '\t' || *s == '\n') s++;
            fmt++;
            continue;
        }
        if (*fmt != '%') {
            if (*s++ != *fmt++) return 0;
            continue;
        }
        fmt++;
        switch (*fmt++) {
            case 'Y': if ((s = sp_numero(s, 4, 0, 9999, &v))) tm->tm_year = v - 1900; break;
            case 'y': if ((s = sp_numero(s, 2, 0, 99, &v))) tm->tm_year = v < 69 ? v + 100 : v; break;
            case 'm': if ((s = sp_numero(s, 2, 1, 12, &v))) tm->tm_mon = v - 1; break;
            case 'd': case 'e': if ((s = sp_numero(s, 2, 1, 31, &v))) tm->tm_mday = v; break;
            case 'H': if ((s = sp_numero(s, 2, 0, 23, &v))) tm->tm_hour = v; break;
            case 'M': if ((s = sp_numero(s, 2, 0, 59, &v))) tm->tm_min = v; break;
            case 'S': if ((s = sp_numero(s, 2, 0, 60, &v))) tm->tm_sec = v; break;
            case 'j': if ((s = sp_numero(s, 3, 1, 366, &v))) tm->tm_yday = v - 1; break;
            case 'b': case 'B': case 'h':
                if ((s = sp_nome(s, nomi_mesi, 12, &v))) tm->tm_mon = v;
                break;
            case 'a': case 'A':
                if ((s = sp_nome(s, nomi_giorni, 7, &v))) tm->tm_wday = v;
                break;
            case 'p':
                if (strncasecmp(s, "am", 2) == 0) { if (tm->tm_hour == 12) tm->tm_hour = 0; s += 2; }
                else if (strncasecmp(s, "pm", 2) == 0) { if (tm->tm_hour < 12) tm->tm_hour += 12; s += 2; }
                else s = 0;
                break;
            case 'T': s = strptime(s, "%H:%M:%S", tm); break;
            case 'D': s = strptime(s, "%m/%d/%y", tm); break;
            case 'R': s = strptime(s, "%H:%M", tm); break;
            case 'n': case 't': while (*s == ' ' || *s == '\t' || *s == '\n') s++; break;
            case '%': if (*s++ != '%') s = 0; break;
            default: return 0;                 /* una conversione che non si sa fare */
        }
    }
    return (char *)s;
}

/* mlock and its family: SYS_BLOCCA (kernel 0.393, voce 181) - see libc.h.
 * ! THEY WERE STUBS ANSWERING 0: a program believed its keys out of the swap. */
#define SYS_BLOCCA       316
int mlock(const void *addr, size_t lung)
{
    return err_posix(_syscall3(SYS_BLOCCA, 0, (uintptr_t)addr, (uintptr_t)lung));
}
int munlock(const void *addr, size_t lung)
{
    return err_posix(_syscall3(SYS_BLOCCA, 1, (uintptr_t)addr, (uintptr_t)lung));
}
int mlockall(int flag)
{
    return err_posix(_syscall3(SYS_BLOCCA, 2, (uintptr_t)(unsigned int)flag, 0));
}
int munlockall(void)
{
    return err_posix(_syscall3(SYS_BLOCCA, 3, 0, 0));
}

int pipe2(int fd[2], int flag)
{
    if (pipe(fd) < 0) return -1;
    if (flag & 0x800 /* O_NONBLOCK */) {
        fcntl(fd[0], 4 /* F_SETFL */, 0x800);
        fcntl(fd[1], 4 /* F_SETFL */, 0x800);
    }
    if (flag & 0x80000 /* O_CLOEXEC, kernel 0.349 */) {
        fcntl(fd[0], 2 /* F_SETFD */, 1 /* FD_CLOEXEC */);
        fcntl(fd[1], 2 /* F_SETFD */, 1 /* FD_CLOEXEC */);
    }
    return 0;
}

/* dup3 (0.349): dup2 with O_CLOEXEC on the copy; the same number is EINVAL */
int dup3(int vecchio, int nuovo, int flag)
{
    if (vecchio == nuovo || (flag & ~0x80000)) { errno = EINVAL; return -1; }
    if (dup2(vecchio, nuovo) < 0) return -1;
    if (flag & 0x80000) fcntl(nuovo, 2 /* F_SETFD */, 1 /* FD_CLOEXEC */);
    return nuovo;
}

/* <net/if.h>: the floppy's libc.so knows no network stack, so no
 * interface by name there; libc.a and ld-exos.so have them with the sockets
 * (lo and eth0, see "THE INTERFACES"). */
struct if_nameindex { unsigned int if_index; char *if_name; };
#ifdef EXOS_LIBC_SO
unsigned int if_nametoindex(const char *nome) { (void)nome; errno = ENXIO; return 0; }
char *if_indextoname(unsigned int indice, char *nome) { (void)indice; (void)nome; errno = ENXIO; return 0; }
struct if_nameindex *if_nameindex(void)
{
    struct if_nameindex *e = calloc(1, sizeof(*e));    /* solo il terminatore */
    return e;
}
void if_freenameindex(struct if_nameindex *e) { free(e); }
#endif

/* <link.h>: the floppy's libc.so loads no library, so only the program
 * would be there; libc.a and ld-exos.so have the real one (libc_dl.c). */
#ifdef EXOS_LIBC_SO
struct dl_phdr_info;
int dl_iterate_phdr(int (*f)(struct dl_phdr_info *, size_t, void *), void *dato)
{
    (void)f; (void)dato;
    return 0;
}
#endif

/* <pwd.h> and <grp.h>: the users of /boot/utenti, `nome:uid:gid` (the file
 * lib/exuser writes and login reads), 25 October 2026: before, one entry
 * made from the environment, and MariaDB's --user=mysql found nobody. Each
 * user's group has the user's name. Without the file (a system started from
 * the CD) the one entry from the environment is still the answer: $USER,
 * $HOME, getuid(). Homes as login makes them: /root, /home/<name>; the
 * caller's own entry takes $HOME when it is set. */
struct passwd {
    char *pw_name; char *pw_passwd; uid_t pw_uid; gid_t pw_gid;
    char *pw_gecos; char *pw_dir; char *pw_shell;
};

#define UTENTI_FILE "/boot/utenti"

typedef struct { char nome[64]; unsigned int uid, gid; } VoceUtente;

/* The n-th valid line of /boot/utenti: 1, 0 past the last, -1 no file. */
static int utente_n(int n, VoceUtente *v)
{
    FILE *f = fopen(UTENTI_FILE, "r");
    char  riga[160];
    int   i = 0;

    if (!f) return -1;
    while (fgets(riga, sizeof riga, f)) {
        char *a = strchr(riga, ':'), *b = a ? strchr(a + 1, ':') : NULL;

        if (!b || a == riga || (size_t)(a - riga) >= sizeof v->nome) continue;
        if (i++ < n) continue;
        memcpy(v->nome, riga, (size_t)(a - riga));
        v->nome[a - riga] = 0;
        v->uid = (unsigned int)strtoul(a + 1, NULL, 10);
        v->gid = (unsigned int)strtoul(b + 1, NULL, 10);
        fclose(f);
        return 1;
    }
    fclose(f);
    return 0;
}

/* Fills pw, with its strings in nome[64] and casa[256]; v NULL = the entry
 * from the environment. */
static void voce_utente(struct passwd *pw, char *nome, char *casa, const VoceUtente *v)
{
    const char *u = getenv("USER"), *h = getenv("HOME");

    if (v) {
        strcpy(nome, v->nome);
        /* ! HOME = / IS NOT A HOME (voce 132): kernel.cfg gives it to root
         * without login, and the programs put their folders in the root */
        if (v->uid == (unsigned int)getuid() && h && *h && strcmp(h, "/") != 0) { strncpy(casa, h, 255); casa[255] = 0; }
        else if (v->uid == 0) strcpy(casa, "/root");
        else snprintf(casa, 256, "/home/%s", v->nome);
        pw->pw_uid = (uid_t)v->uid;
        pw->pw_gid = (gid_t)v->gid;
    } else {
        strncpy(nome, u && *u ? u : "utente", 63); nome[63] = 0;
        strncpy(casa, h && *h && strcmp(h, "/") != 0 ? h : getuid() == 0 ? "/root" : "/", 255);
        casa[255] = 0;
        pw->pw_uid = (uid_t)getuid();
        pw->pw_gid = (gid_t)getgid();
    }
    pw->pw_name = nome;
    pw->pw_passwd = (char *)"x";
    pw->pw_gecos = nome;
    pw->pw_dir = casa;
    pw->pw_shell = (char *)"/bin/sh";
}

/* By name (nome != NULL) or by uid: 1 found, 0 not. */
static int cerca_utente(const char *nome, uid_t uid, struct passwd *pw,
                        char *bnome, char *bcasa)
{
    VoceUtente v;
    int        n, r;

    for (n = 0; (r = utente_n(n, &v)) == 1; n++) {
        if (nome ? strcmp(nome, v.nome) == 0 : v.uid == (unsigned int)uid) {
            voce_utente(pw, bnome, bcasa, &v);
            return 1;
        }
    }
    if (r == 0) return 0;                       /* the file, and not in it */
    /* no file (the live CD): the caller from the environment, and root.
     * ! NOT EVERY UID: up to 6/12/2026 any uid got the caller's name, and
     * Gestione risorse showed every process as "utente" (voce 143). */
    if (!nome && uid != (uid_t)getuid()) {
        if (uid != 0) return 0;
        v.uid = v.gid = 0;
        strcpy(v.nome, "root");
        voce_utente(pw, bnome, bcasa, &v);
        return 1;
    }
    voce_utente(pw, bnome, bcasa, NULL);        /* no file: the old answer */
    if (nome && strcmp(nome, pw->pw_name) != 0 && strcmp(nome, "root") == 0) {
        v.uid = v.gid = 0;
        strcpy(v.nome, "root");
        voce_utente(pw, bnome, bcasa, &v);
        return 1;
    }
    return nome ? strcmp(nome, pw->pw_name) == 0 : 1;
}

struct passwd *getpwuid(uid_t uid)
{
    static struct passwd pw;
    static char nome[64], casa[256];

    return cerca_utente(NULL, uid, &pw, nome, casa) ? &pw : 0;
}

struct passwd *getpwnam(const char *nome)
{
    static struct passwd pw;
    static char n[64], casa[256];

    return nome && cerca_utente(nome, 0, &pw, n, casa) ? &pw : 0;
}

int getpwuid_r(uid_t uid, struct passwd *pw, char *buf, size_t dim, struct passwd **ris)
{
    *ris = 0;
    if (dim < 64 + 256) return ERANGE;
    if (cerca_utente(NULL, uid, pw, buf, buf + 64)) *ris = pw;
    return 0;
}

int getpwnam_r(const char *nome, struct passwd *pw, char *buf, size_t dim, struct passwd **ris)
{
    *ris = 0;
    if (dim < 64 + 256) return ERANGE;
    if (nome && cerca_utente(nome, 0, pw, buf, buf + 64)) *ris = pw;
    return 0;
}

static int g_pwent_n;       /* the next entry getpwent gives */

struct passwd *getpwent(void)
{
    static struct passwd pw;
    static char nome[64], casa[256];
    VoceUtente v;
    int        r = utente_n(g_pwent_n, &v);

    if (r == 0 || (r < 0 && g_pwent_n > 0)) return 0;
    g_pwent_n++;
    voce_utente(&pw, nome, casa, r > 0 ? &v : NULL);
    return &pw;
}

void setpwent(void) { g_pwent_n = 0; }
void endpwent(void) { g_pwent_n = 0; }

#include "libc_crypt.c"      /* crypt, <shadow.h>, getusershell (voce 189, vsftpd) */

/* <grp.h>: each user's group, with the user's name and no other member
 * (see the header); without /boot/utenti, the caller's only. */
struct group { char *gr_name; char *gr_passwd; gid_t gr_gid; char **gr_mem; };

/* ! THE GROUPS IN THE CALLER'S BUFFER (1 December 2026, CPython's grp module
 * wants getgrent and the _r forms): n >= 0 is the n-th group (getgrent),
 * n < 0 searches by name or gid. The buffer holds the gr_mem array (one NULL:
 * nobody else is in a user's group) and the name. 1 found, 0 not there,
 * -ERANGE when the buffer is short. Without /boot/utenti: the caller's group
 * only, with $USER's name. */
static int gruppo_trova(const char *nome, gid_t gid, int n, struct group *gr, char *buf, size_t dim)
{
    VoceUtente  v;
    int         i, r;
    const char *u = getenv("USER");
    char        n_[64];
    gid_t       g;
    size_t      allinea = (sizeof(char *) - ((uintptr_t)buf % sizeof(char *))) % sizeof(char *);

    if (n >= 0) {
        r = utente_n(n, &v);
        if (r == 0 || (r < 0 && n > 0)) return 0;
    } else {
        for (i = 0; (r = utente_n(i, &v)) == 1; i++)
            if (nome ? strcmp(nome, v.nome) == 0 : v.gid == (unsigned int)gid) break;
        if (r == 0) return 0;
    }
    if (r == 1) {
        strncpy(n_, v.nome, 63); n_[63] = 0;
        g = (gid_t)v.gid;
    } else {
        strncpy(n_, u && *u ? u : "utente", 63); n_[63] = 0;
        g = (gid_t)getgid();
        if (n < 0 && (nome ? strcmp(nome, n_) != 0 : gid != g)) return 0;
    }
    if (dim < allinea + sizeof(char *) + strlen(n_) + 3) return -ERANGE;
    gr->gr_mem = (char **)(void *)(buf + allinea);
    gr->gr_mem[0] = 0;
    gr->gr_name = buf + allinea + sizeof(char *);
    strcpy(gr->gr_name, n_);
    gr->gr_passwd = gr->gr_name + strlen(n_) + 1;
    strcpy(gr->gr_passwd, "x");
    gr->gr_gid = g;
    return 1;
}

static struct group g_gruppo;
static char         g_gruppo_buf[sizeof(char *) * 2 + 64 + 2];

struct group *getgrgid(gid_t gid)
{ return gruppo_trova(NULL, gid, -1, &g_gruppo, g_gruppo_buf, sizeof g_gruppo_buf) == 1 ? &g_gruppo : 0; }
struct group *getgrnam(const char *nome)
{ return nome && gruppo_trova(nome, 0, -1, &g_gruppo, g_gruppo_buf, sizeof g_gruppo_buf) == 1 ? &g_gruppo : 0; }

int getgrgid_r(gid_t gid, struct group *gr, char *buf, size_t dim, struct group **ris)
{
    int r;

    *ris = 0;
    r = gruppo_trova(NULL, gid, -1, gr, buf, dim);
    if (r < 0) return -r;
    if (r == 1) *ris = gr;
    return 0;
}

int getgrnam_r(const char *nome, struct group *gr, char *buf, size_t dim, struct group **ris)
{
    int r;

    *ris = 0;
    if (!nome) return 0;
    r = gruppo_trova(nome, 0, -1, gr, buf, dim);
    if (r < 0) return -r;
    if (r == 1) *ris = gr;
    return 0;
}

static int g_grent_n;       /* the next entry getgrent gives */

struct group *getgrent(void)
{
    if (gruppo_trova(NULL, 0, g_grent_n, &g_gruppo, g_gruppo_buf, sizeof g_gruppo_buf) != 1) return 0;
    g_grent_n++;
    return &g_gruppo;
}

void setgrent(void) { g_grent_n = 0; }
void endgrent(void) { g_grent_n = 0; }

/* the groups of a user: the one given (the user's from passwd, by custom)
 * and the user's own group if it is another; -1 and the count needed when
 * *quanti is short, as glibc */
int getgrouplist(const char *utente, gid_t gruppo, gid_t *gruppi, int *quanti)
{
    gid_t  tutti[2];
    int    n = 0, i;
    struct group gr, *ris;
    char   buf[sizeof g_gruppo_buf];

    tutti[n++] = gruppo;
    if (utente && getgrnam_r(utente, &gr, buf, sizeof buf, &ris) == 0 && ris && ris->gr_gid != gruppo)
        tutti[n++] = ris->gr_gid;
    for (i = 0; i < n && i < *quanti; i++) gruppi[i] = tutti[i];
    i = *quanti;
    *quanti = n;
    return n > i ? -1 : n;
}

int getgroups(int dim, gid_t elenco[])
{
    int32_t r = _syscall2(SYS_GETGROUPS_, (uint32_t)dim, (uintptr_t)elenco);

    if (r == -ENOSYS) return 0;
    if (r < 0) { errno = -r; return -1; }
    return r;
}

/* ftello, fseeko — ftell e fseek con off_t. Qui off_t e' un long come la
 * posizione di ftell, quindi sono la stessa cosa; il codice di terzi (llama.cpp
 * di Firefox) le chiama per non fermarsi ai 2 GB altrove. */
off_t ftello(FILE *f) { return (off_t)ftell(f); }

int fseeko(FILE *f, off_t off, int da) { return fseek(f, (long)off, da); }

#ifndef EXOS_LIBC_SO    /* uchar.h: for ports, as iconv */
/* <uchar.h>. char32_t is wchar_t's code point. For char16_t a character
 * above U+FFFF is a surrogate pair kept in mbstate_t's one int: a UTF-8
 * state cut between calls always has its two low bits set (bytes missing),
 * so a pending surrogate is marked by a high bit with the low bits clear -
 * U16_BASSO: the low half mbrtoc16 still owes, U16_ALTO: the high half
 * c16rtomb received. */
#define U16_BASSO 0x40000000
#define U16_ALTO  0x20000000
static mbstate_t g_mbrtoc16_st, g_c16rtomb_st, g_mbrtoc32_st;
size_t wcrtomb(char *dst, wchar_t c, mbstate_t *stato);   /* below */

size_t mbrtoc32(__CHAR32_TYPE__ *dst, const char *src, size_t n, mbstate_t *stato)
{
    wchar_t w;
    size_t  r;

    if (stato == NULL) stato = &g_mbrtoc32_st;
    if (src == NULL) return mbrtowc(NULL, "", 1, stato);
    r = mbrtowc(&w, src, n, stato);
    if (dst && r != (size_t)-1 && r != (size_t)-2) *dst = (__CHAR32_TYPE__)w;
    return r;
}

size_t c32rtomb(char *dst, __CHAR32_TYPE__ c, mbstate_t *stato)
{
    return wcrtomb(dst, (wchar_t)c, stato);
}

size_t mbrtoc16(__CHAR16_TYPE__ *dst, const char *src, size_t n, mbstate_t *stato)
{
    wchar_t w;
    size_t  r;

    if (stato == NULL) stato = &g_mbrtoc16_st;
    if (stato->__st & U16_BASSO) {               /* the second half, no byte read */
        if (dst) *dst = (__CHAR16_TYPE__)((stato->__st >> 4) & 0xFFFF);
        stato->__st = 0;
        return (size_t)-3;
    }
    if (src == NULL) { src = ""; n = 1; dst = NULL; }
    r = mbrtowc(&w, src, n, stato);
    if (r == (size_t)-1 || r == (size_t)-2) return r;
    if ((unsigned long)w > 0xFFFF) {
        unsigned long v = (unsigned long)w - 0x10000;
        if (dst) *dst = (__CHAR16_TYPE__)(0xD800 + (v >> 10));
        stato->__st = (int)(U16_BASSO | ((0xDC00 + (v & 0x3FF)) << 4));
    } else if (dst) {
        *dst = (__CHAR16_TYPE__)w;
    }
    return r;
}

size_t c16rtomb(char *dst, __CHAR16_TYPE__ c, mbstate_t *stato)
{
    unsigned int u = (unsigned int)c;

    if (stato == NULL) stato = &g_c16rtomb_st;
    if (dst == NULL) { stato->__st = 0; return 1; }  /* back to the start: one NUL */
    if (stato->__st & U16_ALTO) {
        unsigned int alto = ((unsigned int)stato->__st >> 4) & 0xFFFF;
        stato->__st = 0;
        if (u < 0xDC00 || u > 0xDFFF) { errno = EILSEQ; return (size_t)-1; }
        return wcrtomb(dst, (wchar_t)(0x10000 + ((alto - 0xD800) << 10) + (u - 0xDC00)), NULL);
    }
    if (u >= 0xD800 && u <= 0xDBFF) {            /* the first half: nothing written yet */
        stato->__st = (int)(U16_ALTO | (u << 4));
        return 0;
    }
    if (u >= 0xDC00 && u <= 0xDFFF) { errno = EILSEQ; return (size_t)-1; }
    return wcrtomb(dst, (wchar_t)u, NULL);
}
#endif /* !EXOS_LIBC_SO: uchar.h */

/* "C": a byte, a character (Latin-1). "C.UTF-8": UTF-8 (see mbstowcs). */
size_t wcrtomb(char *dst, wchar_t c, mbstate_t *stato)
{
    char b[4];
    if (stato) stato->__st = 0;
    if (!dst) { dst = b; c = 0; }               /* the initial state: one NUL */
    if (mb_utf8()) {
        int l = utf8_enc(dst, (unsigned long)c);
        if (l < 0) { errno = EILSEQ; return (size_t)-1; }
        return (size_t)l;
    }
    if ((unsigned int)c > 0xFFu) { errno = EILSEQ; return (size_t)-1; }
    *dst = (char)c;
    return 1;
}

static mbstate_t g_mbsrtowcs_st;

size_t mbsrtowcs(wchar_t *dst, const char **src, size_t n, mbstate_t *stato)
{
    const unsigned char *s = (const unsigned char *)*src;
    size_t               i = 0;

    if (stato == NULL) stato = &g_mbsrtowcs_st;
    if (mb_utf8()) {
        for (;;) {
            wchar_t w;
            size_t r;
            if (dst && i >= n) { *src = (const char *)s; return i; }
            r = utf8_dec(&w, s, 4, &stato->__st);
            if (r == (size_t)-1 || r == (size_t)-2) {
                stato->__st = 0; errno = EILSEQ;
                if (dst) *src = (const char *)s;
                return (size_t)-1;
            }
            if (r == 0) { if (dst) { dst[i] = 0; *src = NULL; } return i; }
            if (dst) dst[i] = w;
            i++;
            s += r;
        }
    }
    if (!dst) return strlen(*src);
    while (i < n) {
        dst[i] = (wchar_t)s[i];
        if (s[i] == 0) { *src = NULL; return i; }
        i++;
    }
    *src = (const char *)(s + i);
    return i;
}

size_t wcsrtombs(char *dst, const wchar_t **src, size_t n, mbstate_t *stato)
{
    const wchar_t *s = *src;
    size_t         i = 0;

    if (stato) stato->__st = 0;
    for (;; s++) {
        char b[4];
        int  l;
        wchar_t c = *s;

        if (mb_utf8()) l = utf8_enc(b, (unsigned long)c);
        else if ((unsigned int)c > 0xFFu) l = -1;
        else { b[0] = (char)c; l = 1; }
        if (l < 0) { errno = EILSEQ; if (dst) *src = s; return (size_t)-1; }
        if (c == 0) { if (dst) { if (i < n) dst[i] = 0; *src = NULL; } return i; }
        if (dst) {
            if (i + (size_t)l > n) { *src = s; return i; }
            memcpy(dst + i, b, (size_t)l);
        }
        i += (size_t)l;
    }
}

/* mbsnrtowcs, wcsnrtombs (POSIX 2008; 22 December 2026, libfilezilla): the
 * two above with a limit on the INPUT too - at most nms bytes read, at most
 * nwc wide characters taken. A UTF-8 character cut by nms stays in the state
 * and the next call goes on from it, as mbrtowc does. */
static mbstate_t g_mbsnrtowcs_st;

size_t mbsnrtowcs(wchar_t *dst, const char **src, size_t nms, size_t n, mbstate_t *stato)
{
    const unsigned char *s = (const unsigned char *)*src, *fine = s + nms;
    size_t               i = 0;

    if (stato == NULL) stato = &g_mbsnrtowcs_st;
    while (!dst || i < n) {
        wchar_t w;
        size_t  r;

        if (s >= fine) break;
        if (mb_utf8()) {
            r = utf8_dec(&w, s, (size_t)(fine - s) < 4 ? (size_t)(fine - s) : 4, &stato->__st);
            if (r == (size_t)-1) { if (dst) *src = (const char *)s; return (size_t)-1; }
            if (r == (size_t)-2) { s = fine; break; }   /* the rest is in the state */
        } else {
            w = (wchar_t)*s;
            r = w ? 1 : 0;
        }
        if (r == 0) { if (dst) { dst[i] = 0; *src = NULL; } return i; }
        if (dst) dst[i] = w;
        i++;
        s += r;
    }
    if (dst) *src = (const char *)s;
    return i;
}

size_t wcsnrtombs(char *dst, const wchar_t **src, size_t nwc, size_t n, mbstate_t *stato)
{
    const wchar_t *s = *src, *fine = s + nwc;
    size_t         i = 0;

    if (stato) stato->__st = 0;
    for (; s < fine; s++) {
        char b[4];
        int  l;
        wchar_t c = *s;

        if (mb_utf8()) l = utf8_enc(b, (unsigned long)c);
        else if ((unsigned int)c > 0xFFu) l = -1;
        else { b[0] = (char)c; l = 1; }
        if (l < 0) { errno = EILSEQ; if (dst) *src = s; return (size_t)-1; }
        if (c == 0) { if (dst) { if (i < n) dst[i] = 0; *src = NULL; } return i; }
        if (dst) {
            if (i + (size_t)l > n) { *src = s; return i; }
            memcpy(dst + i, b, (size_t)l);
        }
        i += (size_t)l;
    }
    if (dst) *src = s;
    return i;
}

/* POSIX 2008 wcscasecmp and wcsncasecmp (libfilezilla's string compares) */
int wcsncasecmp(const wchar_t *a, const wchar_t *b, size_t n)
{
    for (; n; n--, a++, b++) {
        wint_t x = towlower((wint_t)*a), y = towlower((wint_t)*b);

        if (x != y) return x < y ? -1 : 1;
        if (!*a) break;
    }
    return 0;
}
int wcscasecmp(const wchar_t *a, const wchar_t *b) { return wcsncasecmp(a, b, (size_t)-1); }
#endif /* !EXOS_LIBC_SO */

/* ! NON NELLA libc.so (29 settembre 2026): la libreria condivisa sta sul floppy
 * da 1,44 MB, e i socket la portavano da 98 a 117 KB — il floppy non si
 * chiudeva piu'. I programmi del sistema parlano allo stack per IPC e non li
 * usano; li usa chi si collega alla libc.a: Rust, Exilla, il software portato.
 * Se un giorno servissero a un programma dinamico, la strada e' una socket.so
 * sul CD, non la libc del floppy. */
#ifndef EXOS_LIBC_SO
/* =============================================================================
 * I SOCKET BSD (@SOCKET-BSD, 29 settembre 2026)
 *
 * Il contratto sta in lib/include/libc.h, nella sezione omonima: qui come e'
 * fatto. Un socket e' una Presa; its descriptor comes from the kernel like
 * a file's (0.281, fdl_prendi) and the libc's table says which Presa it
 * is. Dietro c'e' lo stack IP (drivers/ip/ip.c), a cui si parla col
 * protocollo di drivers/net/ip_proto.h — le strutture sono ripetute qui sotto,
 * come tutto cio' che questo file prende dagli header, e vanno tenute uguali.
 *
 * ! UNA DOMANDA ALLA VOLTA, E NESSUNA ABBANDONATA. Le risposte dello stack non
 * portano un numero di richiesta: l'unico modo di non scambiarle e' che ogni
 * filo ne aspetti una sola e la aspetti fino in fondo. Per questo le attese con
 * scadenza non si fanno MAI dentro lo stack (una RICEVI dimenticata
 * consegnerebbe i suoi dati a chi non li aspetta): quando serve una scadenza,
 * si chiede lo STATO a intervalli e si legge solo quando c'e' qualcosa.
 * Lo stack risponde sempre — anche alle attese che scadono, con -ETIMEDOUT.
 *
 * ! LE RISPOSTE ARRIVANO AL FILO CHE CHIEDE: la cassetta IPC e' sua, e lo
 * scaffale della libc dal 29 settembre separa i messaggi per filo. Lo stack
 * assegna le connessioni al PROGRAMMA (ip.drv 0.005), quindi un filo apre e un
 * altro legge.
 * ============================================================================= */
/* ! NO CEILING HERE (0.281, 27 October 2026). Until 0.280 a fixed table of
 * 1024 (then the room between descriptors 1024 and 2047): the 1024th client
 * of the MariaDB stress test stayed out. Now a socket is allocated when it
 * is made, and its number is the kernel's; the limit is the program's
 * RLIMIT_NOFILE and how many connections ip.drv takes. */

#define S_AF_INET       2
#define S_SOCK_STREAM   1
#define S_SOCK_DGRAM    2
#define S_SOCK_NONBLOCK 04000
#define S_SOL_SOCKET    1
#define S_IPPROTO_TCP   6
#define S_IPPROTO_UDP   17
#define S_MSG_PEEK      0x2
#define S_MSG_DONTWAIT  0x40
#define S_MSG_WAITALL   0x100
#define S_MSG_TRUNC     0x20
#define S_O_NONBLOCK    0x800
#define S_F_GETFD       1
#define S_F_SETFD       2
#define S_F_GETFL       3
#define S_F_SETFL       4
#define S_S_IFSOCK      0140000
#define S_FIONREAD      0x541B
#define S_FIONBIO       0x5421
#define S_SIOCATMARK    0x8905
#define S_POLLIN        0x1
#define S_POLLOUT       0x4
#define S_POLLERR       0x8
#define S_POLLHUP       0x10
#define S_POLLNVAL      0x20

#define E_NOTSOCK       88
#define E_DESTADDRREQ   89
#define E_MSGSIZE       90
#define E_PROTONOSUPP   93
#define E_OPNOTSUPP     95
#define E_AFNOSUPPORT   97
#define E_ADDRINUSE     98
#define E_ADDRNOTAVAIL  99
#define E_NETDOWN       100
#define E_NETUNREACH    101
#define E_CONNABORTED   103
#define E_CONNRESET     104
#define E_ISCONN        106
#define E_NOTCONN       107
#define E_CONNREFUSED   111
#define E_HOSTUNREACH   113
#define E_PIPE          32
#define E_NOPROTOOPT    92
#define E_NFILE         23

/* drivers/net/ip_proto.h, ripetuto */
#define P_IP_MSG_STATO       2
#define P_IP_MSG_UDP_APRI    5
#define P_IP_MSG_UDP_CHIUDI  6
#define P_IP_MSG_UDP_INVIA   7
#define P_IP_MSG_UDP_RICEVI  8
#define P_IP_MSG_TCP_APRI    9
#define P_IP_MSG_TCP_INVIA  10
#define P_IP_MSG_TCP_RICEVI 11
#define P_IP_MSG_TCP_CHIUDI 12
#define P_IP_MSG_TCP_SPEGNI 24
#define P_IP_MSG_TCP_MEZZA  25
#define P_IP_MSG_TCP_STATO  13
#define P_IP_MSG_TCP_ASCOLTA 14
#define P_IP_MSG_TCP_ACCETTA 15
#define P_IP_MSG_TCP_ASPETTA 18
#define P_IP_MSG_INS_CREA   19
#define P_IP_MSG_INS_CTL    20
#define P_IP_MSG_INS_ATTENDI 21
#define P_IP_MSG_INS_CHIUDI 23
#define P_IP_MSG_TCP_PRONTE 136
#define P_IP_MSG_INS_EVENTI 137
#define P_EV_IN            0x001u
#define P_EV_OUT           0x004u
#define P_EV_ERR           0x008u
#define P_EV_HUP           0x010u
#define P_INS_FORZA        0x100u
#define P_ASPETTA_MAX      64
#define P_ASPETTA_SUBITO   0xFFFFFFFFu
#define P_INS_EVENTI_MAX   120
#define P_IP_MSG_ESITO     128
#define P_IP_MSG_STATO_R   129
#define P_IP_MSG_UDP_DATI  132
#define P_IP_MSG_TCP_DATI  133
#define P_IP_MSG_TCP_INFO  134
#define P_TCP_APERTA         2
#define P_TCP_DATI_MAX     (IPC_MSG_MAX_DATA - 16)

typedef struct { unsigned char ip[4]; unsigned int porta, timeout_ms; } PTcpApri;
typedef struct { unsigned int id; } PTcpRif;
typedef struct { unsigned int porta; } PTcpAscolta;
typedef struct { unsigned int id, timeout_ms; } PTcpAccetta;
typedef struct { unsigned int id, len; } PTcpDati;
typedef struct {
    unsigned int  id, stato, in_coda_rx, in_coda_tx;
    unsigned char ip[4];
    unsigned int  porta, porta_loc;
    unsigned int  conta_in_attesa;   /* ip.drv 0.015+: see IpTcpInfo */
} PTcpInfo;
typedef struct { unsigned int id, eventi; } PTcpVoce;
typedef struct {
    unsigned int timeout_ms, n;
    PTcpVoce     voce[P_ASPETTA_MAX];
} PTcpAspetta;
typedef struct { unsigned int ins, op, id, eventi, dati[2]; } PInsCtl;
typedef struct { unsigned int ins, max, timeout_ms; } PInsAttendi;
typedef struct { unsigned int eventi, dati[2]; } PInsEvento;
typedef struct { unsigned int n; PInsEvento ev[P_INS_EVENTI_MAX]; } PInsEventi;
typedef struct { unsigned int porta; } PUdpApri;
typedef struct { unsigned char ip[4]; unsigned int porta, porta_locale; } PUdpInvia;
typedef struct { unsigned char ip[4]; unsigned int porta, porta_locale, len; } PUdpDati;
typedef struct {
    unsigned char ip[4], maschera[4], gateway[4], dns[4];
} PIpConfig;

/* <netinet/in.h>, ripetuto */
struct sockaddr        { unsigned short sa_family; char sa_data[14]; };
struct in_addr         { unsigned int s_addr; };
struct sockaddr_in {
    unsigned short sin_family, sin_port;
    struct in_addr sin_addr;
    unsigned char  sin_zero[8];
};
struct iovec  { void *iov_base; size_t iov_len; };
struct msghdr {
    void *msg_name; unsigned int msg_namelen;
    struct iovec *msg_iov; int msg_iovlen;
    void *msg_control; unsigned int msg_controllen; int msg_flags;
};
/* the control data, as libc.h has it (the same layout: Gecko is built with
 * libc.h and fills these) */
struct cmsghdr { unsigned int cmsg_len; int cmsg_level; int cmsg_type; };
#define SCM_RIGHTS         1
#define CMSG_ALIGN(len)    (((len) + sizeof(size_t) - 1) & ~(sizeof(size_t) - 1))
#define CMSG_DATA(c)       ((unsigned char *)((struct cmsghdr *)(c) + 1))
#define CMSG_SPACE(len)    (CMSG_ALIGN(len) + CMSG_ALIGN(sizeof(struct cmsghdr)))
#define CMSG_LEN(len)      (CMSG_ALIGN(sizeof(struct cmsghdr)) + (len))
#define CMSG_FIRSTHDR(m)   ((size_t)(m)->msg_controllen >= sizeof(struct cmsghdr) \
                            ? (struct cmsghdr *)(m)->msg_control : (struct cmsghdr *)0)
static struct cmsghdr *cmsg_dopo(const struct msghdr *m, struct cmsghdr *c)
{
    unsigned char *prossimo = (unsigned char *)c + CMSG_ALIGN(c->cmsg_len);
    unsigned char *fine = (unsigned char *)m->msg_control + m->msg_controllen;

    if (c->cmsg_len < sizeof(struct cmsghdr) ||
        prossimo + sizeof(struct cmsghdr) > fine)
        return (struct cmsghdr *)0;
    return (struct cmsghdr *)prossimo;
}
#define CMSG_NXTHDR(m, c)  cmsg_dopo((m), (c))
struct addrinfo {
    int ai_flags, ai_family, ai_socktype, ai_protocol;
    unsigned int ai_addrlen;
    struct sockaddr *ai_addr;
    char *ai_canonname;
    struct addrinfo *ai_next;
};
struct hostent { char *h_name; char **h_aliases; int h_addrtype, h_length; char **h_addr_list; };

typedef struct {
    int           usata;
    int           tipo;          /* S_SOCK_STREAM o S_SOCK_DGRAM */
    unsigned int  id;            /* connessione o ascoltatore dello stack, 0 = nessuno */
    int           ascolta;
    unsigned int  porta_loc;     /* legata con bind, o data dallo stack */
    unsigned char ip_loc[4];     /* the address given to bind (getsockname) */
    int           udp_aperta;    /* la porta UDP e' stata aperta nello stack */
    int           udp_prenotata; /* c'e' una UDP_RICEVI in volo */
    unsigned char ip_rem[4];
    unsigned int  porta_rem;
    int           connesso;
    int           nonblocc;
    int           cloexec;
    int           chiusa_rd, chiusa_wr;
    int           fine;          /* l'altra parte ha chiuso: la lettura rende 0 */
    unsigned int  rcv_ms, snd_ms;
    unsigned char *avanzo;       /* cio' che una consegna ha portato in piu' */
    unsigned int  a_pos, a_fine;
    unsigned char *udp_dato;     /* un datagramma arrivato e non ancora letto */
    unsigned int  udp_len;
    int           udp_pieno;
    unsigned char udp_da_ip[4];
    unsigned int  udp_da_porta;
    void         *libera_dopo;   /* the next closed one (g_prese_libere) */
    int           rif;           /* descriptors on it: dup (voce 35) */
    unsigned int  giro;          /* prese_al_figlio already sent it */
    void         *nl;            /* a netlink socket's Netlink (D20c) */
} Presa;

/* ! A CLOSED Presa IS NOT FREED, it goes on a list and the next socket
 * takes it. Until 0.280 they were a static array, and a thread that still
 * held a pointer to one (a read on a socket another thread is closing) read
 * a dead but valid Presa; with free() it would read freed memory. A server
 * keeps as many as it had connections at its busiest. */
static Presa       *g_prese_libere;      /* linked by Presa.libera_dopo */
static volatile int g_prese_m = 0;
static int          g_pid_ip  = 0;

static unsigned short scambia16(unsigned short v) { return (unsigned short)((v >> 8) | (v << 8)); }
static unsigned int   scambia32(unsigned int v)
{
    return (v >> 24) | ((v >> 8) & 0xFF00u) | ((v << 8) & 0xFF0000u) | (v << 24);
}
unsigned short htons(unsigned short v) { return scambia16(v); }
unsigned short ntohs(unsigned short v) { return scambia16(v); }
unsigned int   htonl(unsigned int v)   { return scambia32(v); }
unsigned int   ntohl(unsigned int v)   { return scambia32(v); }

static Presa *presa_di(int fd)
{
    Presa *p = (Presa *)fdl_ogg(fd, FDL_PRESA);

    return (p && p->usata) ? p : NULL;
}

/* =============================================================================
 * prese_al_figlio — the sockets of the child of fork (kernel 0.313, voce 33)
 *
 * The child has a copy of every Presa, and of every descriptor number, but in
 * ip.drv the connections, listeners, UDP ports and epoll sets belong to the
 * PARENT's process: a request of the child would be refused (EBADF), and a
 * close by the child must not close them for the parent. So the PARENT, which
 * owns them, tells ip.drv that the child is one more owner of each
 * (IP_MSG_EREDITA, ip.drv 0.021), before fork() returns to it. From then on
 * both use them, and a close by one leaves them to the other; the last close
 * closes. That is a prefork server: the parent listens, the children accept
 * (each accepted connection is its acceptor's).
 *
 * ! THE CHILD WAITS FOR IT (fork, «attesa»): until the parent has done, a
 * request of the child would be refused. A pipe made before fork carries one
 * byte from the parent when it is done; if the parent dies first the child
 * reads the end and goes on with what it got.
 * ! THE PARENT DOES IT, NOT THE CHILD, and that is on purpose: the parent is
 * an owner and alive, so ip.drv only has to check that the asker owns it. A
 * child asking for itself would have to prove it is the child of an owner
 * that may have exited meanwhile (the daemon that forks and leaves), and
 * ip.drv may have closed the orphan already.
 * ! A UDP_RICEVI IN FLIGHT IS THE PARENT'S: its answer goes to the parent's
 * mailbox, so the child's copy forgets it was waiting.
 * ! WITH AN ip.drv BEFORE 0.021 (-EINVAL) the child's sockets stay the
 * parent's, as before fork existed: the child cannot use them.
 * ============================================================================= */
#define P_IP_MSG_EREDITA    26
#define P_EREDITA_TCP       1
#define P_EREDITA_UDP       2
#define P_EREDITA_INS       3
typedef struct { unsigned int tipo, id, pid; } PEredita;

static int ip_esito(unsigned int tipo, const void *dati, unsigned int len);

/* In the parent, `figlio` just born: it becomes an owner of every socket.
 * ! ONCE PER SOCKET, not per descriptor: a dup'ed one would make the child
 * an owner twice, and its close would never free the connection. */
static void prese_al_figlio(int figlio)
{
    static unsigned int giro;
    FdlIndice   *ind = g_fdl;
    unsigned int b, i;

    if (ind == NULL || figlio <= 0) return;
    giro++;
    for (b = 0; b < ind->posti; b++) {
        FdLibc *blk = ind->blocco[b];

        if (blk == NULL) continue;
        for (i = 0; i < FDL_BLOCCO; i++) {
            PEredita e;

            e.pid = (unsigned int)figlio;
            e.id  = 0;
            if (blk[i].tipo == FDL_EPOLL) {
                e.tipo = P_EREDITA_INS;
                e.id   = (unsigned int)(uintptr_t)blk[i].ogg;
            } else if (blk[i].tipo == FDL_PRESA && blk[i].ogg != NULL) {
                Presa *p = (Presa *)blk[i].ogg;

                if (!p->usata || p->giro == giro) continue;
                p->giro = giro;
                if (p->tipo == S_SOCK_STREAM && p->id != 0) {
                    e.tipo = P_EREDITA_TCP;
                    e.id   = p->id;
                } else if (p->tipo == S_SOCK_DGRAM && p->udp_aperta) {
                    e.tipo = P_EREDITA_UDP;
                    e.id   = p->porta_loc;
                }
            }
            if (e.id) (void)ip_esito(P_IP_MSG_EREDITA, &e, sizeof(e));
        }
    }
}

/* In the child: what of the parent's state is not true here. */
static void prese_nel_figlio(void)
{
    FdlIndice   *ind = g_fdl;
    unsigned int b, i;

    g_prese_m = 0;              /* another thread of the parent may have held it */
    if (ind == NULL) return;
    for (b = 0; b < ind->posti; b++) {
        FdLibc *blk = ind->blocco[b];

        if (blk == NULL) continue;
        for (i = 0; i < FDL_BLOCCO; i++)
            if (blk[i].tipo == FDL_PRESA && blk[i].ogg != NULL)
                ((Presa *)blk[i].ogg)->udp_prenotata = 0;
    }
}

/* A Presa with no descriptor yet, one reference; NULL without memory. */
static Presa *presa_alloca(int tipo)
{
    Presa *p;

    mutex_prendi(&g_prese_m);
    p = g_prese_libere;
    if (p) g_prese_libere = (Presa *)p->libera_dopo;
    mutex_lascia(&g_prese_m);
    if (p == NULL) p = (Presa *)malloc(sizeof(Presa));
    if (p == NULL) return NULL;
    memset(p, 0, sizeof(Presa));
    p->usata = 1;
    p->rif   = 1;
    p->tipo  = tipo;
    g_prese_figlio = prese_nel_figlio;  /* fork: see there */
    g_prese_padre  = prese_al_figlio;
    return p;
}

static void presa_rendi(Presa *p)
{
    free(p->avanzo);
    free(p->udp_dato);
    p->avanzo = NULL;
    p->udp_dato = NULL;
    mutex_prendi(&g_prese_m);
    p->usata = 0;
    p->libera_dopo = g_prese_libere;
    g_prese_libere = p;
    mutex_lascia(&g_prese_m);
}

static int presa_nuova(int tipo)
{
    Presa *p = presa_alloca(tipo);
    int    fd;

    if (p == NULL) return -12;                          /* ENOMEM */
    fd = fdl_prendi(FDL_PRESA, p);
    if (fd < 0) presa_rendi(p);
    return fd;
}

/* Walking every socket: presa_quante() numbers to look at, presa_ennesima(i)
 * the socket with number i or NULL. */
static int presa_quante(void)
{
    FdlIndice *ind = __atomic_load_n(&g_fdl, __ATOMIC_ACQUIRE);
    return ind ? (int)(ind->posti * FDL_BLOCCO) : 0;
}
static Presa *presa_ennesima(int i) { return presa_di(i); }

/* The errno for a socket call on a number that is not a socket: ENOTSOCK if
 * the number is open (a file, a pipe), EBADF if it is not. */
static int presa_non(int fd)
{
    if (fd >= 0 && _syscall3(SYS_FCNTL, (uint32_t)fd, 1u /* F_GETFD */, 0) >= 0) return E_NOTSOCK;
    return EBADF;
}

static void dormi_ms(unsigned int ms)
{
    struct timespec t;

    t.tv_sec  = ms / 1000u;
    t.tv_nsec = (long)(ms % 1000u) * 1000000L;
    nanosleep(&t, NULL);
}

/* --- il dialogo con lo stack ------------------------------------------------ */
typedef struct { int pid; unsigned int tipo; } AttesaIp;

/* La risposta che si aspetta, oppure un ESITO: su una richiesta sbagliata lo
 * stack risponde con un ESITO anche quando la risposta buona sarebbe altro
 * (tcp_ricevi con un id che non c'e').
 *
 * ! UN FILTRO VEDE SOLO L'INTESTAZIONE, non i dati (IpcMessage della libc non
 * li porta): per UDP non puo' sapere di quale porta e' un datagramma. Per
 * questo i datagrammi li prende chiunque aspetti e li smista udp_smista(),
 * nella casella del socket giusto. */
static int filtro_ip(const IpcMessage *m, void *d)
{
    const AttesaIp *a = (const AttesaIp *)d;

    if ((int)m->sender_pid != a->pid) return IPC_ALTRUI;
    if (m->tipo == a->tipo) return IPC_MIO;
    if (m->tipo == P_IP_MSG_ESITO && a->tipo != P_IP_MSG_UDP_DATI) return IPC_MIO;
    return IPC_ALTRUI;
}

static int pid_ip(void)
{
    if (g_pid_ip <= 0) g_pid_ip = ipc_lookup("ip");
    return g_pid_ip;
}

/* Manda e aspetta; rende i byte della risposta (tipo in *tipo_r) o -errno. */
static int ip_chiedi(unsigned int tipo, const void *dati, unsigned int len,
                     unsigned int risp, void *buf, unsigned int max,
                     unsigned int *tipo_r)
{
    AttesaIp   a;
    IpcMessage meta;
    int        r, pid = pid_ip();

    if (pid <= 0) return -E_NETDOWN;
    if (ipc_send((unsigned int)pid, tipo, dati, len) < 0) {
        g_pid_ip = 0;               /* lo stack e' ripartito: si ricerca */
        return -E_NETDOWN;
    }
    a.pid = pid; a.tipo = risp;
    r = ipc_scegli(filtro_ip, &a, &meta, buf, max, 0);
    if (r >= 0 && tipo_r) *tipo_r = meta.tipo;
    return r;
}

/* ! A WAIT A SIGNAL CAN CUT SHORT (voce 37). The same as ip_chiedi, but the
 * wait for the answer ends on a caught signal (num = SYS_IPC_RECV_SEG, or
 * _SEG_R: restarted by the kernel when the handler has SA_RESTART). Then
 * IP_MSG_RITIRA: the stack answers the pending wait NOW, and it answers it
 * exactly once - either that answer, or the one that was already on its
 * way. Waiting for it leaves nothing stale in the mailbox for the next call.
 * *rotto = 1 when the signal came; the answer is in buf all the same. */
#define P_IP_MSG_RITIRA     27

/* ! A STACK BEFORE 0.026 answers RITIRA with ESITO -EINVAL, and its real
 * answer is still to come: that ESITO is eaten here, the real one awaited,
 * and from then on the waits are not cut (g_ritira_no). A kernel before
 * 0.346 has no SYS_IPC_RECV_SEG (-ENOSYS): the same. */
static int g_ritira_no = 0;

/* =============================================================================
 * THE INTERFACES (0.373, Qt's QNetworkInterface): getifaddrs, if_nameindex
 * and family, SIOCGIFCONF and the SIOCGIF* by name. Until then none had a
 * name and every list was empty.
 * The loopback is lo (index 1, 127.0.0.1/8); every card of ip.drv is ethK
 * (index K + 2), K its place in the stack's list (IP_MSG_INTERFACCE, ip.drv
 * 0.031, voce 101: rete0 is eth0, rete1 eth1...). An older stack drives one
 * card: eth0 from IP_MSG_STATO, as before.
 * ! IFF_RUNNING MEANS "ITS DRIVER IS ALIVE AND IT HAS AN ADDRESS": the stack
 * does not say whether the cable is in. No stack running: no interface at
 * all (with no stack the loopback does not answer either).
 * ============================================================================= */
#define P_IP_MSG_ARP          4
#define P_IP_MSG_ARP_R      131
#define P_IP_MSG_INTERFACCE  28
#define P_IP_MSG_INTERFACCE_R 138
#define P_ASPETTA_RETE      0xFFFFFFFEu     /* see IP_ASPETTA_RETE */
#define P_IF_PER_MSG         30
#define P_ARP_VOCI           16
typedef struct {
    char          nome[16];
    unsigned char mac[6], attiva, predefinita;
    PIpConfig     cfg;
} PInterfaccia;
typedef struct {
    unsigned int totale, da, n, gen;
    PInterfaccia v[P_IF_PER_MSG];
} PInterfacce;
typedef struct { unsigned char ip[4], mac[6]; unsigned int scade_fra_ms; } PArpVoce;
typedef struct { unsigned int n; PArpVoce voce[P_ARP_VOCI]; } PArpTabella;

typedef struct {
    char           nome[16];
    char           servizio[16];   /* the stack's name of the card (rete0...) */
    unsigned int   indice, flag, mtu;
    unsigned char  ip[4], maschera[4], bcast[4], mac[6], gateway[4];
    int            ha_ip, attiva, predefinita;
} Intf;

/* the layouts of <net/if.h> and <netpacket/packet.h>: one struct ifreq is
 * what SIOCGIFCONF steps by, the same size as the header's */
typedef struct {
    char nome[16];
    union {
        struct sockaddr ind;
        short           flag;
        int             valore;
        struct { unsigned long a, b; unsigned short c; unsigned char d, e, f; } mappa;
        char            nome2[16];
        char           *dati;
    } u;
} IfReq;
typedef struct {
    unsigned short sll_family, sll_protocol;
    int            sll_ifindex;
    unsigned short sll_hatype;
    unsigned char  sll_pkttype, sll_halen, sll_addr[8];
} SockLl;

/* one card of the stack as an interface */
static void intf_scheda(Intf *e, unsigned int k, const PIpConfig *c, const unsigned char mac[6],
                        int attiva, int pred, const char *servizio)
{
    unsigned int i;

    memset(e, 0, sizeof(*e));
    snprintf(e->nome, sizeof(e->nome), "eth%u", k);
    strncpy(e->servizio, servizio, sizeof(e->servizio) - 1);
    e->indice = k + 2u; e->mtu = 1500;
    memcpy(e->ip, c->ip, 4); memcpy(e->maschera, c->maschera, 4);
    memcpy(e->gateway, c->gateway, 4); memcpy(e->mac, mac, 6);
    e->ha_ip = (c->ip[0] | c->ip[1] | c->ip[2] | c->ip[3]) != 0;
    e->attiva = attiva; e->predefinita = pred;
    for (i = 0; i < 4; i++) e->bcast[i] = (unsigned char)(c->ip[i] | ~c->maschera[i]);
    /* BROADCAST MULTICAST, UP with its driver, RUNNING with an address too */
    e->flag = 0x2 | 0x1000 | (attiva ? 0x1u : 0u) | (attiva && e->ha_ip ? 0x40u : 0u);
}

/* the interfaces now, in *out (malloc'ed, the caller frees it): how many,
 * 0 with no stack (*out NULL). *gen: the stack's generation (see
 * IP_ASPETTA_RETE), 0 from a stack that does not count it. */
/* (D42 step 3) Linux's socket() for a seccomp filter to judge, before an
 * inet or netlink socket that is only messages to ip.drv: the kernel's
 * SYS_PRESA 311 creates nothing, it answers 0 or the filter's errno, and
 * opens ip.drv's door to a filtered process. A kernel before it: ENOSYS,
 * nothing to judge. */
static int presa_permessa(int dominio, int tipo, int protocollo)
{
    long r = _syscall3(311, (uint32_t)dominio, (uint32_t)tipo, (uint32_t)protocollo);

    return (r < 0 && r != -ENOSYS) ? (int)r : 0;
}

static int intf_elenco(Intf **out, unsigned int *gen)
{
    PInterfacce   l;
    unsigned char buf[IPC_MSG_MAX_DATA];
    unsigned int  t = 0, da = 0, k;
    int           n, quanti = 1, posti = 8;
    Intf         *v = (Intf *)malloc((size_t)posti * sizeof(Intf));

    *out = NULL;
    if (gen) *gen = 0;
    if (v == NULL) return 0;
    memset(&v[0], 0, sizeof(Intf));
    strcpy(v[0].nome, "lo"); strcpy(v[0].servizio, "lo");
    v[0].indice = 1; v[0].mtu = 65536; v[0].ha_ip = 1; v[0].attiva = 1;
    v[0].flag = 0x1 | 0x8 | 0x40;               /* UP LOOPBACK RUNNING */
    v[0].ip[0] = 127; v[0].ip[3] = 1; v[0].maschera[0] = 255;
    for (;;) {
        unsigned int q = da;

        n = ip_chiedi(P_IP_MSG_INTERFACCE, &q, sizeof(q), P_IP_MSG_INTERFACCE_R,
                      &l, sizeof(l), &t);
        if (n < 0) { free(v); return 0; }
        if (t != P_IP_MSG_INTERFACCE_R || n < 16) break;    /* an older stack */
        if (gen) *gen = l.gen;
        for (k = 0; k < l.n && k < P_IF_PER_MSG; k++) {
            if (quanti == posti) {
                Intf *w = (Intf *)realloc(v, (size_t)(posti *= 2) * sizeof(Intf));

                if (w == NULL) { free(v); return 0; }
                v = w;
            }
            intf_scheda(&v[quanti++], l.da + k, &l.v[k].cfg, l.v[k].mac,
                        l.v[k].attiva, l.v[k].predefinita, l.v[k].nome);
        }
        if (l.n == 0 || l.da + l.n >= l.totale) { *out = v; return quanti; }
        da = l.da + l.n;
    }
    /* ip.drv before 0.031: one card, IP_MSG_STATO */
    n = ip_chiedi(P_IP_MSG_STATO, NULL, 0, P_IP_MSG_STATO_R, buf, sizeof(buf), &t);
    if (n < (int)(sizeof(PIpConfig) + 6) || t != P_IP_MSG_STATO_R) { free(v); return 0; }
    {
        PIpConfig c;

        memcpy(&c, buf, sizeof(c));
        intf_scheda(&v[1], 0, &c, buf + sizeof(PIpConfig), 1, 1, "rete0");
    }
    *out = v;
    return 2;
}

static void intf_ind(struct sockaddr *a, const unsigned char ip[4])
{
    struct sockaddr_in *x = (struct sockaddr_in *)a;

    memset(x, 0, sizeof(*x));
    x->sin_family = 2;                          /* AF_INET */
    memcpy(&x->sin_addr, ip, 4);
}

/* *v: the list (the caller frees it), *e the one called nome */
static int intf_per_nome(const char *nome, Intf **v, Intf **e)
{
    int n = intf_elenco(v, NULL), i;

    for (i = 0; i < n; i++)
        if (strncmp(nome, (*v)[i].nome, 16) == 0) { *e = &(*v)[i]; return 0; }
    return -ENODEV;
}

static int intf_ioctl_v(unsigned long req, void *arg, Intf **pv);

static int intf_ioctl(unsigned long req, void *arg)
{
    Intf *v = NULL;
    int   r = intf_ioctl_v(req, arg, &v);

    free(v);
    return r;
}

static int intf_ioctl_v(unsigned long req, void *arg, Intf **pv)
{
    Intf  *v, *e = NULL;
    IfReq *q = (IfReq *)arg;
    int    n, i, r;

    if (req == 0x8912) {                        /* SIOCGIFCONF: the ones with an address */
        struct { int len; char *buf; } *c = arg;
        int quanti = 0;

        n = intf_elenco(pv, NULL);
        v = *pv;
        for (i = 0; i < n; i++) {
            if (!v[i].ha_ip) continue;
            if (c->buf) {
                if ((quanti + 1) * (int)sizeof(IfReq) > c->len) break;
                q = (IfReq *)c->buf + quanti;
                memset(q, 0, sizeof(*q));
                strncpy(q->nome, v[i].nome, 15);
                intf_ind(&q->u.ind, v[i].ip);
            }
            quanti++;
        }
        c->len = quanti * (int)sizeof(IfReq);
        return 0;
    }
    if (req == 0x8910) {                        /* SIOCGIFNAME: by index */
        n = intf_elenco(pv, NULL);
        v = *pv;
        for (i = 0; i < n; i++)
            if ((int)v[i].indice == q->u.valore) {
                memset(q->nome, 0, 16); strncpy(q->nome, v[i].nome, 15); return 0;
            }
        return -ENODEV;
    }
    if ((r = intf_per_nome(q->nome, pv, &e)) != 0) return r;
    switch (req) {
    case 0x8913: q->u.flag = (short)e->flag; return 0;                  /* FLAGS */
    case 0x8915: if (!e->ha_ip) return -E_ADDRNOTAVAIL;
                 intf_ind(&q->u.ind, e->ip); return 0;                  /* ADDR */
    case 0x891b: if (!e->ha_ip) return -E_ADDRNOTAVAIL;
                 intf_ind(&q->u.ind, e->maschera); return 0;            /* NETMASK */
    case 0x8919: if (!e->ha_ip || e->indice == 1) return -E_ADDRNOTAVAIL;
                 intf_ind(&q->u.ind, e->bcast); return 0;               /* BRDADDR */
    case 0x8921: q->u.valore = (int)e->mtu; return 0;                   /* MTU */
    case 0x8933: q->u.valore = (int)e->indice; return 0;                /* INDEX */
    case 0x8927: memset(&q->u.ind, 0, sizeof(q->u.ind));                /* HWADDR */
                 q->u.ind.sa_family = e->indice == 1 ? 772 : 1;         /* ARPHRD_LOOPBACK, _ETHER */
                 memcpy(q->u.ind.sa_data, e->mac, 6); return 0;
    default:     return -EINVAL;                /* a setter: not from here */
    }
}

unsigned int if_nametoindex(const char *nome)
{
    Intf        *v = NULL, *e;
    unsigned int k;

    if (!nome || intf_per_nome(nome, &v, &e) != 0) { free(v); errno = ENXIO; return 0; }
    k = e->indice;
    free(v);
    return k;
}

char *if_indextoname(unsigned int indice, char *nome)
{
    Intf *v = NULL;
    int   n = intf_elenco(&v, NULL), i;

    for (i = 0; i < n; i++)
        if (v[i].indice == indice) {
            strncpy(nome, v[i].nome, 15); nome[15] = 0;
            free(v);
            return nome;
        }
    free(v);
    errno = ENXIO;
    return NULL;
}

/* one block: the entries, then the names */
struct if_nameindex *if_nameindex(void)
{
    Intf                *v = NULL;
    int                  n, i;
    struct if_nameindex *e;
    char                *nomi;

    /* glibc asks a netlink socket: the same question for the filter */
    if ((n = presa_permessa(16 /* AF_NETLINK */, 3 /* SOCK_RAW */ | 02000000, 0)) < 0) { errno = -n; return NULL; }
    n = intf_elenco(&v, NULL);
    e = calloc(1, (size_t)(n + 1) * sizeof(*e) + (size_t)n * 16u);
    if (!e) { free(v); errno = ENOMEM; return NULL; }
    nomi = (char *)(e + n + 1);
    for (i = 0; i < n; i++) {
        e[i].if_index = v[i].indice;
        e[i].if_name  = nomi + i * 16;
        strncpy(e[i].if_name, v[i].nome, 15);
    }
    free(v);
    return e;
}
void if_freenameindex(struct if_nameindex *e) { free(e); }

/* getifaddrs: per interface an AF_PACKET entry (the MAC, as on Linux: Qt
 * reads the hardware address there) and an AF_INET one when it has an
 * address. One allocation, freed by freeifaddrs. */
struct ifaddrs {
    struct ifaddrs  *ifa_next;
    char            *ifa_name;
    unsigned int     ifa_flags;
    struct sockaddr *ifa_addr, *ifa_netmask, *ifa_ifu;
    void            *ifa_data;
};
typedef struct {
    struct ifaddrs     ifa;
    char               nome[16];
    union { struct sockaddr_in in; SockLl ll; } ind;
    struct sockaddr_in maschera, bcast;
} IfaVoce;

int getifaddrs(struct ifaddrs **out)
{
    Intf    *v = NULL;
    int      n, i, k = 0;
    IfaVoce *b;

    if (!out) { errno = EFAULT; return -1; }
    /* glibc asks a netlink socket: the same question for the filter */
    if ((n = presa_permessa(16 /* AF_NETLINK */, 3 /* SOCK_RAW */ | 02000000, 0)) < 0) { errno = -n; return -1; }
    n = intf_elenco(&v, NULL);
    b = calloc((size_t)(2 * n + 1), sizeof(IfaVoce));
    if (!b) { free(v); errno = ENOMEM; return -1; }
    for (i = 0; i < n; i++) {
        IfaVoce *e = &b[k++];

        strncpy(e->nome, v[i].nome, 15);
        e->ifa.ifa_name  = e->nome;
        e->ifa.ifa_flags = v[i].flag;
        e->ind.ll.sll_family  = 17;             /* AF_PACKET */
        e->ind.ll.sll_ifindex = (int)v[i].indice;
        e->ind.ll.sll_hatype  = v[i].indice == 1 ? 772 : 1;
        e->ind.ll.sll_halen   = 6;
        memcpy(e->ind.ll.sll_addr, v[i].mac, 6);
        e->ifa.ifa_addr = (struct sockaddr *)&e->ind.ll;
        if (!v[i].ha_ip) continue;
        e = &b[k++];
        strncpy(e->nome, v[i].nome, 15);
        e->ifa.ifa_name  = e->nome;
        e->ifa.ifa_flags = v[i].flag;
        intf_ind((struct sockaddr *)&e->ind.in, v[i].ip);
        intf_ind((struct sockaddr *)&e->maschera, v[i].maschera);
        e->ifa.ifa_addr    = (struct sockaddr *)&e->ind.in;
        e->ifa.ifa_netmask = (struct sockaddr *)&e->maschera;
        if (v[i].indice != 1) {
            intf_ind((struct sockaddr *)&e->bcast, v[i].bcast);
            e->ifa.ifa_ifu = (struct sockaddr *)&e->bcast;
        }
    }
    free(v);
    for (i = 0; i + 1 < k; i++) b[i].ifa.ifa_next = &b[i + 1].ifa;
    *out = k ? &b[0].ifa : NULL;
    if (!k) free(b);
    return 0;
}

void freeifaddrs(struct ifaddrs *a) { free(a); }

static int ip_chiedi_seg(unsigned int tipo, const void *dati, unsigned int len,
                         unsigned int risp, void *buf, unsigned int max,
                         unsigned int *tipo_r, unsigned int num, int *rotto)
{
    AttesaIp   a;
    IpcMessage meta;
    int        r, pid = pid_ip();

    *rotto = 0;
    if (pid <= 0) return -E_NETDOWN;
    if (ipc_send((unsigned int)pid, tipo, dati, len) < 0) {
        g_pid_ip = 0;
        return -E_NETDOWN;
    }
    a.pid = pid; a.tipo = risp;
    r = ipc_scegli_su(filtro_ip, &a, &meta, buf, max, 0, g_ritira_no ? SYS_IPC_RECV_TMO : num);
    if (r == -ENOSYS && !g_ritira_no) {     /* a kernel before 0.346 */
        g_ritira_no = 1;
        r = ipc_scegli_su(filtro_ip, &a, &meta, buf, max, 0, SYS_IPC_RECV_TMO);
    }
    if (r == -EINTR) {
        *rotto = 1;
        if (ipc_send((unsigned int)pid, P_IP_MSG_RITIRA, NULL, 0) < 0) return -EINTR;
        r = ipc_scegli_su(filtro_ip, &a, &meta, buf, max, 0, SYS_IPC_RECV_TMO);
        /* ! (0.349) ALSO WHEN THE ANSWER ITSELF IS AN ESITO (accept, connect):
         * neither ever gets -EINVAL from the stack, an old stack does */
        if (r >= (int)sizeof(int) && meta.tipo == P_IP_MSG_ESITO) {
            int codice;

            memcpy(&codice, buf, sizeof(codice));
            if (codice == -EINVAL) {        /* an old stack: see g_ritira_no */
                g_ritira_no = 1;
                *rotto = 0;
                r = ipc_scegli_su(filtro_ip, &a, &meta, buf, max, 0, SYS_IPC_RECV_TMO);
            }
        }
    }
    if (r >= 0 && tipo_r) *tipo_r = meta.tipo;
    return r;
}

static int ip_esito(unsigned int tipo, const void *dati, unsigned int len)
{
    int codice = -EIO;
    int r = ip_chiedi(tipo, dati, len, P_IP_MSG_ESITO, &codice, sizeof(codice), NULL);

    if (r < 0) return r;
    return r < (int)sizeof(codice) ? -EIO : codice;
}

/* ip_esito that a signal or pthread_cancel cuts short (0.349: accept and
 * connect, ip.drv 0.027). *rotto as in ip_chiedi_seg; the stack's answer
 * is the result all the same (an accept that made it, or -EINTR). */
static int ip_esito_seg(unsigned int tipo, const void *dati, unsigned int len,
                        unsigned int num, int *rotto)
{
    int          codice = -EIO;
    unsigned int t = 0;
    int          r = ip_chiedi_seg(tipo, dati, len, P_IP_MSG_ESITO, &codice, sizeof(codice),
                                   &t, num, rotto);

    if (r < 0) return r;
    return r < (int)sizeof(codice) ? -EIO : codice;
}

static int tcp_info(Presa *p, PTcpInfo *info)
{
    PTcpRif      r;
    unsigned int t = 0;
    int          n;

    memset(info, 0, sizeof(*info));
    r.id = p->id;
    n = ip_chiedi(P_IP_MSG_TCP_STATO, &r, sizeof(r), P_IP_MSG_TCP_INFO,
                  info, sizeof(*info), &t);
    if (n < 0) return n;
    return t == P_IP_MSG_TCP_INFO ? 0 : -EIO;
}

static int presa_errore(int e) { errno = e < 0 ? -e : e; return -1; }

/* ! WAITING FOR A SOCKET IS DONE BY THE STACK (ip.drv 0.016, 26 October
 * 2026): IP_MSG_TCP_ASPETTA sleeps in ip.drv until one of the connections
 * is ready, or `ms` passes (0 = no timeout, P_ASPETTA_SUBITO = answer now).
 * Until then poll(), and recv/send with a timeout, asked the state of every
 * socket every 10 ms: a thread waiting for a reply cost 100 questions per
 * second, and it heard the reply up to 10 ms late (the MariaDB stress test:
 * a median of 10 ms per statement). ev[i] gets the IP_EV_* of p[i], 0 if not
 * ready. Returns how many are ready, or -errno: -EAGAIN when the stack has no
 * room for another wait, -EINVAL from a stack before 0.016 (g_aspetta_no). */
static int g_aspetta_no = 0;

static int tcp_aspetta(Presa *const *p, const unsigned int *voluti,
                       unsigned int *ev, unsigned int n, unsigned int ms,
                       unsigned int num)
{
    PTcpAspetta  a, r;
    unsigned int i, j, t = 0;
    int          k, pronti = 0, rotto = 0;

    if (g_aspetta_no) return -EINVAL;
    if (n > P_ASPETTA_MAX) n = P_ASPETTA_MAX;
    a.timeout_ms = ms;
    a.n          = n;
    for (i = 0; i < n; i++) {
        a.voce[i].id     = p[i]->id;
        a.voce[i].eventi = voluti[i];
        ev[i]            = 0;
    }
    k = ip_chiedi_seg(P_IP_MSG_TCP_ASPETTA, &a, 2u * sizeof(unsigned int) + n * sizeof(PTcpVoce),
                      P_IP_MSG_TCP_PRONTE, &r, sizeof(r), &t, num, &rotto);
    if (k < 0) return k;
    if (t == P_IP_MSG_ESITO) {
        int codice = -EIO;

        memcpy(&codice, &r, sizeof(codice));
        if (codice == -EINVAL) g_aspetta_no = 1;
        return codice < 0 ? codice : -EIO;
    }
    if (k < (int)(2u * sizeof(unsigned int))) return -EIO;
    for (j = 0; j < r.n && j < P_ASPETTA_MAX; j++)
        for (i = 0; i < n; i++)
            if (a.voce[i].id == r.voce[j].id && ev[i] == 0) {
                ev[i] = r.voce[j].eventi;
                pronti++;
                break;
            }
    /* cut short by a signal with nothing ready: EINTR (voce 37) */
    if (rotto && pronti == 0) return -EINTR;
    return pronti;
}

/* One socket: the events, 0 when `ms` passed, -errno. */
static int tcp_aspetta_una(Presa *p, unsigned int voluti, unsigned int ms)
{
    unsigned int ev = 0;
    /* send and recv start again after a handler with SA_RESTART */
    int          r = tcp_aspetta(&p, &voluti, &ev, 1, ms, SYS_IPC_RECV_SEG_R);

    return r < 0 ? r : (int)ev;
}

/* --- creare e legare ---------------------------------------------------------- */
/* =============================================================================
 * UNIX SOCKETS WITH A NAME (kernel 0.382, voce 144: LibreOffice's osl pipe,
 * Qt's QLocalServer). They are the kernel's, as the pairs: socket(AF_UNIX)
 * is an FD_UNIX_PRESA, connect and accept give FD_UNIX ends. Each socket
 * call below looks at the libc's own sockets (ip.drv) first; a descriptor
 * that is not one goes to unix_k, and the kernel's -ENOTSOCK says it is not
 * a socket at all. A kernel before 0.382 says -ENOSYS: as before, AF_UNIX is
 * not supported.
 * ============================================================================= */
/* struct sockaddr_un of libc.h, which this file does not include */
struct sockaddr_un {
    unsigned short sun_family;
    char           sun_path[108];
};

static long unix_k(unsigned int op, int fd, uintptr_t b, uintptr_t c)
{
    return (long)_syscall5(SYS_UNIX_PRESA, op, (uintptr_t)fd, b, c, 0);
}

/* the length of sun_path in a sockaddr of `len` bytes */
static int unix_nome(const struct sockaddr *a, unsigned int len, const char **nome, unsigned int *l)
{
    const struct sockaddr_un *u = (const struct sockaddr_un *)a;

    if (!a || len <= __builtin_offsetof(struct sockaddr_un, sun_path)) return -EINVAL;
    if (u->sun_family != 1 /* AF_UNIX */) return -E_AFNOSUPPORT;
    *nome = u->sun_path;
    *l = len - (unsigned int)__builtin_offsetof(struct sockaddr_un, sun_path);
    if (*l > sizeof(u->sun_path)) *l = sizeof(u->sun_path);
    return 0;
}

/* a name back into a sockaddr_un, cut to *len as POSIX wants; *len says how
 * long the whole one is */
static void unix_scrivi(struct sockaddr *a, unsigned int *len, const char *nome, unsigned int l)
{
    struct sockaddr_un u;
    unsigned int       tutto;

    memset(&u, 0, sizeof(u));
    u.sun_family = 1;
    if (l > sizeof(u.sun_path)) l = sizeof(u.sun_path);
    memcpy(u.sun_path, nome, l);
    tutto = (unsigned int)__builtin_offsetof(struct sockaddr_un, sun_path) + l +
            (l && nome[0] && l < sizeof(u.sun_path) ? 1u : 0u);
    if (a && len) memcpy(a, &u, *len < tutto ? *len : tutto);
    if (len) *len = tutto;
}

/* the kernel's answer made POSIX; ENOTSOCK on what is no socket at all */
static int unix_esito(long r, int fd)
{
    if (r == -E_NOTSOCK || r == -ENOSYS) return presa_errore(presa_non(fd));
    if (r < 0) return presa_errore((int)r);
    return (int)r;
}

/* =============================================================================
 * NETLINK (D20c, 9 December 2026: "si fai la B nella libc")
 *
 * socket(AF_NETLINK, SOCK_RAW or SOCK_DGRAM, NETLINK_ROUTE) as on Linux, for
 * whoever watches the network: Firefox (a cable pulled, the address changed
 * by DHCP: it tries the pages again and drops the dead connections), GLib's
 * GNetworkMonitor (GTK, GIMP), iproute-like tools. The network is not in the
 * kernel but in ip.drv, so the socket is the libc's, as the TCP ones are:
 *   - a request (RTM_GETLINK, GETADDR, GETROUTE, GETNEIGH, dump or not) is
 *     answered here, from the stack's list of cards (IP_MSG_INTERFACCE) and
 *     their ARP tables, and the answer queues in the socket as datagrams;
 *   - the groups (RTMGRP_LINK, IPV4_IFADDR, IPV4_ROUTE) get RTM_NEW and
 *     RTM_DEL notices: ip.drv counts a generation of its cards, the socket
 *     keeps the state it last saw, and when the generation moves the two
 *     are compared - what changed becomes the notices Linux would send;
 *   - poll waits for the generation in ip.drv (IP_ASPETTA_RETE), as for a
 *     TCP connection: nothing is asked while nothing changes.
 * Links are lo (1) and ethK (K + 2) as getifaddrs has them. Routes are what
 * the stack does: per card its network (main table, scope link) and its
 * address (local table), the loopback's two local routes, one default route
 * by the default card's gateway.
 * ! CHANGING THE NETWORK BY NETLINK is root's (EPERM otherwise, as without
 * CAP_NET_ADMIN): RTM_NEWADDR/DELADDR set a card's one address (the stack
 * keeps ONE per card: a new one replaces it), RTM_NEWROUTE/DELROUTE with
 * dst_len 0 its gateway; other routes do not exist in the stack: EOPNOTSUPP.
 * ! NEIGHBOURS ARE DUMPED, NOT ANNOUNCED: an ARP entry comes and goes every
 * few seconds, and every change would wake every watcher.
 * ! NOT IN EPOLL (EPERM, as other libc sockets that ip.drv cannot wait for).
 * ============================================================================= */
#define S_AF_NETLINK      16
#define S_SOCK_RAW        3
#define S_SOL_NETLINK     270
#define P_TIPO_NL         0x4E4C        /* Presa.tipo of a netlink socket */
#define NL_DATAGRAMMA     4096          /* a dump's datagram, NLMSG_GOODSIZE of 4 KB pages */
#define NL_ALLINEA(x)     (((x) + 3u) & ~3u)

#define N_NLMSG_NOOP      1
#define N_NLMSG_ERROR     2
#define N_NLMSG_DONE      3
#define N_NLM_F_REQUEST   0x01
#define N_NLM_F_MULTI     0x02
#define N_NLM_F_ACK       0x04
#define N_NLM_F_DUMP      0x300
#define N_NLM_F_CAPPED    0x100
#define N_RTM_NEWLINK     16
#define N_RTM_DELLINK     17
#define N_RTM_GETLINK     18
#define N_RTM_NEWADDR     20
#define N_RTM_DELADDR     21
#define N_RTM_GETADDR     22
#define N_RTM_NEWROUTE    24
#define N_RTM_DELROUTE    25
#define N_RTM_GETROUTE    26
#define N_RTM_NEWNEIGH    28
#define N_RTM_GETNEIGH    30
#define N_GRP_LINK        0x01
#define N_GRP_IFADDR      0x10
#define N_GRP_ROUTE       0x40
#define N_RT_MAIN         254
#define N_RT_LOCALE       255
#define N_RTM_F_CLONED    0x200
#define N_RTM_F_FIB_MATCH 0x2000

typedef struct NlPacco {
    struct NlPacco *dopo;
    unsigned int    len, gruppo;    /* gruppo: the mask it was sent to, 0 = an answer */
    unsigned char   d[NL_DATAGRAMMA];
} NlPacco;

typedef struct {
    volatile int  m;
    unsigned int  porta;            /* nl_pid, 0 = not bound yet */
    unsigned int  gruppi;           /* RTMGRP_* */
    unsigned int  gen;              /* the stack's generation of `visto` */
    Intf         *visto;
    int           n_visto;
    NlPacco      *testa, *coda;
    int           tipo;             /* SOCK_RAW or SOCK_DGRAM, for SO_TYPE */
    int           cap_ack, stretto;
    unsigned int  dest;             /* connect: the peer's nl_pid (only 0 exists) */
} Netlink;

/* one message being written */
typedef struct { unsigned char b[512]; unsigned int len; } NlMsg;

static void nm_inizia(NlMsg *m, unsigned int tipo, unsigned int flag,
                      unsigned int seq, unsigned int pid)
{
    unsigned short t = (unsigned short)tipo, f = (unsigned short)flag;

    memset(m->b, 0, 16);
    memcpy(m->b + 4, &t, 2); memcpy(m->b + 6, &f, 2);
    memcpy(m->b + 8, &seq, 4); memcpy(m->b + 12, &pid, 4);
    m->len = 16;
}
static void nm_dati(NlMsg *m, const void *d, unsigned int n)
{
    if (m->len + NL_ALLINEA(n) > sizeof(m->b)) return;
    memset(m->b + m->len, 0, NL_ALLINEA(n));
    memcpy(m->b + m->len, d, n);
    m->len += NL_ALLINEA(n);
}
static void nm_attr(NlMsg *m, unsigned int tipo, const void *d, unsigned int n)
{
    unsigned short l = (unsigned short)(4u + n), t = (unsigned short)tipo;

    if (m->len + 4u + NL_ALLINEA(n) > sizeof(m->b)) return;
    memset(m->b + m->len, 0, 4u + NL_ALLINEA(n));
    memcpy(m->b + m->len, &l, 2); memcpy(m->b + m->len + 2, &t, 2);
    memcpy(m->b + m->len + 4, d, n);
    m->len += 4u + NL_ALLINEA(n);
}
static void nm_attr32(NlMsg *m, unsigned int tipo, unsigned int v) { nm_attr(m, tipo, &v, 4); }
static void nm_fine(NlMsg *m) { memcpy(m->b, &m->len, 4); }

/* the datagram being filled goes into the queue */
static void nl_accoda(Netlink *nl, NlPacco **c)
{
    if (*c == NULL) return;
    (*c)->dopo = NULL;
    if (nl->coda) nl->coda->dopo = *c; else nl->testa = *c;
    nl->coda = *c;
    *c = NULL;
}
/* m into the datagram *c: a new one when it does not fit (or none yet) */
static void nl_metti(Netlink *nl, NlPacco **c, const NlMsg *m, unsigned int gruppo)
{
    if (*c && (*c)->len + m->len > NL_DATAGRAMMA) nl_accoda(nl, c);
    if (*c == NULL) {
        *c = (NlPacco *)malloc(sizeof(NlPacco));
        if (*c == NULL) return;             /* no memory: lost, as an overrun */
        (*c)->len = 0;
        (*c)->gruppo = gruppo;
    }
    memcpy((*c)->d + (*c)->len, m->b, m->len);
    (*c)->len += m->len;
}

static unsigned int nl_prefisso(const unsigned char m[4])
{
    unsigned int n = 0, i;

    for (i = 0; i < 4; i++) { unsigned char b = m[i]; while (b & 0x80) { n++; b = (unsigned char)(b << 1); } }
    return n;
}
static void nl_maschera(unsigned int pref, unsigned char m[4])
{
    unsigned int i;

    for (i = 0; i < 4; i++) {
        unsigned int q = pref >= 8 ? 8 : pref;

        m[i] = (unsigned char)(q ? 0xFF << (8 - q) : 0);
        pref -= q;
    }
}

/* --- what the stack is, as netlink says it ------------------------------------- */
static void nl_link(NlMsg *m, const Intf *e, unsigned int tipo, unsigned int flag,
                    unsigned int seq, unsigned int pid, unsigned int cambiati)
{
    struct { unsigned char fam, pad; unsigned short tipo; int indice; unsigned int flag, cambio; } i;
    unsigned char bc[6], stato;
    unsigned int  f = e->flag | ((e->flag & 0x40) ? 0x10000u : 0u);    /* IFF_LOWER_UP */

    nm_inizia(m, tipo, flag, seq, pid);
    memset(&i, 0, sizeof(i));
    i.tipo   = (unsigned short)(e->indice == 1 ? 772 : 1);   /* ARPHRD_LOOPBACK, _ETHER */
    i.indice = (int)e->indice;
    i.flag   = f;
    i.cambio = cambiati;
    nm_dati(m, &i, sizeof(i));
    nm_attr(m, 3 /* IFLA_IFNAME */, e->nome, (unsigned int)strlen(e->nome) + 1u);
    nm_attr32(m, 4 /* IFLA_MTU */, e->mtu);
    nm_attr(m, 1 /* IFLA_ADDRESS */, e->mac, 6);
    memset(bc, e->indice == 1 ? 0 : 0xFF, 6);
    nm_attr(m, 2 /* IFLA_BROADCAST */, bc, 6);
    /* IF_OPER_UNKNOWN for lo (Linux says so), UP or DOWN */
    stato = (unsigned char)(e->indice == 1 ? 0 : ((f & 0x10000u) ? 6 : 2));
    nm_attr(m, 16 /* IFLA_OPERSTATE */, &stato, 1);
    stato = 0;
    nm_attr(m, 17 /* IFLA_LINKMODE */, &stato, 1);
    nm_attr32(m, 13 /* IFLA_TXQLEN */, 1000);
    nm_fine(m);
}

static void nl_ind(NlMsg *m, const Intf *e, unsigned int tipo, unsigned int flag,
                   unsigned int seq, unsigned int pid)
{
    struct { unsigned char fam, pref, flag, scope; unsigned int indice; } a;

    nm_inizia(m, tipo, flag, seq, pid);
    a.fam    = 2;
    a.pref   = (unsigned char)nl_prefisso(e->maschera);
    a.flag   = 0x80;                                    /* IFA_F_PERMANENT */
    a.scope  = (unsigned char)(e->indice == 1 ? 254 : 0); /* host, universe */
    a.indice = e->indice;
    nm_dati(m, &a, sizeof(a));
    nm_attr(m, 1 /* IFA_ADDRESS */, e->ip, 4);
    nm_attr(m, 2 /* IFA_LOCAL */, e->ip, 4);
    if (e->indice != 1) nm_attr(m, 4 /* IFA_BROADCAST */, e->bcast, 4);
    nm_attr(m, 3 /* IFA_LABEL */, e->nome, (unsigned int)strlen(e->nome) + 1u);
    nm_attr32(m, 8 /* IFA_FLAGS */, 0x80);
    nm_fine(m);
}

typedef struct {
    unsigned char tabella, tipo, scope, proto, dst_len, ha_gw, ha_src;
    unsigned char dst[4], gw[4], src[4];
    unsigned int  oif;
} NlRotta;

/* the routes of the list v: how many into r (room for 3 per interface + 1) */
static int nl_rotte(const Intf *v, int n, NlRotta *r)
{
    int i, k = 0, j;

    for (i = 0; i < n; i++) {
        const Intf *e = &v[i];

        if (!e->ha_ip || !(e->flag & 0x1)) continue;
        if (e->indice == 1) {
            /* local 127.0.0.0/8 and 127.0.0.1 dev lo */
            for (j = 0; j < 2; j++) {
                NlRotta *x = &r[k++];

                memset(x, 0, sizeof(*x));
                x->tabella = N_RT_LOCALE; x->tipo = 2; x->scope = 254; x->proto = 2;
                x->dst[0] = 127; x->dst_len = 8;
                if (j) { x->dst[3] = 1; x->dst_len = 32; }
                memcpy(x->src, e->ip, 4); x->ha_src = 1; x->oif = 1;
            }
            continue;
        }
        r[k].tabella = N_RT_MAIN; r[k].tipo = 1; r[k].scope = 253; r[k].proto = 2;
        for (j = 0; j < 4; j++) r[k].dst[j] = (unsigned char)(e->ip[j] & e->maschera[j]);
        r[k].dst_len = (unsigned char)nl_prefisso(e->maschera);
        r[k].ha_gw = 0; memcpy(r[k].src, e->ip, 4); r[k].ha_src = 1; r[k].oif = e->indice;
        memset(r[k].gw, 0, 4);
        k++;
        memset(&r[k], 0, sizeof(r[k]));
        r[k].tabella = N_RT_LOCALE; r[k].tipo = 2; r[k].scope = 254; r[k].proto = 2;
        memcpy(r[k].dst, e->ip, 4); r[k].dst_len = 32;
        memcpy(r[k].src, e->ip, 4); r[k].ha_src = 1; r[k].oif = e->indice;
        k++;
        if (e->predefinita && (e->gateway[0] | e->gateway[1] | e->gateway[2] | e->gateway[3])) {
            memset(&r[k], 0, sizeof(r[k]));
            r[k].tabella = N_RT_MAIN; r[k].tipo = 1; r[k].scope = 0; r[k].proto = 3;  /* boot */
            memcpy(r[k].gw, e->gateway, 4); r[k].ha_gw = 1; r[k].oif = e->indice;
            k++;
        }
    }
    return k;
}

static void nl_rotta(NlMsg *m, const NlRotta *x, unsigned int tipo, unsigned int flag,
                     unsigned int seq, unsigned int pid, unsigned int rflag)
{
    struct {
        unsigned char fam, dst_len, src_len, tos, tabella, proto, scope, tipo;
        unsigned int  flag;
    } t;

    nm_inizia(m, tipo, flag, seq, pid);
    memset(&t, 0, sizeof(t));
    t.fam = 2; t.dst_len = x->dst_len; t.tabella = x->tabella; t.proto = x->proto;
    t.scope = x->scope; t.tipo = x->tipo; t.flag = rflag;
    nm_dati(m, &t, sizeof(t));
    nm_attr32(m, 15 /* RTA_TABLE */, x->tabella);
    if (x->dst_len) nm_attr(m, 1 /* RTA_DST */, x->dst, 4);
    if (x->ha_gw)   nm_attr(m, 5 /* RTA_GATEWAY */, x->gw, 4);
    if (x->ha_src)  nm_attr(m, 7 /* RTA_PREFSRC */, x->src, 4);
    nm_attr32(m, 4 /* RTA_OIF */, x->oif);
    nm_fine(m);
}

/* --- the notices: what changed since the socket last looked ---------------------- */
static const Intf *nl_trova(const Intf *v, int n, unsigned int indice)
{
    int i;

    for (i = 0; i < n; i++) if (v[i].indice == indice) return &v[i];
    return NULL;
}

/* the generation moved: the notices of the groups, each its own datagram as
 * Linux sends them. Called with nl->m held. */
static void nl_aggiorna(Netlink *nl)
{
    Intf        *v = NULL;
    unsigned int gen = 0;
    int          n = intf_elenco(&v, &gen), i, j, nr0, nr1;
    NlPacco     *c = NULL;
    NlMsg        m;
    NlRotta     *r0, *r1;

    if (v == NULL) return;                  /* no stack: nothing new to say */
    if (gen == nl->gen) { free(v); return; }
    if (nl->gruppi & N_GRP_LINK) {
        for (i = 0; i < n; i++) {
            const Intf *o = nl_trova(nl->visto, nl->n_visto, v[i].indice);

            if (o && o->flag == v[i].flag && memcmp(o->mac, v[i].mac, 6) == 0 &&
                strcmp(o->nome, v[i].nome) == 0) continue;
            nl_link(&m, &v[i], N_RTM_NEWLINK, 0, 0, 0, o ? (o->flag ^ v[i].flag) : 0xFFFFFFFFu);
            nl_metti(nl, &c, &m, N_GRP_LINK); nl_accoda(nl, &c);
        }
        for (i = 0; i < nl->n_visto; i++)
            if (!nl_trova(v, n, nl->visto[i].indice)) {
                nl_link(&m, &nl->visto[i], N_RTM_DELLINK, 0, 0, 0, 0);
                nl_metti(nl, &c, &m, N_GRP_LINK); nl_accoda(nl, &c);
            }
    }
    if (nl->gruppi & N_GRP_IFADDR) {
        for (i = 0; i < nl->n_visto; i++) {
            const Intf *o = &nl->visto[i], *e = nl_trova(v, n, o->indice);

            if (!o->ha_ip) continue;
            if (e && e->ha_ip && memcmp(e->ip, o->ip, 4) == 0 && memcmp(e->maschera, o->maschera, 4) == 0)
                continue;
            nl_ind(&m, o, N_RTM_DELADDR, 0, 0, 0);
            nl_metti(nl, &c, &m, N_GRP_IFADDR); nl_accoda(nl, &c);
        }
        for (i = 0; i < n; i++) {
            const Intf *e = &v[i], *o = nl_trova(nl->visto, nl->n_visto, e->indice);

            if (!e->ha_ip) continue;
            if (o && o->ha_ip && memcmp(e->ip, o->ip, 4) == 0 && memcmp(e->maschera, o->maschera, 4) == 0)
                continue;
            nl_ind(&m, e, N_RTM_NEWADDR, 0, 0, 0);
            nl_metti(nl, &c, &m, N_GRP_IFADDR); nl_accoda(nl, &c);
        }
    }
    if (nl->gruppi & N_GRP_ROUTE) {
        r0 = (NlRotta *)malloc((size_t)(3 * nl->n_visto + 4) * sizeof(NlRotta));
        r1 = (NlRotta *)malloc((size_t)(3 * n + 4) * sizeof(NlRotta));
        if (r0 && r1) {
            nr0 = nl_rotte(nl->visto, nl->n_visto, r0);
            nr1 = nl_rotte(v, n, r1);
            for (i = 0; i < nr0; i++) {
                for (j = 0; j < nr1; j++) if (memcmp(&r0[i], &r1[j], sizeof(NlRotta)) == 0) break;
                if (j < nr1) continue;
                nl_rotta(&m, &r0[i], N_RTM_DELROUTE, 0, 0, 0, 0);
                nl_metti(nl, &c, &m, N_GRP_ROUTE); nl_accoda(nl, &c);
            }
            for (i = 0; i < nr1; i++) {
                for (j = 0; j < nr0; j++) if (memcmp(&r1[i], &r0[j], sizeof(NlRotta)) == 0) break;
                if (j < nr0) continue;
                nl_rotta(&m, &r1[i], N_RTM_NEWROUTE, 0, 0, 0, 0);
                nl_metti(nl, &c, &m, N_GRP_ROUTE); nl_accoda(nl, &c);
            }
        }
        free(r0); free(r1);
    }
    free(nl->visto);
    nl->visto = v; nl->n_visto = n; nl->gen = gen;
}

/* the state the notices start from: the groups were just chosen */
static void nl_base(Netlink *nl)
{
    free(nl->visto);
    nl->visto = NULL; nl->n_visto = 0;
    nl->n_visto = intf_elenco(&nl->visto, &nl->gen);
}

/* --- the requests ---------------------------------------------------------------- */
static void nl_errore(Netlink *nl, const unsigned char *rich, unsigned int rlen, int err)
{
    NlPacco     *c = NULL;
    NlMsg        m;
    unsigned int seq, q;

    memcpy(&seq, rich + 8, 4);
    /* the request whole, or its header only (an ack, NETLINK_CAP_ACK) */
    q = (err == 0 || nl->cap_ack) ? 16u : rlen;
    if (q > sizeof(m.b) - 20u) q = 16u;
    nm_inizia(&m, N_NLMSG_ERROR, q == 16u ? N_NLM_F_CAPPED : 0, seq, nl->porta);
    memcpy(m.b + 16, &err, 4);
    memcpy(m.b + 20, rich, q);
    m.len = NL_ALLINEA(20u + q);
    nm_fine(&m);
    nl_metti(nl, &c, &m, 0);
    nl_accoda(nl, &c);
}

static void nl_fatto(Netlink *nl, NlPacco **c, unsigned int seq)
{
    NlMsg m;
    int   zero = 0;

    nm_inizia(&m, N_NLMSG_DONE, N_NLM_F_MULTI, seq, nl->porta);
    nm_dati(&m, &zero, 4);
    nm_fine(&m);
    nl_metti(nl, c, &m, 0);
    nl_accoda(nl, c);
}

/* the attribute `tipo` of a request after `testa` bytes of its own header */
static const unsigned char *nl_attr_di(const unsigned char *rich, unsigned int rlen,
                                       unsigned int testa, unsigned int tipo, unsigned int *n)
{
    unsigned int o = 16u + NL_ALLINEA(testa);

    while (o + 4u <= rlen) {
        unsigned short l, t;

        memcpy(&l, rich + o, 2); memcpy(&t, rich + o + 2, 2);
        if (l < 4u || o + l > rlen) break;
        if ((t & 0x3FFFu) == tipo) { *n = l - 4u; return rich + o + 4; }
        o += NL_ALLINEA(l);
    }
    return NULL;
}

/* the route the stack takes to dst (if_per of ip.drv): its index in r, -1 */
static int nl_cerca_rotta(const NlRotta *r, int nr, const unsigned char dst[4])
{
    int i, migliore = -1;

    for (i = 0; i < nr; i++) {
        unsigned char m[4];
        int           j, ok = 1;

        nl_maschera(r[i].dst_len, m);
        for (j = 0; j < 4; j++) if ((dst[j] & m[j]) != (r[i].dst[j] & m[j])) ok = 0;
        if (!ok) continue;
        /* the longest prefix; the local table first on a tie */
        if (migliore < 0 || r[i].dst_len > r[migliore].dst_len ||
            (r[i].dst_len == r[migliore].dst_len && r[i].tabella == N_RT_LOCALE))
            migliore = i;
    }
    return migliore;
}

/* a change of the network (root's): through IP_MSG_CONFIG_IF */
#define P_IP_MSG_CONFIG_IF 29
typedef struct { char nome[16]; PIpConfig cfg; } PConfigIf;

static int nl_cambia(unsigned int tipo, const unsigned char *rich, unsigned int rlen)
{
    Intf        *v = NULL, *e = NULL;
    int          n, i, r;
    PConfigIf    ci;
    unsigned int al;
    const unsigned char *a;

    if (getuid() != 0) return -EPERM;
    n = intf_elenco(&v, NULL);
    if (tipo == N_RTM_NEWADDR || tipo == N_RTM_DELADDR) {
        unsigned int indice;

        if (rlen < 16u + 8u) { free(v); return -EINVAL; }
        memcpy(&indice, rich + 16 + 4, 4);
        for (i = 0; i < n; i++) if (v[i].indice == indice) e = &v[i];
        if (!e) { free(v); return -ENODEV; }
        if (e->indice == 1) { free(v); return -E_OPNOTSUPP; }  /* lo is the stack's own */
        memset(&ci, 0, sizeof(ci));
        strncpy(ci.nome, e->servizio, 15);
        memcpy(ci.cfg.ip, e->ip, 4); memcpy(ci.cfg.maschera, e->maschera, 4);
        memcpy(ci.cfg.gateway, e->gateway, 4);
        a = nl_attr_di(rich, rlen, 8, 2 /* IFA_LOCAL */, &al);
        if (!a) a = nl_attr_di(rich, rlen, 8, 1 /* IFA_ADDRESS */, &al);
        if (tipo == N_RTM_NEWADDR) {
            if (!a || al != 4 || rich[16] != 2) { free(v); return -EINVAL; }
            memcpy(ci.cfg.ip, a, 4);
            nl_maschera(rich[17], ci.cfg.maschera);
        } else {
            if (a && al == 4 && memcmp(a, e->ip, 4) != 0) { free(v); return -E_ADDRNOTAVAIL; }
            memset(ci.cfg.ip, 0, 4);
        }
    } else {
        unsigned int oif = 0;

        if (rlen < 16u + 12u || rich[16] != 2) { free(v); return -EINVAL; }
        if (rich[17] != 0) { free(v); return -E_OPNOTSUPP; }     /* only the default route */
        a = nl_attr_di(rich, rlen, 12, 4 /* RTA_OIF */, &al);
        if (a && al == 4) memcpy(&oif, a, 4);
        for (i = 0; i < n; i++) {
            if (v[i].indice == 1) continue;
            if (oif ? v[i].indice == oif : (tipo == N_RTM_DELROUTE ? v[i].predefinita : 0)) e = &v[i];
        }
        a = nl_attr_di(rich, rlen, 12, 5 /* RTA_GATEWAY */, &al);
        if (!e && a && al == 4)                  /* the card whose network holds it */
            for (i = 0; i < n; i++) {
                int j, ok = v[i].indice != 1 && v[i].ha_ip;

                for (j = 0; j < 4 && ok; j++)
                    if ((a[j] & v[i].maschera[j]) != (v[i].ip[j] & v[i].maschera[j])) ok = 0;
                if (ok) { e = &v[i]; break; }
            }
        if (!e) { free(v); return tipo == N_RTM_NEWROUTE ? -E_NETUNREACH : -ESRCH; }
        memset(&ci, 0, sizeof(ci));
        strncpy(ci.nome, e->servizio, 15);
        memcpy(ci.cfg.ip, e->ip, 4); memcpy(ci.cfg.maschera, e->maschera, 4);
        if (tipo == N_RTM_NEWROUTE) {
            if (!a || al != 4) { free(v); return -EINVAL; }
            memcpy(ci.cfg.gateway, a, 4);
        }
    }
    free(v);
    r = ip_esito(P_IP_MSG_CONFIG_IF, &ci, sizeof(ci));
    return r == -EINVAL ? -E_OPNOTSUPP : r;      /* a stack before 0.031 */
}

/* a dump of addresses or routes for family f: ours unless it is a family
 * Linux has its own handler for (IPv6, MPLS, the multicast tables) - any
 * other, AF_PACKET as Firefox asks, falls back to all of them as on Linux */
static int nl_famiglia_nostra(unsigned char f)
{
    return f != 10 && f != 28 && f != 128 && f != 129;
}

/* one request: its answers go into the queue */
static void nl_richiesta(Netlink *nl, const unsigned char *rich, unsigned int rlen)
{
    unsigned short tipo, flag;
    unsigned int   seq, i;
    Intf          *v = NULL;
    int            n, k, err = 0;
    NlPacco       *c = NULL;
    NlMsg          m;
    unsigned char  fam = rlen > 16 ? rich[16] : 0;
    int            dump;

    memcpy(&tipo, rich + 4, 2); memcpy(&flag, rich + 6, 2); memcpy(&seq, rich + 8, 4);
    if (!(flag & N_NLM_F_REQUEST) || tipo < 16) return;     /* NOOP, ERROR, DONE... */
    dump = (flag & N_NLM_F_DUMP) == N_NLM_F_DUMP;
    switch (tipo) {
    case N_RTM_GETLINK:
        n = intf_elenco(&v, NULL);
        if (dump) {
            for (k = 0; k < n; k++) {
                nl_link(&m, &v[k], N_RTM_NEWLINK, N_NLM_F_MULTI, seq, nl->porta, 0);
                nl_metti(nl, &c, &m, 0);
            }
            nl_fatto(nl, &c, seq);
        } else {
            int            indice = 0;
            unsigned int   al;
            const unsigned char *nome = nl_attr_di(rich, rlen, 16, 3 /* IFLA_IFNAME */, &al);

            if (rlen >= 16u + 16u) memcpy(&indice, rich + 16 + 4, 4);
            err = -ENODEV;
            for (k = 0; k < n; k++)
                if ((indice > 0 && v[k].indice == (unsigned int)indice) ||
                    (indice <= 0 && nome && strncmp((const char *)nome, v[k].nome, al) == 0)) {
                    nl_link(&m, &v[k], N_RTM_NEWLINK, 0, seq, nl->porta, 0);
                    nl_metti(nl, &c, &m, 0); nl_accoda(nl, &c);
                    err = 0;
                    break;
                }
            if (indice <= 0 && !nome) err = -EINVAL;
        }
        break;
    case N_RTM_GETADDR:
        if (!dump) { err = -E_OPNOTSUPP; break; }           /* as Linux for IPv4 */
        if (nl_famiglia_nostra(fam)) {
            n = intf_elenco(&v, NULL);
            for (k = 0; k < n; k++) {
                if (!v[k].ha_ip) continue;
                nl_ind(&m, &v[k], N_RTM_NEWADDR, N_NLM_F_MULTI, seq, nl->porta);
                nl_metti(nl, &c, &m, 0);
            }
        }
        nl_fatto(nl, &c, seq);
        break;
    case N_RTM_GETROUTE: {
        NlRotta *r;
        int      nr;

        n = intf_elenco(&v, NULL);
        r = (NlRotta *)malloc((size_t)(3 * n + 4) * sizeof(NlRotta));
        if (!r) { err = -ENOMEM; break; }
        nr = nl_rotte(v, n, r);
        if (dump) {
            if (nl_famiglia_nostra(fam))
                for (k = 0; k < nr; k++) {
                    nl_rotta(&m, &r[k], N_RTM_NEWROUTE, N_NLM_F_MULTI, seq, nl->porta, 0);
                    nl_metti(nl, &c, &m, 0);
                }
            nl_fatto(nl, &c, seq);
        } else {
            unsigned char  dst[4] = { 0, 0, 0, 0 };
            unsigned int   al, rflag = 0;
            const unsigned char *a = nl_attr_di(rich, rlen, 12, 1 /* RTA_DST */, &al);
            int            q;

            if (fam != 2) { free(r); err = fam == 10 ? -E_NETUNREACH : -E_AFNOSUPPORT; break; }
            if (a && al == 4) memcpy(dst, a, 4);
            if (rlen >= 16u + 12u) memcpy(&rflag, rich + 16 + 8, 4);
            q = nl_cerca_rotta(r, nr, dst);
            if (q < 0) { free(r); err = -E_NETUNREACH; break; }
            if (!(rflag & N_RTM_F_FIB_MATCH)) {
                /* the route to that one address, as Linux clones it */
                NlRotta x = r[q];

                memcpy(x.dst, dst, 4); x.dst_len = 32;
                if (x.tabella == N_RT_LOCALE) x.oif = 1;    /* an own address: dev lo */
                else x.tabella = N_RT_MAIN;
                if (x.tipo == 1) x.scope = 0;
                if (!x.ha_src)                               /* the default: its card's address */
                    for (k = 0; k < n; k++)
                        if (v[k].indice == x.oif) { memcpy(x.src, v[k].ip, 4); x.ha_src = 1; }
                nl_rotta(&m, &x, N_RTM_NEWROUTE, 0, seq, nl->porta, N_RTM_F_CLONED);
            } else nl_rotta(&m, &r[q], N_RTM_NEWROUTE, 0, seq, nl->porta, 0);
            nl_metti(nl, &c, &m, 0); nl_accoda(nl, &c);
        }
        free(r);
        break;
    }
    case N_RTM_GETNEIGH: {
        int indice = 0;
        unsigned int al = 0;
        const unsigned char *a = dump ? NULL : nl_attr_di(rich, rlen, 12, 1 /* NDA_DST */, &al);

        if (rlen >= 16u + 8u) memcpy(&indice, rich + 16 + 4, 4);
        if (!dump && (!a || al != 4)) { err = -EINVAL; break; }
        if (!dump || fam == 0 || fam == 2) {
            n = intf_elenco(&v, NULL);
            err = dump ? 0 : -ENOENT;
            for (k = 0; k < n; k++) {
                PArpTabella  t;
                char         nome[16];
                unsigned int tt = 0;

                if (v[k].indice == 1 || !(v[k].flag & 0x1)) continue;
                if (indice > 0 && v[k].indice != (unsigned int)indice) continue;
                memset(nome, 0, sizeof(nome));
                strncpy(nome, v[k].servizio, 15);
                if (ip_chiedi(P_IP_MSG_ARP, nome, sizeof(nome), P_IP_MSG_ARP_R, &t, sizeof(t), &tt) < 4 ||
                    tt != P_IP_MSG_ARP_R) continue;
                for (i = 0; i < t.n && i < P_ARP_VOCI; i++) {
                    struct {
                        unsigned char fam, p1; unsigned short p2; int indice;
                        unsigned short stato; unsigned char flag, tipo;
                    } d;

                    if (a && memcmp(a, t.voce[i].ip, 4) != 0) continue;
                    nm_inizia(&m, N_RTM_NEWNEIGH, dump ? N_NLM_F_MULTI : 0, seq, nl->porta);
                    memset(&d, 0, sizeof(d));
                    d.fam = 2; d.indice = (int)v[k].indice; d.stato = 0x02;  /* NUD_REACHABLE */
                    d.tipo = 1;
                    nm_dati(&m, &d, sizeof(d));
                    nm_attr(&m, 1 /* NDA_DST */, t.voce[i].ip, 4);
                    nm_attr(&m, 2 /* NDA_LLADDR */, t.voce[i].mac, 6);
                    nm_fine(&m);
                    nl_metti(nl, &c, &m, 0);
                    if (!dump) { nl_accoda(nl, &c); err = 0; break; }
                }
                if (!dump && err == 0) break;
            }
        }
        if (dump) nl_fatto(nl, &c, seq);
        break;
    }
    case N_RTM_NEWADDR: case N_RTM_DELADDR: case N_RTM_NEWROUTE: case N_RTM_DELROUTE:
        err = nl_cambia(tipo, rich, rlen);
        break;
    default:
        err = -E_OPNOTSUPP;
    }
    free(v);
    nl_accoda(nl, &c);
    if (err != 0 || ((flag & N_NLM_F_ACK) && !dump)) nl_errore(nl, rich, rlen, err);
}

/* the socket's port: the process id for the first of each process (a child
 * of fork too: Firefox tells its answers by nlmsg_pid == getpid()), then
 * numbers no process has */
static void nl_porta(Netlink *nl)
{
    static int          pid_dato = 0;
    static unsigned int prossima = 0xFFFFF000u;
    int                 io = getpid();

    if (nl->porta) return;
    if (pid_dato != io) { pid_dato = io; nl->porta = (unsigned int)io; return; }
    nl->porta = prossima--;
}


static Netlink *nl_di(Presa *p) { return p && p->tipo == P_TIPO_NL ? (Netlink *)p->nl : NULL; }

/* poll can wait for it in the stack */
static int nl_aspettabile(const Presa *p)
{
    const Netlink *nl = p->tipo == P_TIPO_NL ? (const Netlink *)p->nl : NULL;

    return nl && nl->gruppi && nl->gen != 0;
}

static int  nl_lega(Presa *p, const struct sockaddr *a, unsigned int len);
static ssize_t nl_manda(Presa *p, const void *buf, size_t n, const struct sockaddr *a, unsigned int len);
static long nl_prendi(Presa *p, void *buf, size_t n, int flag, struct sockaddr *a,
                      unsigned int *alen, int *tronco);
static void nl_chiudi(Presa *p);

/* ! BY POINTERS, SET BY THE FIRST socket(AF_NETLINK): read, poll, close and
 * the others reach netlink only through these, so a program that never
 * opens one does not carry it (17 KB in every static program, the floppy
 * did not hold them). As g_shm_* and g_prese_padre. */
typedef struct {
    int     (*lega)(Presa *, const struct sockaddr *, unsigned int);
    ssize_t (*manda)(Presa *, const void *, size_t, const struct sockaddr *, unsigned int);
    long    (*prendi)(Presa *, void *, size_t, int, struct sockaddr *, unsigned int *, int *);
    void    (*chiudi)(Presa *);
    void    (*aggiorna)(Netlink *);
    void    (*base)(Netlink *);
} NlOps;
static const NlOps *g_nl;

static int nl_crea(int tipo, int protocollo)
{
    static const NlOps ops = { nl_lega, nl_manda, nl_prendi, nl_chiudi, nl_aggiorna, nl_base };
    Netlink *nl;
    Presa   *p;
    int      base = tipo & ~(S_SOCK_NONBLOCK | 02000000), fd;

    if (base != S_SOCK_RAW && base != S_SOCK_DGRAM) return presa_errore(E_PROTONOSUPP);
    if (protocollo != 0 /* NETLINK_ROUTE */) return presa_errore(E_PROTONOSUPP);
    if ((fd = presa_permessa(S_AF_NETLINK, tipo, protocollo)) < 0) return presa_errore(fd);
    nl = (Netlink *)calloc(1, sizeof(Netlink));
    if (!nl) return presa_errore(ENOMEM);
    g_nl = &ops;
    fd = presa_nuova(P_TIPO_NL);
    if (fd < 0) { free(nl); return presa_errore(fd); }
    p = presa_di(fd);
    nl->tipo    = base;
    p->nl       = nl;
    p->id       = P_ASPETTA_RETE;           /* what poll asks the stack for */
    p->nonblocc = (tipo & S_SOCK_NONBLOCK) != 0;
    p->cloexec  = (tipo & 02000000) != 0;
    return fd;
}

struct sockaddr_nl_ { unsigned short fam, pad; unsigned int pid, gruppi; };

static int nl_lega(Presa *p, const struct sockaddr *a, unsigned int len)
{
    Netlink             *nl = nl_di(p);
    struct sockaddr_nl_  s;

    if (!a || len < sizeof(s)) return presa_errore(EINVAL);
    memcpy(&s, a, sizeof(s));
    if (s.fam != S_AF_NETLINK) return presa_errore(EINVAL);
    mutex_prendi(&nl->m);
    if (s.pid && nl->porta && s.pid != nl->porta) { mutex_lascia(&nl->m); return presa_errore(EINVAL); }
    if (s.pid) nl->porta = s.pid; else nl_porta(nl);
    if (s.gruppi && !nl->gruppi) { nl->gruppi = s.gruppi; nl_base(nl); }
    nl->gruppi = s.gruppi;
    mutex_lascia(&nl->m);
    return 0;
}

static void nl_nome(struct sockaddr *a, unsigned int *len, unsigned int pid, unsigned int gruppi)
{
    struct sockaddr_nl_ s;

    s.fam = S_AF_NETLINK; s.pad = 0; s.pid = pid; s.gruppi = gruppi;
    if (a && len) memcpy(a, &s, *len < sizeof(s) ? *len : sizeof(s));
    if (len) *len = sizeof(s);
}

static ssize_t nl_manda(Presa *p, const void *buf, size_t n, const struct sockaddr *a, unsigned int len)
{
    Netlink             *nl = nl_di(p);
    const unsigned char *b = (const unsigned char *)buf;
    size_t               o = 0;

    if (a) {
        struct sockaddr_nl_ s;

        if (len < sizeof(s)) return presa_errore(EINVAL);
        memcpy(&s, a, sizeof(s));
        if (s.fam != S_AF_NETLINK) return presa_errore(EINVAL);
        if (s.gruppi) return getuid() == 0 ? (ssize_t)n : presa_errore(EPERM);  /* nobody listens */
        if (s.pid != 0) return presa_errore(E_CONNREFUSED);   /* no other socket is ours */
    } else if (nl->dest != 0) return presa_errore(E_CONNREFUSED);
    mutex_prendi(&nl->m);
    nl_porta(nl);
    while (o + 16u <= n) {
        unsigned int l;

        memcpy(&l, b + o, 4);
        if (l < 16u || o + l > n) break;
        nl_richiesta(nl, b + o, l);
        o += NL_ALLINEA(l);
    }
    mutex_lascia(&nl->m);
    return (ssize_t)n;
}

/* the next datagram into buf (n bytes); *tronco = 1 when it was longer.
 * Returns its whole length, or -errno. */
static long nl_prendi(Presa *p, void *buf, size_t n, int flag, struct sockaddr *a,
                      unsigned int *alen, int *tronco)
{
    Netlink     *nl = nl_di(p);
    unsigned int inizio = uptime_ms();
    int          nb = p->nonblocc || (flag & S_MSG_DONTWAIT);

    *tronco = 0;
    for (;;) {
        unsigned int voluto, ev = 0, ms;
        Presa       *uno = p;
        int          r;

        mutex_prendi(&nl->m);
        if (!nl->testa && nl->gruppi && nl->gen) nl_aggiorna(nl);
        if (nl->testa) {
            NlPacco     *c = nl->testa;
            unsigned int l = c->len;

            memcpy(buf, c->d, l < n ? l : n);
            if (l > n) *tronco = 1;
            nl_nome(a, alen, 0, c->gruppo);
            if (!(flag & S_MSG_PEEK)) {
                nl->testa = c->dopo;
                if (!nl->testa) nl->coda = NULL;
                free(c);
            }
            mutex_lascia(&nl->m);
            return (long)l;
        }
        voluto = nl->gen;
        mutex_lascia(&nl->m);
        if (nb) return -EAGAIN;
        if (p->rcv_ms) {
            unsigned int passati = uptime_ms() - inizio;

            if (passati >= p->rcv_ms) return -EAGAIN;
            ms = p->rcv_ms - passati;
        } else ms = 0;
        /* nothing queued: wait until the stack's cards change */
        r = g_aspetta_no ? -EINVAL : tcp_aspetta(&uno, &voluto, &ev, 1, ms, SYS_IPC_RECV_SEG_R);
        if (r == -EINTR) return -EINTR;
        if (r < 0) dormi_ms(ms && ms < 100 ? ms : 100);   /* an old stack: nothing will come */
    }
}

static void nl_chiudi(Presa *p)
{
    Netlink *nl = nl_di(p);

    if (!nl) return;
    while (nl->testa) { NlPacco *c = nl->testa; nl->testa = c->dopo; free(c); }
    free(nl->visto);
    free(nl);
    p->nl = NULL;
}

int socket(int dominio, int tipo, int protocollo)
{
    int base = tipo & ~(S_SOCK_NONBLOCK | 02000000);
    int fd;

    if (dominio == S_AF_NETLINK) return nl_crea(tipo, protocollo);
    (void)protocollo;
    if (dominio == 1 /* AF_UNIX */) {
        long r;

        if (base != S_SOCK_STREAM) return presa_errore(E_PROTONOSUPP);
        r = unix_k(0 /* UNIXP_CREA */, (int)(tipo & (S_SOCK_NONBLOCK | 02000000)), 0, 0);
        if (r == -ENOSYS) return presa_errore(E_AFNOSUPPORT);   /* a kernel before 0.382 */
        return r < 0 ? presa_errore((int)r) : (int)r;
    }
    if (dominio != S_AF_INET) return presa_errore(E_AFNOSUPPORT);
    if (base != S_SOCK_STREAM && base != S_SOCK_DGRAM) return presa_errore(E_PROTONOSUPP);
    if ((fd = presa_permessa(dominio, tipo, protocollo)) < 0) return presa_errore(fd);
    fd = presa_nuova(base);
    if (fd < 0) return presa_errore(fd);
    presa_di(fd)->nonblocc = (tipo & S_SOCK_NONBLOCK) != 0;
    presa_di(fd)->cloexec  = (tipo & 02000000) != 0;
    return fd;
}

/* ! A UNIX PAIR IS THE KERNEL'S (0.358, voce 115): two FD_UNIX ends, so they
 * are inherited by fork and spawn, dup'ed, polled and closed like a pipe, and
 * read/write work on them with nothing from the libc. Firefox with more
 * processes talks parent to child over these. Only SOCK_STREAM so far. */
int socketpair(int dominio, int tipo, int protocollo, int sv[2])
{
    int base = tipo & ~(S_SOCK_NONBLOCK | 02000000);

    if (!sv) return presa_errore(EFAULT);
    if (dominio != 1 /* AF_UNIX */) return presa_errore(E_AFNOSUPPORT);
    if (base != S_SOCK_STREAM || protocollo != 0) return presa_errore(E_PROTONOSUPP);
    return (int)err_posix(_syscall2(SYS_SOCKETPAIR, (uintptr_t)sv,
                                    (uint32_t)(tipo & (S_SOCK_NONBLOCK | 02000000))));
}

/* send and receive on an end of a unix pair (SYS_UNIX_MANDA / RICEVI). The
 * kernel answers -ENOTSOCK when fd is not one: then it is not ours either. */
typedef struct {
    unsigned long long buf;
    unsigned int       lung, flags;
    unsigned long long fds;
    unsigned int       nfds, presi;
} UnixMsg;

static long unix_io(int numero, int fd, void *buf, size_t n, int flag,
                    int *fds, unsigned int nfds, unsigned int *presi)
{
    UnixMsg m;
    long    r;

    if (flag & S_MSG_PEEK) return -E_OPNOTSUPP;    /* nobody asks it yet */
    m.buf   = (unsigned long long)(uintptr_t)buf;
    m.lung  = n > 0x7FFFFFFFu ? 0x7FFFFFFFu : (unsigned int)n;
    m.flags = ((flag & 0x40 /* MSG_DONTWAIT */) ? 1u : 0u) |
              ((flag & 0x40000000 /* MSG_CMSG_CLOEXEC */) ? 2u : 0u);
    m.fds   = (unsigned long long)(uintptr_t)fds;
    m.nfds  = nfds;
    m.presi = 0;
    r = punto_eintr(_syscall2(pn((uint32_t)numero), (uint32_t)fd, (uintptr_t)&m));
    /* presi: how many arrived; bit 31 = more came than fds had room for,
     * the kernel closed the rest (UNIX_TRONCATI, MSG_CTRUNC) */
    if (presi) *presi = m.presi | ((m.flags & 0x100u) ? 0x80000000u : 0u) |
                        ((m.flags & 0x200u) ? 0x40000000u : 0u);  /* UNIX_PRESE */
    return r;
}

static int indirizzo_in(const struct sockaddr *a, unsigned int len,
                        unsigned char ip[4], unsigned int *porta)
{
    struct sockaddr_in s;

    if (a == NULL || len < sizeof(s)) return -EINVAL;
    memcpy(&s, a, sizeof(s));
    if (s.sin_family != S_AF_INET) return -E_AFNOSUPPORT;
    memcpy(ip, &s.sin_addr.s_addr, 4);
    *porta = ntohs(s.sin_port);
    return 0;
}

static void scrivi_in(struct sockaddr *a, unsigned int *len,
                      const unsigned char ip[4], unsigned int porta)
{
    struct sockaddr_in s;
    unsigned int       q;

    if (a == NULL || len == NULL) return;
    memset(&s, 0, sizeof(s));
    s.sin_family = S_AF_INET;
    s.sin_port   = htons((unsigned short)porta);
    memcpy(&s.sin_addr.s_addr, ip, 4);
    q = *len < sizeof(s) ? *len : sizeof(s);
    memcpy(a, &s, q);
    *len = sizeof(s);
}

static int udp_apri(Presa *p)
{
    PUdpApri a;
    int      r;

    if (p->udp_aperta) return 0;
    a.porta = p->porta_loc;
    r = ip_esito(P_IP_MSG_UDP_APRI, &a, sizeof(a));
    if (r < 0) return r;
    p->porta_loc  = (unsigned int)r;
    p->udp_aperta = 1;
    return 0;
}

int bind(int fd, const struct sockaddr *a, unsigned int len)
{
    Presa        *p = presa_di(fd);
    unsigned char ip[4];
    unsigned int  porta;
    int           r;

    if (!p) {
        const char  *nome;
        unsigned int l;

        if ((r = unix_nome(a, len, &nome, &l)) < 0) {
            /* not an AF_UNIX address: a unix socket says EINVAL, anything else ENOTSOCK */
            if (unix_k(7 /* UNIXP_ASCOLTA_E */, fd, 0, 0) >= 0) return presa_errore(r);
            return presa_errore(presa_non(fd));
        }
        return unix_esito(unix_k(1 /* UNIXP_LEGA */, fd, (uintptr_t)nome, l), fd);
    }
    if (p->tipo == P_TIPO_NL) return g_nl->lega(p, a, len);
    r = indirizzo_in(a, len, ip, &porta);
    if (r < 0) return presa_errore(r);
    if (p->porta_loc != 0 || p->udp_aperta) return presa_errore(EINVAL);
    /* ports below 1024 are root's (ip.drv 0.028 says it again at listen):
     * here bind fails, as on Linux, not the listen() after it */
    if (porta != 0 && porta < 1024 && getuid() != 0) return presa_errore(EACCES);
    p->porta_loc = porta;
    memcpy(p->ip_loc, ip, 4);
    if (p->tipo == S_SOCK_DGRAM) {
        r = udp_apri(p);
        if (r < 0) { p->porta_loc = 0; return presa_errore(r); }
    }
    return 0;
}

int listen(int fd, int coda)
{
    static unsigned int prossima = 0;
    Presa      *p = presa_di(fd);
    PTcpAscolta a;
    int         r, giri;

    if (!p) return unix_esito(unix_k(2 /* UNIXP_ASCOLTA */, fd, (uintptr_t)coda, 0), fd) < 0 ? -1 : 0;
    (void)coda;
    if (p->tipo != S_SOCK_STREAM) return presa_errore(E_OPNOTSUPP);
    if (p->ascolta) return 0;
    for (giri = 0; giri < 64; giri++) {
        /* Porta 0: se ne sceglie una effimera, come farebbe bind(). */
        if (p->porta_loc == 0) {
            if (prossima == 0) prossima = 40000u + (uptime_ms() % 9000u);
            a.porta = prossima++;
        } else a.porta = p->porta_loc;
        r = ip_esito(P_IP_MSG_TCP_ASCOLTA, &a, sizeof(a));
        if (r > 0) {
            p->id = (unsigned int)r; p->ascolta = 1; p->porta_loc = a.porta;
            return 0;
        }
        if (r != -E_ADDRINUSE || p->porta_loc != 0) return presa_errore(r);
    }
    return presa_errore(E_ADDRINUSE);
}

/* --- connettersi -------------------------------------------------------------- */
static int connect_corpo(int fd, const struct sockaddr *a, unsigned int len)
{
    Presa        *p = presa_di(fd);
    unsigned char ip[4];
    unsigned int  porta;
    PTcpApri      ap;
    int           r, giri;

    if (!p) return presa_errore(presa_non(fd));
    if (p->tipo == P_TIPO_NL) {             /* netlink: the default peer */
        struct sockaddr_nl_ s;
        Netlink            *nl = nl_di(p);

        if (!a || len < sizeof(s)) return presa_errore(EINVAL);
        memcpy(&s, a, sizeof(s));
        if (s.fam != S_AF_NETLINK) return presa_errore(EINVAL);
        mutex_prendi(&nl->m);
        nl->dest = s.pid;
        nl_porta(nl);
        mutex_lascia(&nl->m);
        return 0;
    }
    r = indirizzo_in(a, len, ip, &porta);
    if (r < 0) return presa_errore(r);

    if (p->tipo == S_SOCK_DGRAM) {           /* UDP: si ricorda e basta */
        memcpy(p->ip_rem, ip, 4);
        p->porta_rem = porta;
        p->connesso  = 1;
        return 0;
    }
    if (p->connesso || p->ascolta) return presa_errore(E_ISCONN);
    /* 0.0.0.0 is this machine, as on Linux (ip.drv answers on 127.0.0.1) */
    if ((ip[0] | ip[1] | ip[2] | ip[3]) == 0) { ip[0] = 127; ip[3] = 1; }

    memcpy(ap.ip, ip, 4);
    ap.porta      = porta;
    ap.timeout_ms = 20000;
    /* ! -EAGAIN E' L'ARP: lo stack non conosce ancora l'indirizzo Ethernet del
     * prossimo salto, ha mandato la domanda e chiede di riprovare. */
    for (giri = 0; giri < 30; giri++) {
        int rotto = 0;

        /* a signal or pthread_cancel cuts it (0.349, ip.drv 0.027): never
         * restarted, as on Linux; the stack drops the half-open connection */
        r = ip_esito_seg(P_IP_MSG_TCP_APRI, &ap, sizeof(ap), SYS_IPC_RECV_SEG, &rotto);
        if (rotto && r <= 0) return presa_errore(EINTR);
        if (r != -EAGAIN) break;
        dormi_ms(100);
    }
    if (r <= 0) {
        if (r == 0 || r == -ETIMEDOUT) return presa_errore(r ? r : ETIMEDOUT);
        return presa_errore(r);
    }
    p->id        = (unsigned int)r;
    p->connesso  = 1;
    memcpy(p->ip_rem, ip, 4);
    p->porta_rem = porta;
    {
        PTcpInfo info;

        if (tcp_info(p, &info) == 0) p->porta_loc = info.porta_loc;
    }
    return 0;
}

int connect(int fd, const struct sockaddr *a, unsigned int len)
{
    void *pf;

    if (!presa_di(fd)) {                /* a unix socket: at once, never a wait */
        const char  *nome;
        unsigned int l;
        int          r = unix_nome(a, len, &nome, &l);

        if (r < 0) {
            if (unix_k(7 /* UNIXP_ASCOLTA_E */, fd, 0, 0) >= 0) return presa_errore(r);
            return presa_errore(presa_non(fd));
        }
        return unix_esito(unix_k(4 /* UNIXP_CONNETTI */, fd, (uintptr_t)nome, l), fd) < 0 ? -1 : 0;
    }
    pf = punto_entra();                 /* a cancellation point (0.349) */

    return (int)punto_fine(pf, (long)connect_corpo(fd, a, len));
}

static int accept4_corpo(int fd, struct sockaddr *a, unsigned int *len, int flag)
{
    Presa       *p = presa_di(fd), *n;
    PTcpAccetta  ac;
    PTcpInfo     info;
    int          r, nuovo;
    unsigned int inizio = uptime_ms();

    if (!p) return presa_errore(EBADF);
    if (!p->ascolta) return presa_errore(EINVAL);
    ac.id = p->id;
    for (;;) {
        int rotto = 0;

        ac.timeout_ms = p->nonblocc ? 0 : 1000;
        /* a signal or pthread_cancel cuts the wait (0.349, ip.drv 0.027);
         * SA_RESTART starts it again, as on Linux */
        r = p->nonblocc ? ip_esito(P_IP_MSG_TCP_ACCETTA, &ac, sizeof(ac))
                        : ip_esito_seg(P_IP_MSG_TCP_ACCETTA, &ac, sizeof(ac),
                                       SYS_IPC_RECV_SEG_R, &rotto);
        if (r > 0) break;
        if (rotto) return presa_errore(EINTR);
        if (r != -EAGAIN && r != -ETIMEDOUT) return presa_errore(r);
        if (p->nonblocc) return presa_errore(EAGAIN);
        if (p->rcv_ms && uptime_ms() - inizio >= p->rcv_ms) return presa_errore(EAGAIN);
    }
    nuovo = presa_nuova(S_SOCK_STREAM);
    if (nuovo < 0) {
        PTcpRif rif;

        rif.id = (unsigned int)r;
        ip_esito(P_IP_MSG_TCP_CHIUDI, &rif, sizeof(rif));
        return presa_errore(nuovo);
    }
    n = presa_di(nuovo);
    n->id       = (unsigned int)r;
    n->connesso = 1;
    n->nonblocc = (flag & S_SOCK_NONBLOCK) != 0;
    n->cloexec  = (flag & 02000000) != 0;
    if (tcp_info(n, &info) == 0) {
        memcpy(n->ip_rem, info.ip, 4);
        n->porta_rem = info.porta;
        n->porta_loc = info.porta_loc ? info.porta_loc : p->porta_loc;
    }
    scrivi_in(a, len, n->ip_rem, n->porta_rem);
    return nuovo;
}

int accept4(int fd, struct sockaddr *a, unsigned int *len, int flag)
{
    void *pf;

    if (!presa_di(fd)) {
        long r;

        if (flag & ~(S_SOCK_NONBLOCK | 02000000)) return presa_errore(EINVAL);
        pf = punto_entra();             /* the wait is in the kernel, cut by signals */
        r = unix_k(3 /* UNIXP_ACCETTA */, fd, (uintptr_t)flag, 0);
        r = punto_fine(pf, r);
        if (r < 0) return unix_esito(r, fd);
        unix_scrivi(a, len, "", 0);     /* the client is unnamed */
        return (int)r;
    }
    pf = punto_entra();                 /* a cancellation point (0.349) */

    return (int)punto_fine(pf, (long)accept4_corpo(fd, a, len, flag));
}

int accept(int fd, struct sockaddr *a, unsigned int *len)
{
    return accept4(fd, a, len, 0);
}

/* --- scrivere ------------------------------------------------------------------- */
static ssize_t tcp_manda(Presa *p, const unsigned char *buf, size_t n, int flag)
{
    unsigned char msg[IPC_MSG_MAX_DATA];
    PTcpDati      d;
    size_t        fatti = 0;
    unsigned int  inizio = uptime_ms();
    int           nb = p->nonblocc || (flag & S_MSG_DONTWAIT);

    if (!p->connesso) return presa_errore(E_NOTCONN);
    if (p->chiusa_wr) return presa_errore(E_PIPE);
    while (fatti < n) {
        unsigned int q = (unsigned int)(n - fatti);
        int          r;

        if (q > P_TCP_DATI_MAX) q = P_TCP_DATI_MAX;
        /* d.len = what is left of the write, not of this message (ip.drv
         * 0.024): the stack takes the bytes the message holds, and knows that
         * more follow - it does not cut a short segment between the two */
        d.id = p->id; d.len = (unsigned int)(n - fatti > 0x7FFFFFFFu ? 0x7FFFFFFFu : n - fatti);
        memcpy(msg, &d, sizeof(d));
        memcpy(msg + sizeof(d), buf + fatti, q);
        r = ip_esito(P_IP_MSG_TCP_INVIA, msg, (unsigned int)sizeof(d) + q);
        if (r < 0) {
            if (fatti) return (ssize_t)fatti;
            return presa_errore(r == -EBADF || r == -EINVAL ? -E_PIPE : r);
        }
        if (r == 0) {
            /* Il buffer dello stack e' pieno: chi non blocca lo dice, chi
             * blocca aspetta che si svuoti — se la connessione e' ancora viva. */
            PTcpInfo info;

            if (fatti && nb) return (ssize_t)fatti;
            if (nb) return presa_errore(EAGAIN);
            if (tcp_info(p, &info) < 0 || info.stato != P_TCP_APERTA)
                return fatti ? (ssize_t)fatti : presa_errore(E_PIPE);
            if (p->snd_ms && uptime_ms() - inizio >= p->snd_ms)
                return fatti ? (ssize_t)fatti : presa_errore(EAGAIN);
            /* until there is room again (or the end), not 10 ms at a time */
            r = tcp_aspetta_una(p, P_EV_OUT, p->snd_ms ? p->snd_ms - (uptime_ms() - inizio) : 0);
            if (r == -EINTR) return fatti ? (ssize_t)fatti : presa_errore(EINTR);
            if (r < 0) dormi_ms(10);
            continue;
        }
        fatti += (size_t)r;
        if (nb && (unsigned int)r < q) break;
    }
    return (ssize_t)fatti;
}

static int udp_prenota(Presa *p);

static ssize_t udp_manda(Presa *p, const void *buf, size_t n,
                         const unsigned char ip[4], unsigned int porta)
{
    unsigned char msg[IPC_MSG_MAX_DATA];
    PUdpInvia     inv;
    int           r, giri;

    if (n > IPC_MSG_MAX_DATA - sizeof(inv)) return presa_errore(E_MSGSIZE);
    r = udp_apri(p);
    if (r < 0) return presa_errore(r);
    /* ! LA RICEZIONE SI PRENOTA PRIMA DI MANDARE: lo stack butta un datagramma
     * che arriva mentre nessuno lo aspetta, e la risposta di un DNS vicino
     * arriva prima che il chiamante sia tornato da sendto per chiamare
     * recvfrom. E' quello che fa gia' lib/dns.c; la prima versione di questa
     * sezione no, e ogni domanda al DNS di QEMU andava persa. */
    udp_prenota(p);
    memcpy(inv.ip, ip, 4);
    inv.porta = porta; inv.porta_locale = p->porta_loc;
    memcpy(msg, &inv, sizeof(inv));
    memcpy(msg + sizeof(inv), buf, n);
    for (giri = 0; giri < 20; giri++) {
        r = ip_esito(P_IP_MSG_UDP_INVIA, msg, (unsigned int)(sizeof(inv) + n));
        if (r != -EBUSY) break;         /* un'altra risoluzione ARP in corso */
        dormi_ms(50);
    }
    return r < 0 ? presa_errore(r) : (ssize_t)n;
}

static ssize_t sendto_corpo(int fd, const void *buf, size_t n, int flag,
               const struct sockaddr *a, unsigned int len)
{
    Presa        *p = presa_di(fd);
    unsigned char ip[4];
    unsigned int  porta;

    if (!p) {                           /* an end of a unix pair? (0.358) */
        long r = unix_io(SYS_UNIX_MANDA, fd, (void *)buf, n, flag, NULL, 0, NULL);

        if (r == -E_NOTSOCK || r == -ENOSYS) return presa_errore(presa_non(fd));
        return (ssize_t)err_posix(r);
    }
    if (p->tipo == S_SOCK_STREAM) return tcp_manda(p, (const unsigned char *)buf, n, flag);
    if (p->tipo == P_TIPO_NL) return g_nl->manda(p, buf, n, a, len);
    if (a) {
        int r = indirizzo_in(a, len, ip, &porta);

        if (r < 0) return presa_errore(r);
    } else if (p->connesso) {
        memcpy(ip, p->ip_rem, 4);
        porta = p->porta_rem;
    } else return presa_errore(E_DESTADDRREQ);
    return udp_manda(p, buf, n, ip, porta);
}

ssize_t sendto(int fd, const void *buf, size_t n, int flag,
               const struct sockaddr *a, unsigned int len)
{
    void *pf = punto_entra();           /* a cancellation point (0.349) */

    return (ssize_t)punto_fine(pf, (long)sendto_corpo(fd, buf, n, flag, a, len));
}

ssize_t send(int fd, const void *buf, size_t n, int flag)
{
    return sendto(fd, buf, n, flag, NULL, 0);
}

/* --- leggere ---------------------------------------------------------------------- */
static ssize_t da_avanzo(Presa *p, unsigned char *buf, size_t n, int flag)
{
    unsigned int q = p->a_fine - p->a_pos;

    if (q > n) q = (unsigned int)n;
    memcpy(buf, p->avanzo + p->a_pos, q);
    if (!(flag & S_MSG_PEEK)) p->a_pos += q;
    return (ssize_t)q;
}

/* Una consegna dallo stack, nell'avanzo. Rende 1 se ha portato dati, 0 alla
 * fine, -errno sull'errore. */
static int tcp_riempi(Presa *p)
{
    unsigned char buf[IPC_MSG_MAX_DATA];
    PTcpRif       r;
    PTcpDati      d;
    unsigned int  t = 0;
    int           n;

    if (!p->avanzo) {
        p->avanzo = (unsigned char *)malloc(P_TCP_DATI_MAX);
        if (!p->avanzo) return -ENOMEM;
    }
    r.id = p->id;
    n = ip_chiedi(P_IP_MSG_TCP_RICEVI, &r, sizeof(r), P_IP_MSG_TCP_DATI,
                  buf, sizeof(buf), &t);
    if (n < 0) return n;
    if (t == P_IP_MSG_ESITO) {
        int codice;

        memcpy(&codice, buf, sizeof(codice));
        return codice < 0 ? codice : -EIO;
    }
    if (n < (int)sizeof(d)) return -EIO;
    memcpy(&d, buf, sizeof(d));
    if (d.len == 0) { p->fine = 1; return 0; }
    if (d.len > P_TCP_DATI_MAX || d.len > (unsigned int)n - sizeof(d)) return -EIO;
    memcpy(p->avanzo, buf + sizeof(d), d.len);
    p->a_pos = 0; p->a_fine = d.len;
    return 1;
}

static ssize_t tcp_prendi(Presa *p, unsigned char *buf, size_t n, int flag)
{
    unsigned int inizio = uptime_ms();
    int          nb = p->nonblocc || (flag & S_MSG_DONTWAIT);
    size_t       fatti = 0;

    if (!p->connesso) return presa_errore(E_NOTCONN);
    if (n == 0) return 0;
    for (;;) {
        int r;

        if (p->a_pos < p->a_fine) {
            ssize_t q = da_avanzo(p, buf + fatti, n - fatti, flag);

            fatti += (size_t)q;
            if (!(flag & S_MSG_WAITALL) || fatti == n || (flag & S_MSG_PEEK))
                return (ssize_t)fatti;
            continue;
        }
        if (p->fine || p->chiusa_rd) return (ssize_t)fatti;

        /* ! CON UNA SCADENZA, O SENZA BLOCCARE, SI GUARDA PRIMA DI CHIEDERE: una
         * RICEVI resta in volo finche' arrivano dati, e non si puo' ritirare
         * (vedi in cima alla sezione). */
        if (nb || p->rcv_ms) {
            PTcpInfo info;

            r = tcp_info(p, &info);
            if (r < 0) return fatti ? (ssize_t)fatti : presa_errore(r);
            if (info.in_coda_rx == 0 && info.stato == P_TCP_APERTA) {
                unsigned int passati = uptime_ms() - inizio;

                if (fatti) return (ssize_t)fatti;
                if (nb) return presa_errore(EAGAIN);
                if (passati >= p->rcv_ms) return presa_errore(EAGAIN);
                /* until something comes, or the timeout (see tcp_aspetta) */
                r = tcp_aspetta_una(p, P_EV_IN, p->rcv_ms - passati);
                if (r == -EINTR) return fatti ? (ssize_t)fatti : presa_errore(EINTR);
                if (r < 0) dormi_ms(10);
                continue;
            }
        }
        r = tcp_riempi(p);
        if (r < 0) return fatti ? (ssize_t)fatti : presa_errore(r == -EBADF ? -E_CONNRESET : r);
    }
}

/* Prende UN datagramma dello stack arrivato a questo filo e lo mette nella
 * casella del socket della sua porta (se e' piena, o il socket non c'e' piu',
 * si butta: UDP perde comunque). Rende 1 se ne ha smistato uno, 0 se e'
 * scaduta l'attesa, -errno. `ms` come ipc_scegli: 0 senza scadenza. */
static int udp_smista(unsigned int ms)
{
    unsigned char msg[IPC_MSG_MAX_DATA];
    AttesaIp      at;
    IpcMessage    meta;
    PUdpDati      u;
    int           r, i;
    Presa        *p;

    at.pid = pid_ip(); at.tipo = P_IP_MSG_UDP_DATI;
    if (at.pid <= 0) return -E_NETDOWN;
    r = ipc_scegli(filtro_ip, &at, &meta, msg, sizeof(msg), ms);
    if (r == -ETIMEDOUT) return 0;
    if (r < 0) return r;
    if (r < (int)sizeof(u)) return 1;
    memcpy(&u, msg, sizeof(u));
    if (u.len > (unsigned int)r - sizeof(u)) u.len = (unsigned int)r - sizeof(u);
    /* every socket of the program: the libc's descriptor table (0.281) */
    for (i = 0; (p = presa_ennesima(i)) != NULL || i < presa_quante(); i++) {
        if (p == NULL) continue;
        if (!p->usata || p->tipo != S_SOCK_DGRAM || !p->udp_aperta) continue;
        if (p->porta_loc != u.porta_locale) continue;
        p->udp_prenotata = 0;               /* la sua prenotazione e' servita */
        if (p->udp_pieno) break;
        if (!p->udp_dato) p->udp_dato = (unsigned char *)malloc(IPC_MSG_MAX_DATA);
        if (!p->udp_dato) break;
        memcpy(p->udp_dato, msg + sizeof(u), u.len);
        p->udp_len = u.len;
        memcpy(p->udp_da_ip, u.ip, 4);
        p->udp_da_porta = u.porta;
        p->udp_pieno = 1;
        break;
    }
    return 1;
}

static int udp_prenota(Presa *p)
{
    PUdpApri ap;
    int      pid = pid_ip();

    if (p->udp_prenotata) return 0;
    if (pid <= 0) return -E_NETDOWN;
    ap.porta = p->porta_loc;
    if (ipc_send((unsigned int)pid, P_IP_MSG_UDP_RICEVI, &ap, sizeof(ap)) < 0)
        return -E_NETDOWN;
    p->udp_prenotata = 1;
    return 0;
}

/* UDP: la ricezione si prenota e si aspetta finche' nella casella del socket
 * non c'e' un datagramma. Con una scadenza la prenotazione resta: il datagramma
 * che arrivera' sara' del prossimo recvfrom. */
static ssize_t udp_prendi(Presa *p, void *buf, size_t n, int flag,
                          struct sockaddr *a, unsigned int *len)
{
    unsigned int inizio = uptime_ms();
    int          nb = p->nonblocc || (flag & S_MSG_DONTWAIT);

    if (!p->udp_aperta) return presa_errore(EINVAL);   /* niente bind, niente sendto */
    while (!p->udp_pieno) {
        unsigned int ms;
        int          r = udp_prenota(p);

        if (r < 0) return presa_errore(r);
        if (nb) ms = IPC_SUBITO;
        else if (p->rcv_ms) {
            unsigned int passati = uptime_ms() - inizio;

            if (passati >= p->rcv_ms) return presa_errore(EAGAIN);
            ms = p->rcv_ms - passati;
        } else ms = 0;
        r = udp_smista(ms);
        if (r < 0) return presa_errore(r);
        if (r == 0 && !p->udp_pieno) return presa_errore(EAGAIN);
    }
    if (n > p->udp_len) n = p->udp_len;
    memcpy(buf, p->udp_dato, n);
    scrivi_in(a, len, p->udp_da_ip, p->udp_da_porta);
    if (!(flag & S_MSG_PEEK)) p->udp_pieno = 0;
    return (ssize_t)n;
}

static ssize_t recvfrom_corpo(int fd, void *buf, size_t n, int flag,
                 struct sockaddr *a, unsigned int *len)
{
    Presa *p = presa_di(fd);

    if (!p) {                           /* an end of a unix pair? (0.358) */
        long r = unix_io(SYS_UNIX_RICEVI, fd, buf, n, flag, NULL, 0, NULL);

        if (r == -E_NOTSOCK || r == -ENOSYS) return presa_errore(presa_non(fd));
        if (r >= 0 && a && len) *len = 0;      /* the other end has no name */
        return (ssize_t)err_posix(r);
    }
    if (p->tipo == S_SOCK_DGRAM) return udp_prendi(p, buf, n, flag, a, len);
    if (p->tipo == P_TIPO_NL) {
        int  tronco;
        long k = g_nl->prendi(p, buf, n, flag, a, len, &tronco);

        if (k < 0) return presa_errore((int)-k);
        /* MSG_TRUNC: the datagram's whole length, as Linux */
        return (ssize_t)((flag & S_MSG_TRUNC) || (size_t)k <= n ? k : (long)n);
    }
    if (a && len) scrivi_in(a, len, p->ip_rem, p->porta_rem);
    return tcp_prendi(p, (unsigned char *)buf, n, flag);
}

ssize_t recvfrom(int fd, void *buf, size_t n, int flag,
                 struct sockaddr *a, unsigned int *len)
{
    void *pf = punto_entra();           /* a cancellation point (0.349) */

    return (ssize_t)punto_fine(pf, (long)recvfrom_corpo(fd, buf, n, flag, a, len));
}

ssize_t recv(int fd, void *buf, size_t n, int flag)
{
    return recvfrom(fd, buf, n, flag, NULL, NULL);
}

/* The descriptors of the SCM_RIGHTS in a msghdr, in order; -EINVAL if there
 * are more than `max`. */
static int cmsg_descrittori(const struct msghdr *m, int *fds, int max)
{
    struct cmsghdr *c;
    int             n = 0;

    if (!m->msg_control) return 0;
    for (c = CMSG_FIRSTHDR(m); c; c = CMSG_NXTHDR(m, c)) {
        int k, q;

        if (c->cmsg_level != S_SOL_SOCKET || c->cmsg_type != SCM_RIGHTS) continue;
        if (c->cmsg_len < CMSG_LEN(0)) return -EINVAL;
        q = (int)((c->cmsg_len - CMSG_LEN(0)) / sizeof(int));
        if (n + q > max) return -EINVAL;
        for (k = 0; k < q; k++) memcpy(&fds[n++], CMSG_DATA(c) + k * sizeof(int), sizeof(int));
    }
    return n;
}

#define UNIX_FDS_MAX 253                /* SCM_MAX_FD of Linux */

/* =============================================================================
 * A TCP OR UDP SOCKET IN A MESSAGE (kernel 0.397, ip.drv 0.032, voce 189)
 *
 * The socket is ip.drv's and its state is in this table, so a ticket travels
 * in its place: see kernel/include/biglietto.h. This is what is inside, the
 * same for 32 and 64 bit programs; after it the bytes already taken from
 * ip.drv and not read yet, or the program would lose them.
 * ============================================================================= */
#define P_EREDITA_RITIRA    0x100
#define P_BIGLIETTO         0x80000000u
typedef struct {
    unsigned int  biglietto;            /* the kernel writes its number here */
    int           tipo;
    unsigned int  id, porta_loc, porta_rem, udp_da_porta;
    unsigned char ip_loc[4], ip_rem[4], udp_da_ip[4];
    int           ascolta, connesso, nonblocc, chiusa_rd, chiusa_wr, fine;
    int           udp_aperta, udp_pieno;
    unsigned int  rcv_ms, snd_ms;
    unsigned int  n_avanzo, n_udp;      /* the bytes that follow */
} PBiglietto;

/* what ip.drv knows it by: 0 if it has nothing of it yet */
static unsigned int presa_eredita(int tipo, unsigned int id, int udp_aperta,
                                  unsigned int porta, PEredita *e)
{
    e->tipo = tipo == S_SOCK_STREAM ? P_EREDITA_TCP : P_EREDITA_UDP;
    e->id   = tipo == S_SOCK_STREAM ? id : udp_aperta ? porta : 0;
    return e->id;
}

/* The ticket of socket `fd` as it goes in sendmsg's array, or 0 with *err. */
static unsigned int presa_biglietto(int fd, int *err)
{
    Presa         *p = presa_di(fd);
    PBiglietto    *b;
    PEredita       e;
    unsigned int   na, nu;
    long           r;

    if (p == NULL) { *err = EBADF; return 0; }
    if (p->tipo != S_SOCK_STREAM && p->tipo != S_SOCK_DGRAM) { *err = E_OPNOTSUPP; return 0; }
    na = p->avanzo && p->a_fine > p->a_pos ? p->a_fine - p->a_pos : 0;
    nu = p->udp_pieno && p->udp_dato ? p->udp_len : 0;
    b = (PBiglietto *)calloc(1, sizeof(*b) + na + nu);
    if (b == NULL) { *err = ENOMEM; return 0; }
    b->tipo = p->tipo;           b->id = p->id;
    b->porta_loc = p->porta_loc; b->porta_rem = p->porta_rem;
    b->udp_da_porta = p->udp_da_porta;
    memcpy(b->ip_loc, p->ip_loc, 4);
    memcpy(b->ip_rem, p->ip_rem, 4);
    memcpy(b->udp_da_ip, p->udp_da_ip, 4);
    b->ascolta = p->ascolta;     b->connesso = p->connesso;
    b->nonblocc = p->nonblocc;   b->fine = p->fine;
    b->chiusa_rd = p->chiusa_rd; b->chiusa_wr = p->chiusa_wr;
    b->udp_aperta = p->udp_aperta; b->udp_pieno = p->udp_pieno;
    b->rcv_ms = p->rcv_ms;       b->snd_ms = p->snd_ms;
    b->n_avanzo = na;            b->n_udp = nu;
    if (na) memcpy((char *)(b + 1), p->avanzo + p->a_pos, na);
    if (nu) memcpy((char *)(b + 1) + na, p->udp_dato, nu);
    r = _syscall3(SYS_BIGLIETTO, 0 /* CREA */, (uintptr_t)b, (uint32_t)(sizeof(*b) + na + nu));
    free(b);
    if (r <= 0) { *err = r == -ENOSYS ? E_OPNOTSUPP : (int)-r; return 0; }
    if (presa_eredita(p->tipo, p->id, p->udp_aperta, p->porta_loc, &e)) {
        int k;

        e.pid = P_BIGLIETTO | (unsigned int)r;
        k = ip_esito(P_IP_MSG_EREDITA, &e, sizeof(e));
        if (k < 0) {
            _syscall2(SYS_BIGLIETTO, 3 /* VIA */, (uint32_t)r);
            *err = -k;
            return 0;
        }
    }
    return P_BIGLIETTO | (unsigned int)r;
}

/* Number `fd`, just arrived, becomes a socket if it is a ticket. 0 (also when
 * it is not one), or -errno: then the number is closed. */
static int presa_arrivata(int fd, int cloexec)
{
    PBiglietto   *b = NULL;
    Presa        *p = NULL;
    PEredita      e;
    long          n = _syscall4(SYS_BIGLIETTO, 1 /* LEGGI */, (uint32_t)fd, 0, 0);
    int           r = 0, i;

    if (n < 0) return 0;                /* a descriptor of the kernel */
    b = (PBiglietto *)malloc((size_t)n);
    if (b == NULL) r = -ENOMEM;
    else if (n < (long)sizeof(*b) ||
             _syscall4(SYS_BIGLIETTO, 1, (uint32_t)fd, (uintptr_t)b, (uint32_t)n) != n ||
             sizeof(*b) + b->n_avanzo + b->n_udp != (size_t)n || b->n_avanzo > P_TCP_DATI_MAX)
        r = -EINVAL;
    if (r == 0) {
        unsigned int c = presa_eredita(b->tipo, b->id, b->udp_aperta, b->porta_loc, &e);

        /* ! ONE Presa PER SOCKET IN A PROCESS: sent to itself, or received
         * twice, it is a dup. Two of them would own the connection once, and
         * the first close would take it away from the other. */
        for (i = 0; c && i < presa_quante(); i++) {
            Presa *q = presa_ennesima(i);

            if (q && q->tipo == b->tipo &&
                (q->tipo == S_SOCK_STREAM ? q->id == b->id
                                          : q->udp_aperta && q->porta_loc == b->porta_loc)) {
                p = q;
                __atomic_add_fetch(&p->rif, 1, __ATOMIC_ACQ_REL);
                break;
            }
        }
        if (c) {
            e.tipo |= P_EREDITA_RITIRA;
            e.pid   = P_BIGLIETTO | b->biglietto;
            r = ip_esito(P_IP_MSG_EREDITA, &e, sizeof(e));
        }
        if (r == 0 && p == NULL) {
            p = presa_alloca(b->tipo);
            if (p == NULL) r = -ENOMEM;
            else {
                p->id = b->id;               p->porta_loc = b->porta_loc;
                p->porta_rem = b->porta_rem; p->udp_da_porta = b->udp_da_porta;
                memcpy(p->ip_loc, b->ip_loc, 4);
                memcpy(p->ip_rem, b->ip_rem, 4);
                memcpy(p->udp_da_ip, b->udp_da_ip, 4);
                p->ascolta = b->ascolta;     p->connesso = b->connesso;
                p->nonblocc = b->nonblocc;   p->fine = b->fine;
                p->chiusa_rd = b->chiusa_rd; p->chiusa_wr = b->chiusa_wr;
                p->udp_aperta = b->udp_aperta;
                p->rcv_ms = b->rcv_ms;       p->snd_ms = b->snd_ms;
                p->cloexec = cloexec;
                if (b->n_avanzo) {
                    p->avanzo = (unsigned char *)malloc(P_TCP_DATI_MAX);
                    if (p->avanzo) {
                        memcpy(p->avanzo, (char *)(b + 1), b->n_avanzo);
                        p->a_fine = b->n_avanzo;
                    } else r = -ENOMEM;
                }
                if (b->udp_pieno) {
                    p->udp_dato = (unsigned char *)malloc(b->n_udp > IPC_MSG_MAX_DATA ? b->n_udp : IPC_MSG_MAX_DATA);
                    if (p->udp_dato) {
                        memcpy(p->udp_dato, (char *)(b + 1) + b->n_avanzo, b->n_udp);
                        p->udp_len   = b->n_udp;
                        p->udp_pieno = 1;
                    } else r = -ENOMEM;
                }
            }
        }
        _syscall2(SYS_BIGLIETTO, 3 /* VIA */, b->biglietto);
    }
    if (r == 0) {
        mutex_prendi(&g_fdl_m);
        r = fdl_metti(fd, FDL_PRESA, p);
        mutex_lascia(&g_fdl_m);
    }
    free(b);
    if (r == 0) return 0;
    if (p && __atomic_sub_fetch(&p->rif, 1, __ATOMIC_ACQ_REL) == 0) {
        if (p->tipo == S_SOCK_STREAM && p->id) {
            PTcpRif c;

            c.id = p->id;
            ip_esito(P_IP_MSG_TCP_CHIUDI, &c, sizeof(c));
        }
        presa_rendi(p);
    }
    _syscall1(SYS_CLOSE, (uint32_t)fd);
    return r;
}

ssize_t sendmsg(int fd, const struct msghdr *m, int flag)
{
    unsigned char *tutto;
    size_t         tot = 0, o = 0;
    ssize_t        r;
    int            i;

    if (!m) return presa_errore(EINVAL);
    if (!presa_di(fd)) {                /* an end of a unix pair (0.358) */
        int  fds[UNIX_FDS_MAX];
        int  nf = cmsg_descrittori(m, fds, UNIX_FDS_MAX);
        long k;

        if (nf < 0) return presa_errore(-nf);
        for (i = 0; i < m->msg_iovlen; i++) tot += m->msg_iov[i].iov_len;
        tutto = (unsigned char *)malloc(tot ? tot : 1);
        if (!tutto) return presa_errore(ENOMEM);
        for (i = 0; i < m->msg_iovlen; i++) {
            memcpy(tutto + o, m->msg_iov[i].iov_base, m->msg_iov[i].iov_len);
            o += m->msg_iov[i].iov_len;
        }
        for (i = 0; i < nf; i++) {      /* the sockets go as tickets */
            int err = 0;

            if (!E_PRESA(fds[i])) continue;
            fds[i] = (int)presa_biglietto(fds[i], &err);
            if (fds[i] == 0) {
                while (--i >= 0)
                    if (fds[i] < 0) _syscall2(SYS_BIGLIETTO, 3, (uint32_t)fds[i] & ~P_BIGLIETTO);
                free(tutto);
                return presa_errore(err);
            }
        }
        k = unix_io(SYS_UNIX_MANDA, fd, tutto, tot, flag, fds, (unsigned int)nf, NULL);
        free(tutto);
        for (i = 0; k < 0 && i < nf; i++)       /* not sent: nobody will take them */
            if (fds[i] < 0) _syscall2(SYS_BIGLIETTO, 3, (uint32_t)fds[i] & ~P_BIGLIETTO);
        if (k == -E_NOTSOCK || k == -ENOSYS) return presa_errore(presa_non(fd));
        return (ssize_t)err_posix(k);
    }
    for (i = 0; i < m->msg_iovlen; i++) tot += m->msg_iov[i].iov_len;
    tutto = (unsigned char *)malloc(tot ? tot : 1);
    if (!tutto) return presa_errore(ENOMEM);
    for (i = 0; i < m->msg_iovlen; i++) {
        memcpy(tutto + o, m->msg_iov[i].iov_base, m->msg_iov[i].iov_len);
        o += m->msg_iov[i].iov_len;
    }
    r = sendto(fd, tutto, tot, flag, (const struct sockaddr *)m->msg_name, m->msg_namelen);
    free(tutto);
    return r;
}

ssize_t recvmsg(int fd, struct msghdr *m, int flag)
{
    unsigned char *tutto;
    size_t         tot = 0, o = 0;
    ssize_t        r;
    int            i;

    if (!m) return presa_errore(EINVAL);
    if (!presa_di(fd)) {                /* an end of a unix pair (0.358) */
        int            fds[UNIX_FDS_MAX];
        unsigned int   presi = 0, posto = 0;
        long           k;

        if (m->msg_control && m->msg_controllen >= CMSG_LEN(sizeof(int)))
            posto = (unsigned int)((m->msg_controllen - CMSG_LEN(0)) / sizeof(int));
        if (posto > UNIX_FDS_MAX) posto = UNIX_FDS_MAX;
        for (i = 0; i < m->msg_iovlen; i++) tot += m->msg_iov[i].iov_len;
        tutto = (unsigned char *)malloc(tot ? tot : 1);
        if (!tutto) return presa_errore(ENOMEM);
        k = unix_io(SYS_UNIX_RICEVI, fd, tutto, tot, flag, fds, posto, &presi);
        if (k == -E_NOTSOCK || k == -ENOSYS) { free(tutto); return presa_errore(presa_non(fd)); }
        m->msg_flags = (presi & 0x80000000u) ? 0x8 /* MSG_CTRUNC */ : 0;
        if (presi & 0x40000000u) {      /* sockets among them */
            unsigned int j, ok = 0;

            presi &= 0x3FFFFFFFu;
            for (j = 0; j < presi; j++) {
                if (presa_arrivata(fds[j], (flag & 0x40000000 /* MSG_CMSG_CLOEXEC */) != 0) < 0) m->msg_flags |= 0x8;
                else fds[ok++] = fds[j];
            }
            presi = ok;
        }
        presi &= 0x3FFFFFFFu;
        for (i = 0; k > 0 && i < m->msg_iovlen && o < (size_t)k; i++) {
            size_t q = m->msg_iov[i].iov_len;

            if (q > (size_t)k - o) q = (size_t)k - o;
            memcpy(m->msg_iov[i].iov_base, tutto + o, q);
            o += q;
        }
        free(tutto);
        if (m->msg_name) m->msg_namelen = 0;
        if (presi) {                    /* one SCM_RIGHTS with all of them */
            struct cmsghdr *c = (struct cmsghdr *)m->msg_control;

            c->cmsg_len   = CMSG_LEN(presi * sizeof(int));
            c->cmsg_level = S_SOL_SOCKET;
            c->cmsg_type  = SCM_RIGHTS;
            memcpy(CMSG_DATA(c), fds, presi * sizeof(int));
            /* what was used, never more than was given (as Linux) */
            if (CMSG_SPACE(presi * sizeof(int)) < m->msg_controllen)
                m->msg_controllen = CMSG_SPACE(presi * sizeof(int));
        } else m->msg_controllen = 0;
        return (ssize_t)err_posix(k);
    }
    for (i = 0; i < m->msg_iovlen; i++) tot += m->msg_iov[i].iov_len;
    tutto = (unsigned char *)malloc(tot ? tot : 1);
    if (!tutto) return presa_errore(ENOMEM);
    if (presa_di(fd)->tipo == P_TIPO_NL) {  /* MSG_TRUNC in msg_flags (GLib asks it) */
        int  tronco = 0;
        long k = g_nl->prendi(presa_di(fd), tutto, tot, flag, (struct sockaddr *)m->msg_name,
                           m->msg_name ? &m->msg_namelen : NULL, &tronco);

        for (i = 0; k > 0 && i < m->msg_iovlen && o < (size_t)k && o < tot; i++) {
            size_t q = m->msg_iov[i].iov_len;

            if (q > (size_t)k - o) q = (size_t)k - o;
            memcpy(m->msg_iov[i].iov_base, tutto + o, q);
            o += q;
        }
        free(tutto);
        if (k < 0) return presa_errore((int)-k);
        m->msg_controllen = 0;
        m->msg_flags = tronco ? S_MSG_TRUNC : 0;
        return (ssize_t)((flag & S_MSG_TRUNC) || (size_t)k <= tot ? k : (long)tot);
    }
    r = recvfrom(fd, tutto, tot, flag, (struct sockaddr *)m->msg_name,
                 m->msg_name ? &m->msg_namelen : NULL);
    for (i = 0; r > 0 && i < m->msg_iovlen && o < (size_t)r; i++) {
        size_t q = m->msg_iov[i].iov_len;

        if (q > (size_t)r - o) q = (size_t)r - o;
        memcpy(m->msg_iov[i].iov_base, tutto + o, q);
        o += q;
    }
    free(tutto);
    m->msg_controllen = 0;
    m->msg_flags = 0;
    return r;
}

/* readv/writev per ogni descrittore: un pezzo alla volta, quindi non atomiche
 * — come lo e' gia' write() su una pipe piena. */
ssize_t readv(int fd, const struct iovec *v, int n)
{
    ssize_t tot = 0;
    int     i;

    for (i = 0; i < n; i++) {
        ssize_t r = read(fd, v[i].iov_base, v[i].iov_len);

        if (r < 0) return tot ? tot : r;
        tot += r;
        if ((size_t)r < v[i].iov_len) break;
    }
    return tot;
}

ssize_t writev(int fd, const struct iovec *v, int n)
{
    ssize_t tot = 0;
    int     i;

    for (i = 0; i < n; i++) {
        ssize_t r = write(fd, v[i].iov_base, v[i].iov_len);

        if (r < 0) return tot ? tot : r;
        tot += r;
        if ((size_t)r < v[i].iov_len) break;
    }
    return tot;
}

/* --- chiudere --------------------------------------------------------------------- */

/* dup (voce 35): another descriptor on the same socket. O_NONBLOCK is
 * shared, as on POSIX (it is of the open socket); FD_CLOEXEC too, here -
 * POSIX gives the new one none: kept simple, said in libc.h. */
static int presa_dup(int fd)
{
    Presa *p = presa_di(fd);
    int    n;

    if (!p) return presa_errore(EBADF);
    __atomic_add_fetch(&p->rif, 1, __ATOMIC_ACQ_REL);
    n = fdl_prendi(FDL_PRESA, p);
    if (n < 0) {
        __atomic_sub_fetch(&p->rif, 1, __ATOMIC_ACQ_REL);
        return presa_errore(-n);
    }
    return n;
}

/* dup2 of a socket onto number `nuovo`, already emptied by fdl_dup2: the
 * kernel copies the reserved number (FD_SERVIZIO), the table points it at
 * the same Presa. */
static int presa_dup2(int vecchio, int nuovo)
{
    Presa *p = presa_di(vecchio);
    long   r = 0;

    if (!p) return presa_errore(EBADF);
    __atomic_add_fetch(&p->rif, 1, __ATOMIC_ACQ_REL);
    if (!g_fdl_vecchio) r = (long)_syscall2(SYS_DUP2, (uint32_t)vecchio, (uint32_t)nuovo);
    if (r >= 0) {
        mutex_prendi(&g_fdl_m);
        r = fdl_metti(nuovo, FDL_PRESA, p);
        mutex_lascia(&g_fdl_m);
        if (r < 0 && !g_fdl_vecchio) _syscall1(SYS_CLOSE, (uint32_t)nuovo);
    }
    if (r < 0) {
        __atomic_sub_fetch(&p->rif, 1, __ATOMIC_ACQ_REL);
        return presa_errore((int)-r);
    }
    return nuovo;
}

/* dup2 when a socket or a shm zone is on either side. `nuovo` is closed
 * first through close(), which knows every kind; ! that is not atomic as
 * POSIX wants: another thread opening right then may get the number. The
 * kernel refuses close() on 0-2, its dup2 then replaces them anyway. */
static int fdl_dup2(int vecchio, int nuovo)
{
    int tipo = fdl_tipo(vecchio);

    if (nuovo < 0) return presa_errore(EBADF);
    if (vecchio == nuovo) {
        if (tipo) return nuovo;
        return (int)err_posix(_syscall2(SYS_DUP2, (uint32_t)vecchio, (uint32_t)nuovo));
    }
    /* a bad `vecchio` must leave `nuovo` alone */
    if (tipo == 0 && (long)_syscall3(SYS_FCNTL, (uint32_t)vecchio, 1 /* F_GETFD */, 0) < 0)
        return presa_errore(EBADF);
    if (fdl_tipo(nuovo)) {
        close(nuovo);
        if (fdl_tipo(nuovo)) return presa_errore(EBADF);   /* no endless loop */
    }
    if (tipo == FDL_PRESA) return presa_dup2(vecchio, nuovo);
    if (tipo == FDL_SHM)   return g_shm_dup2 ? g_shm_dup2(vecchio, nuovo) : presa_errore(EBADF);
    return dup2(vecchio, nuovo);        /* a kernel one, onto a number now free */
}

static int presa_chiudi(int fd)
{
    Presa *p = presa_di(fd);

    if (!p) return presa_errore(EBADF);
    /* another descriptor still holds it: only this number goes */
    if (__atomic_sub_fetch(&p->rif, 1, __ATOMIC_ACQ_REL) > 0) {
        fdl_lascia(fd);
        return 0;
    }
    if (p->tipo == S_SOCK_STREAM && p->id) {
        PTcpRif r;

        r.id = p->id;
        ip_esito(P_IP_MSG_TCP_CHIUDI, &r, sizeof(r));
    } else if (p->tipo == S_SOCK_DGRAM && p->udp_aperta) {
        PUdpApri a;

        a.porta = p->porta_loc;
        ip_esito(P_IP_MSG_UDP_CHIUDI, &a, sizeof(a));
        /* Un datagramma gia' consegnato per una prenotazione non servita
         * arrivera' a nessuno: udp_smista lo buttera' quando lo trova. */
    }
    if (p->tipo == P_TIPO_NL) g_nl->chiudi(p);
    fdl_lascia(fd);
    presa_rendi(p);
    return 0;
}

int shutdown(int fd, int come)
{
    Presa *p = presa_di(fd);

    if (!p) return unix_esito(unix_k(6 /* UNIXP_SPEGNI */, fd, (uintptr_t)come, 0), fd) < 0 ? -1 : 0;
    if (!p->connesso) return presa_errore(E_NOTCONN);
    if (come == 0 || come == 2) p->chiusa_rd = 1;
    if (come == 1 || come == 2) p->chiusa_wr = 1;
    /* ! SHUT_RDWR closes in the stack (what still has to arrive is thrown
     * away); SHUT_WR only sends our FIN (below): a "finished writing" must
     * not lose the answer. See libc.h. */
    /* ! SPEGNI, NOT CHIUDI (ip.drv 0.016): the connection stays in its epoll
     * set and reports the end once, as on Linux. MariaDB's pool of threads
     * shuts its connections down at shutdown and waits for that event; with
     * CHIUDI they left the set and the server never finished. An older
     * ip.drv does not know SPEGNI (-EINVAL): CHIUDI as before. */
    if (come == 2 && p->tipo == S_SOCK_STREAM && p->id) {
        PTcpRif r;

        r.id = p->id;
        if (ip_esito(P_IP_MSG_TCP_SPEGNI, &r, sizeof(r)) == -EINVAL)
            ip_esito(P_IP_MSG_TCP_CHIUDI, &r, sizeof(r));
        p->fine = 1;
    }
    /* SHUT_WR: the FIN leaves now and reading goes on (ip.drv 0.018,
     * IP_MSG_TCP_MEZZA). An older ip.drv does not know it (-EINVAL): the
     * FIN leaves at close(), as before. */
    if (come == 1 && p->tipo == S_SOCK_STREAM && p->id) {
        PTcpRif r;

        r.id = p->id;
        (void)ip_esito(P_IP_MSG_TCP_MEZZA, &r, sizeof(r));
    }
    return 0;
}

/* --- opzioni e nomi ------------------------------------------------------------------ */
int getsockopt(int fd, int livello, int nome, void *val, unsigned int *len)
{
    Presa *p = presa_di(fd);
    int    v = 0;

    if (!p) {
        /* a unix socket or end of the kernel: what it is, nothing more to say */
        long a = unix_k(7 /* UNIXP_ASCOLTA_E */, fd, 0, 0);

        if (a < 0) return unix_esito(a, fd);
        if (!val || !len) return presa_errore(EFAULT);
        if (livello != S_SOL_SOCKET) return presa_errore(E_NOPROTOOPT);
        switch (nome) {
        case 4:  v = 0;             break;  /* SO_ERROR: connect never leaves one behind */
        case 3:  v = S_SOCK_STREAM; break;  /* SO_TYPE */
        case 30: v = (int)a;        break;  /* SO_ACCEPTCONN */
        case 39: v = 1;             break;  /* SO_DOMAIN: AF_UNIX */
        case 38: v = 0;             break;  /* SO_PROTOCOL */
        case 7: case 8: v = 4096;   break;  /* SO_SNDBUF, SO_RCVBUF: the pipe's ring (PIPE_DIM) */
        default: return presa_errore(E_NOPROTOOPT);
        }
        if (*len > sizeof(v)) *len = sizeof(v);
        memcpy(val, &v, *len);
        return 0;
    }
    if (!val || !len) return presa_errore(EFAULT);
    if (p->tipo == P_TIPO_NL && livello == S_SOL_NETLINK) {
        Netlink *nl = nl_di(p);

        switch (nome) {
        case 9:  v = (int)nl->gruppi; break;           /* NETLINK_LIST_MEMBERSHIPS */
        case 10: v = nl->cap_ack;     break;           /* NETLINK_CAP_ACK */
        case 12: v = nl->stretto;     break;           /* NETLINK_GET_STRICT_CHK */
        case 3: case 4: case 5: case 8: case 11: v = 0; break;
        default: return presa_errore(E_NOPROTOOPT);
        }
        if (*len > sizeof(v)) *len = sizeof(v);
        memcpy(val, &v, *len);
        return 0;
    }
    if (p->tipo == P_TIPO_NL && livello == S_SOL_SOCKET &&
        (nome == 3 || nome == 38 || nome == 39 || nome == 7 || nome == 8)) {
        v = nome == 3 ? nl_di(p)->tipo : nome == 38 ? 0 /* NETLINK_ROUTE */ :
            nome == 39 ? S_AF_NETLINK : 212992;      /* Linux's default buffer */
        if (*len > sizeof(v)) *len = sizeof(v);
        memcpy(val, &v, *len);
        return 0;
    }
    if (livello == S_SOL_SOCKET && (nome == 20 || nome == 21)) {
        struct timeval tv;
        unsigned int   ms = nome == 20 ? p->rcv_ms : p->snd_ms;

        tv.tv_sec = ms / 1000u; tv.tv_usec = (long)(ms % 1000u) * 1000L;
        if (*len > sizeof(tv)) *len = sizeof(tv);
        memcpy(val, &tv, *len);
        return 0;
    }
    if (livello == S_SOL_SOCKET) {
        switch (nome) {
        case 3:  v = p->tipo; break;                  /* SO_TYPE */
        case 39: v = S_AF_INET; break;                /* SO_DOMAIN (libc.h names it, D20c) */
        case 38: v = p->tipo == S_SOCK_STREAM ? S_IPPROTO_TCP : S_IPPROTO_UDP; break;
        case 4:  v = 0; break;                        /* SO_ERROR: connect e' sincrono */
        case 7: case 8: v = 8192; break;              /* SO_SNDBUF, SO_RCVBUF */
        case 2: case 6: case 9: case 13: case 15: v = 0; break;
        default: return presa_errore(E_NOPROTOOPT);
        }
    } else if (livello == S_IPPROTO_TCP) {
        v = (nome == 1) ? 1 : 0;                      /* TCP_NODELAY: non si ritarda mai */
    } else if (livello == 0) {
        v = (nome == 2) ? 64 : 0;                     /* IP_TTL */
    } else return presa_errore(E_NOPROTOOPT);
    if (*len > sizeof(v)) *len = sizeof(v);
    memcpy(val, &v, *len);
    return 0;
}

int setsockopt(int fd, int livello, int nome, const void *val, unsigned int len)
{
    Presa *p = presa_di(fd);

    if (!p) return presa_errore(presa_non(fd));
    if (p->tipo == P_TIPO_NL && livello == S_SOL_NETLINK) {
        Netlink *nl = nl_di(p);
        int      v;

        if (!val || len < sizeof(int)) return presa_errore(EINVAL);
        memcpy(&v, val, sizeof(v));
        switch (nome) {
        case 1: case 2:                 /* NETLINK_ADD_MEMBERSHIP, _DROP_MEMBERSHIP */
            if (v <= 0) return presa_errore(EINVAL);
            if (v > 32) return 0;       /* groups we never send to */
            mutex_prendi(&nl->m);
            if (nome == 1) {
                if (!nl->gruppi) { nl->gruppi = 1u << (v - 1); g_nl->base(nl); }
                else nl->gruppi |= 1u << (v - 1);
            } else nl->gruppi &= ~(1u << (v - 1));
            mutex_lascia(&nl->m);
            return 0;
        case 10: nl->cap_ack = v != 0; return 0;
        case 12: nl->stretto = v != 0; return 0;
        default: return 0;              /* PKTINFO, NO_ENOBUFS, EXT_ACK...: nothing to change */
        }
    }
    if (livello == S_SOL_SOCKET && (nome == 20 || nome == 21)) {
        struct timeval tv;
        unsigned int   ms;

        if (!val || len < sizeof(tv)) return presa_errore(EINVAL);
        memcpy(&tv, val, sizeof(tv));
        ms = (unsigned int)tv.tv_sec * 1000u + (unsigned int)(tv.tv_usec / 1000L);
        if (ms == 0 && (tv.tv_sec || tv.tv_usec)) ms = 1;
        if (nome == 20) p->rcv_ms = ms; else p->snd_ms = ms;
        return 0;
    }
    /* ! LE ALTRE SI ACCETTANO E NON CAMBIANO NIENTE, e lo si dice: riuso delle
     * porte, keepalive, misure dei buffer, TCP_NODELAY (lo stack non ritarda
     * mai), TTL. Rifiutarle farebbe fallire programmi che le chiedono per
     * abitudine; getsockopt risponde con quel che succede davvero. */
    if (livello == S_SOL_SOCKET || livello == S_IPPROTO_TCP || livello == 0 ||
        livello == 41) return 0;
    return presa_errore(E_NOPROTOOPT);
}

static int ip_locale(unsigned char ip[4])
{
    unsigned char buf[IPC_MSG_MAX_DATA];
    unsigned int  t = 0;
    int           n = ip_chiedi(P_IP_MSG_STATO, NULL, 0, P_IP_MSG_STATO_R,
                                buf, sizeof(buf), &t);

    if (n < (int)sizeof(PIpConfig) || t != P_IP_MSG_STATO_R) return -1;
    memcpy(ip, ((PIpConfig *)buf)->ip, 4);
    return 0;
}

int getsockname(int fd, struct sockaddr *a, unsigned int *len)
{
    Presa        *p = presa_di(fd);
    unsigned char ip[4] = { 0, 0, 0, 0 };

    if (!p) {
        char nome[108];
        long r = unix_k(5 /* UNIXP_NOME */, fd, (uintptr_t)nome, sizeof(nome));

        if (r < 0) return unix_esito(r, fd);
        unix_scrivi(a, len, nome, (unsigned int)r);
        return 0;
    }
    if (p->tipo == P_TIPO_NL) {
        Netlink *nl = nl_di(p);

        mutex_prendi(&nl->m);
        nl_porta(nl);                   /* the autobind of Linux */
        mutex_lascia(&nl->m);
        nl_nome(a, len, nl->porta, nl->gruppi);
        return 0;
    }
    /* connected: to 127.x the stack used that same address as the source
     * (ip.drv 0.013), elsewhere the machine's; not connected: what bind
     * was given (0.0.0.0, 127.0.0.1...) */
    if (p->connesso && p->ip_rem[0] == 127) memcpy(ip, p->ip_rem, 4);
    else if (p->connesso) ip_locale(ip);
    else memcpy(ip, p->ip_loc, 4);
    scrivi_in(a, len, ip, p->porta_loc);
    return 0;
}

int getpeername(int fd, struct sockaddr *a, unsigned int *len)
{
    Presa *p = presa_di(fd);

    if (!p) {
        long r = unix_k(8 /* UNIXP_PARI */, fd, 0, 0);

        if (r < 0) return unix_esito(r, fd);
        unix_scrivi(a, len, "", 0);     /* the peer's name is not kept */
        return 0;
    }
    if (p->tipo == P_TIPO_NL) { nl_nome(a, len, nl_di(p)->dest, 0); return 0; }
    if (!p->connesso) return presa_errore(E_NOTCONN);
    scrivi_in(a, len, p->ip_rem, p->porta_rem);
    return 0;
}

/* --- i descrittori comuni ----------------------------------------------------------- */
static int presa_fcntl(int fd, int cmd, unsigned int arg)
{
    Presa *p = presa_di(fd);

    if (!p) return presa_errore(EBADF);
    switch (cmd) {
    case S_F_GETFL: return O_RDWR | (p->nonblocc ? S_O_NONBLOCK : 0);
    case S_F_SETFL: p->nonblocc = (arg & S_O_NONBLOCK) != 0; return 0;
    case S_F_GETFD: return p->cloexec;
    case S_F_SETFD: p->cloexec = (int)(arg & 1u); return 0;
    case 0:         /* F_DUPFD: the number is the kernel's, not >= arg */
    case 1030:      return presa_dup(fd);       /* F_DUPFD_CLOEXEC */
    default:        return presa_errore(E_OPNOTSUPP);
    }
}

static int presa_ioctl(int fd, unsigned int req, void *arg)
{
    Presa *p = presa_di(fd);

    if (!p) return presa_errore(EBADF);
    if (req == S_FIONBIO) {
        if (!arg) return presa_errore(EFAULT);
        p->nonblocc = *(int *)arg != 0;
        return 0;
    }
    if (req == S_FIONREAD) {
        int n = (int)(p->a_fine - p->a_pos);

        if (!arg) return presa_errore(EFAULT);
        if (p->tipo == P_TIPO_NL) {     /* the next datagram */
            Netlink *nl = nl_di(p);

            mutex_prendi(&nl->m);
            *(int *)arg = nl->testa ? (int)nl->testa->len : 0;
            mutex_lascia(&nl->m);
            return 0;
        }
        if (p->tipo == S_SOCK_STREAM && p->connesso) {
            PTcpInfo info;

            if (tcp_info(p, &info) == 0) n += (int)info.in_coda_rx;
        }
        *(int *)arg = n;
        return 0;
    }
    /* SIOCATMARK (APR, 28 October 2026): never at the urgent mark, the
     * stack has no urgent data */
    if (req == S_SIOCATMARK) {
        if (!arg) return presa_errore(EFAULT);
        *(int *)arg = 0;
        return 0;
    }
    /* the interfaces by name (0.373, Qt): see "THE INTERFACES" */
    if (req >= 0x8910 && req <= 0x8933) {
        int r;

        if (!arg) return presa_errore(EFAULT);
        r = intf_ioctl(req, arg);
        return r < 0 ? presa_errore(-r) : 0;
    }
    return presa_errore(ENOTTY);
}

/* Che cosa si puo' fare adesso con un socket, per poll(). */
static short presa_pronta(Presa *p, short voluti)
{
    short    r = 0;
    PTcpInfo info;

    if (p->tipo == P_TIPO_NL) {         /* always writable; readable with a datagram */
        Netlink *nl = nl_di(p);

        mutex_prendi(&nl->m);
        if (!nl->testa && nl->gruppi && nl->gen && g_aspetta_no) g_nl->aggiorna(nl);
        r = (short)(S_POLLOUT | (nl->testa ? S_POLLIN : 0));
        mutex_lascia(&nl->m);
        return (short)(r & voluti);
    }
    if (p->tipo == S_SOCK_DGRAM) {
        r |= S_POLLOUT;
        /* ! UN DATAGRAMMA C'E' SE E' GIA' NELLA CASELLA, o se arriva adesso: si
         * prenota (se non lo e') e si smista quel che c'e' senza aspettare. */
        if ((voluti & S_POLLIN) && p->udp_aperta && !p->udp_pieno) {
            if (udp_prenota(p) == 0)
                while (udp_smista(IPC_SUBITO) > 0 && !p->udp_pieno) { }
        }
        if (p->udp_pieno) r |= S_POLLIN;
        return (short)(r & (voluti | S_POLLERR | S_POLLHUP));
    }

    if (p->ascolta) {
        /* Un ascoltatore e' «leggibile» quando c'e' qualcuno da accettare.
         * ! FROM ip.drv 0.015 THE STACK SAYS HOW MANY wait, without taking
         * one (26 October 2026). Before, a listener was always "ready" and
         * accept(), non-blocking, said EAGAIN if it was not true: mariadbd,
         * whose listener is non-blocking, went round poll/accept/EAGAIN
         * without a pause, one IP_MSG_TCP_ACCETTA after another, and filled
         * ip.drv's mailbox while its clients waited (the MariaDB stress
         * test). With an older stack (conta_in_attesa 0) it stays as it was. */
        if (!(voluti & S_POLLIN)) return 0;
        if (tcp_info(p, &info) < 0) return S_POLLERR;
        if (!info.conta_in_attesa || info.in_coda_rx > 0) return S_POLLIN;
        return 0;
    }
    if (!p->connesso) return 0;
    if (p->a_pos < p->a_fine || p->fine) r |= S_POLLIN;
    if (tcp_info(p, &info) < 0) return S_POLLERR;
    if (info.in_coda_rx > 0) r |= S_POLLIN;
    if (info.stato == P_TCP_APERTA) r |= S_POLLOUT;
    else r |= S_POLLIN | S_POLLHUP;           /* la lettura rende la fine */
    return (short)(r & (voluti | S_POLLERR | S_POLLHUP));
}

/* ! poll CON I SOCKET DENTRO: i descrittori del kernel li guarda il kernel, i
 * socket li guarda lo stack. Se ce n'e' anche uno solo, poll diventa un giro:
 * il kernel con una scadenza corta (dieci millisecondi, un tick — dorme
 * davvero, e si sveglia prima se un suo descrittore si muove), poi lo STATO di
 * ogni socket. Costa una domanda allo stack per socket per giro, cioe' niente
 * rispetto a una pagina che arriva; e un programma senza socket non passa di
 * qui. La strada per toglierlo, il giorno che si misuri, e' che lo stack
 * sappia svegliare chi aspetta. */
static int poll_kernel_m(struct pollfd *fds, unsigned int nfds, int timeout,
                         const sigset_t *m);

/* A TCP socket the stack can wait for (IP_MSG_TCP_ASPETTA). */
static int presa_aspettabile(const Presa *p)
{
    return p->tipo == S_SOCK_STREAM && p->id != 0 && (p->connesso || p->ascolta);
}

static short da_eventi(unsigned int ev, short voluti)
{
    short r = 0;

    if (ev & P_EV_IN)  r |= S_POLLIN;
    if (ev & P_EV_OUT) r |= S_POLLOUT;
    if (ev & P_EV_ERR) r |= S_POLLERR;
    if (ev & P_EV_HUP) r |= S_POLLHUP;
    return (short)(r & (voluti | S_POLLERR | S_POLLHUP));
}

/* ! 0.016 OF ip.drv: THE TCP SOCKETS ARE ASKED IN ONE QUESTION, and when
 * there is nothing else to look at (no kernel descriptor, no UDP socket) the
 * question is also the wait: the stack answers when one is ready. With
 * kernel descriptors in the list it is still a round (the kernel 10 ms, then
 * the stack), one question per round instead of one per socket. */
static int poll_misto_giro(struct pollfd *fds, unsigned int nfds, int timeout,
                           struct pollfd *locali, unsigned int *mappa, Presa **tcp,
                           unsigned int *tmappa, unsigned int *voluti, unsigned int *ev,
                           const sigset_t *msk);

/* ! AS MANY DESCRIPTORS AS THE CALLER GIVES (0.281): up to 64 the arrays are
 * on the stack as before, beyond that they are allocated (until 0.280 more
 * than 64 gave EINVAL). One question to the stack holds P_ASPETTA_MAX
 * sockets: with more, each round asks them in pieces without waiting there,
 * and the wait is the 10 ms round. A server with thousands of sockets uses
 * epoll, which has no such limit. */
static int poll_misto(struct pollfd *fds, unsigned int nfds, int timeout, const sigset_t *msk)
{
    struct pollfd  locali_s[64];
    unsigned int   mappa_s[64], tmappa_s[64], voluti_s[64], ev_s[64];
    Presa         *tcp_s[64];
    unsigned char *m = NULL;
    int            r;

    if (nfds <= 64)
        return poll_misto_giro(fds, nfds, timeout, locali_s, mappa_s, tcp_s,
                               tmappa_s, voluti_s, ev_s, msk);
    m = (unsigned char *)malloc(nfds * (sizeof(struct pollfd) + 5u * sizeof(unsigned int) + sizeof(Presa *)));
    if (m == NULL) { errno = ENOMEM; return -1; }
    r = poll_misto_giro(fds, nfds, timeout,
                        (struct pollfd *)m,
                        (unsigned int *)(m + nfds * sizeof(struct pollfd)),
                        (Presa **)(m + nfds * (sizeof(struct pollfd) + 5u * sizeof(unsigned int))),
                        (unsigned int *)(m + nfds * (sizeof(struct pollfd) + 1u * sizeof(unsigned int))),
                        (unsigned int *)(m + nfds * (sizeof(struct pollfd) + 2u * sizeof(unsigned int))),
                        (unsigned int *)(m + nfds * (sizeof(struct pollfd) + 3u * sizeof(unsigned int))),
                        msk);
    free(m);
    return r;
}

static int poll_misto_giro(struct pollfd *fds, unsigned int nfds, int timeout,
                           struct pollfd *locali, unsigned int *mappa, Presa **tcp,
                           unsigned int *tmappa, unsigned int *voluti, unsigned int *ev,
                           const sigset_t *msk)
{
    unsigned int   nk = 0, nt = 0, nu = 0, i;
    unsigned int   inizio = uptime_ms();

    for (i = 0; i < nfds; i++) {
        Presa *p;

        if (!E_PRESA(fds[i].fd)) { locali[nk] = fds[i]; mappa[nk] = i; nk++; continue; }
        p = presa_di(fds[i].fd);
        if (p != NULL && (presa_aspettabile(p) || nl_aspettabile(p)) && !g_aspetta_no) {
            tcp[nt]    = p;
            tmappa[nt] = i;
            voluti[nt] = ((fds[i].events & S_POLLIN) ? P_EV_IN : 0u) |
                         ((fds[i].events & S_POLLOUT) ? P_EV_OUT : 0u);
            nt++;
        } else if (p == NULL || p->tipo != P_TIPO_NL) nu++;
        /* a netlink socket without groups gets datagrams only from its own
         * requests: nothing to wait for (looked at every round all the same) */
    }

    for (;;) {
        int          pronti = 0, r, attesa = 0;
        unsigned int k;

        for (i = 0; i < nfds; i++) fds[i].revents = 0;
        if (nk) {
            r = poll_kernel_m(locali, nk, 0, msk);
            if (r < 0) return -1;
            for (k = 0; k < nk; k++) fds[mappa[k]].revents = locali[k].revents;
        }
        for (i = 0; i < nfds; i++) {
            if (E_PRESA(fds[i].fd)) {
                Presa *p = presa_di(fds[i].fd);

                if (p == NULL) fds[i].revents = S_POLLNVAL;
                else if (!presa_aspettabile(p) || g_aspetta_no)
                    fds[i].revents = presa_pronta(p, fds[i].events);
                /* bytes libc already holds, or the end already seen */
                else if ((p->a_pos < p->a_fine || p->fine) && (fds[i].events & S_POLLIN))
                    fds[i].revents = S_POLLIN;
            }
            if (fds[i].revents) pronti++;
        }
        if (nt && !g_aspetta_no) {
            unsigned int ms = P_ASPETTA_SUBITO, da;

            /* only TCP sockets and nothing ready: the question is the wait
             * (when they fit in one question). ! NOT WITH A ppoll MASK: the
             * stack's wait ends on the thread's own mask, so the signal the
             * mask lets through would wait for it - 10 ms rounds instead,
             * each a SYS_PPOLL with the mask (below) */
            if (nt <= P_ASPETTA_MAX && nk == 0 && nu == 0 && pronti == 0 && timeout != 0 &&
                msk == NULL) {
                unsigned int passati = uptime_ms() - inizio;

                if (timeout < 0) ms = 0;
                else if (passati < (unsigned int)timeout) ms = (unsigned int)timeout - passati;
                attesa = ms != P_ASPETTA_SUBITO;
            }
            /* a netlink socket waits for the generation it has seen */
            for (k = 0; k < nt; k++)
                if (tcp[k]->tipo == P_TIPO_NL) voluti[k] = ((Netlink *)tcp[k]->nl)->gen;
            for (da = 0; da < nt; da += P_ASPETTA_MAX) {
                unsigned int quanti = nt - da < P_ASPETTA_MAX ? nt - da : P_ASPETTA_MAX;

                /* poll is never restarted (POSIX), SA_RESTART or not */
                r = tcp_aspetta(tcp + da, voluti + da, ev + da, quanti, ms, SYS_IPC_RECV_SEG);
                if (r == -EINTR && pronti == 0) return presa_errore(EINTR);
                if (r >= 0) {
                    for (k = da; k < da + quanti; k++) {
                        short e = da_eventi(ev[k], fds[tmappa[k]].events);

                        /* the cards changed: notices, if any came of it */
                        if (tcp[k]->tipo == P_TIPO_NL) {
                            Netlink *nl = (Netlink *)tcp[k]->nl;

                            e = 0;
                            mutex_prendi(&nl->m);
                            if (ev[k]) g_nl->aggiorna(nl);
                            if (nl->testa) e = (short)(fds[tmappa[k]].events & S_POLLIN);
                            mutex_lascia(&nl->m);
                        }

                        if (e && !fds[tmappa[k]].revents) pronti++;
                        fds[tmappa[k]].revents |= e;
                    }
                } else {
                    attesa = 0;
                    break;
                }
            }
            if (g_aspetta_no) continue;     /* an older stack: as before */
        }
        if (pronti) return pronti;
        if (timeout == 0) return 0;
        if (timeout > 0 && uptime_ms() - inizio >= (unsigned int)timeout) return 0;
        if (attesa) continue;               /* the stack waited already */
        if (nk) {
            r = poll_kernel_m(locali, nk, 10, msk);
            if (r > 0) {
                for (k = 0; k < nk; k++) fds[mappa[k]].revents = locali[k].revents;
                return r;
            }
            if (r < 0 && errno == EINTR) return -1;     /* voce 37 */
        } else if (msk) {
            /* nothing of the kernel's to wait for: the 10 ms with the mask */
            if (poll_kernel_m(NULL, 0, 10, msk) < 0 && errno == EINTR) return -1;
        } else {
            struct timespec t10 = { 0, 10000000L };

            if (nanosleep(&t10, NULL) < 0 && errno == EINTR) return presa_errore(EINTR);
        }
    }
}

/* =============================================================================
 * epoll (26 October 2026): the set lives in ip.drv (IP_MSG_INS_*), the
 * descriptor is the kernel's (0.281, fdl_prendi), and the libc's table keeps
 * the set id; until 0.280 it was 3072 + an index, 64 sets at most. Only TCP sockets go in
 * a set: a file, a pipe or the IPC mailbox give EPERM, as a regular file does
 * on Linux. That is what MariaDB's thread pool needs (sockets with EPOLLIN |
 * EPOLLET | EPOLLONESHOT) and what nginx-like servers do with their sockets.
 *
 * ! THE BYTES LIBC ALREADY HOLDS: recv takes a whole delivery of the stack
 * and keeps what it did not hand out (Presa.avanzo). The stack does not know
 * about them, so an EPOLL_CTL_ADD/MOD of a socket with some says so
 * (IP_INS_FORZA): the set reports it ready once. Without it MariaDB, which
 * re-arms after each statement, would wait forever on bytes it already has.
 * ============================================================================= */
/* the set id in ip.drv of descriptor epfd, 0 = not an epoll set */
static unsigned int ep_di(int epfd)
{
    return (unsigned int)(uintptr_t)fdl_ogg(epfd, FDL_EPOLL);
}

int epoll_create1(int flag)
{
    int r, fd;

    (void)flag;                             /* EPOLL_CLOEXEC: exec keeps nothing of ours */
    r = ip_esito(P_IP_MSG_INS_CREA, NULL, 0);
    if (r <= 0) return presa_errore(r < 0 ? (r == -EINVAL ? -ENOSYS : r) : -EIO);
    g_prese_figlio = prese_nel_figlio;      /* fork: see there */
    g_prese_padre  = prese_al_figlio;
    fd = fdl_prendi(FDL_EPOLL, (void *)(uintptr_t)(unsigned int)r);
    if (fd < 0) {
        unsigned int ins = (unsigned int)r;

        ip_esito(P_IP_MSG_INS_CHIUDI, &ins, sizeof(ins));
        return presa_errore(fd);
    }
    return fd;
}

int epoll_create(int n)
{
    if (n <= 0) return presa_errore(EINVAL);
    return epoll_create1(0);
}

int epoll_ctl(int epfd, int op, int fd, void *evento)
{
    unsigned int ins = ep_di(epfd);
    Presa       *p;
    PInsCtl      q;
    int          r;

    if (ins == 0) return presa_errore(EBADF);
    if (fd == epfd) return presa_errore(EINVAL);
    p = presa_di(fd);
    if (p == NULL) {
        /* an open number that is not a socket (a file, a pipe): EPERM, as
         * Linux says for a regular file; a closed one: EBADF */
        return presa_errore(presa_non(fd) == E_NOTSOCK ? EPERM : EBADF);
    }
    if (!presa_aspettabile(p)) return presa_errore(EPERM);
    if (op < 1 || op > 3) return presa_errore(EINVAL);
    if (op != 2 && evento == NULL) return presa_errore(EFAULT);

    memset(&q, 0, sizeof(q));
    q.ins = ins;
    q.op  = (unsigned int)op;               /* EPOLL_CTL_ADD 1, DEL 2, MOD 3 */
    q.id  = p->id;
    if (op != 2) {
        /* struct epoll_event is packed on x86_64: 4 + 8 bytes, as on i386 */
        memcpy(&q.eventi, evento, 4);
        memcpy(q.dati, (const unsigned char *)evento + 4, 8);
        if (p->a_pos < p->a_fine || p->fine) q.op |= P_INS_FORZA;
    }
    r = ip_esito(P_IP_MSG_INS_CTL, &q, sizeof(q));
    if (r < 0) return presa_errore(r);
    return 0;
}

static int epoll_wait_corpo(int epfd, void *eventi, int max, int timeout)
{
    unsigned int ins = ep_di(epfd);
    unsigned int inizio = uptime_ms();
    PInsAttendi  q;
    PInsEventi   r;
    unsigned int t = 0, i;
    int          n, rotto = 0;

    if (ins == 0) return presa_errore(EBADF);
    if (max <= 0 || eventi == NULL) return presa_errore(EINVAL);
    for (;;) {
        q.ins = ins;
        q.max = (unsigned int)max > P_INS_EVENTI_MAX ? P_INS_EVENTI_MAX : (unsigned int)max;
        if (timeout < 0) q.timeout_ms = 0;
        else if (timeout == 0) q.timeout_ms = P_ASPETTA_SUBITO;
        else {
            unsigned int passati = uptime_ms() - inizio;

            q.timeout_ms = passati < (unsigned int)timeout ? (unsigned int)timeout - passati
                                                           : P_ASPETTA_SUBITO;
        }
        /* never restarted, as on Linux (voce 37) */
        n = ip_chiedi_seg(P_IP_MSG_INS_ATTENDI, &q, sizeof(q), P_IP_MSG_INS_EVENTI,
                          &r, sizeof(r), &t, SYS_IPC_RECV_SEG, &rotto);
        if (n < 0) return presa_errore(n);
        if (t == P_IP_MSG_ESITO) {
            int codice = -EIO;

            memcpy(&codice, &r, sizeof(codice));
            /* another thread waits on this set: take turns, 10 ms */
            if (codice == -EBUSY && (timeout < 0 || uptime_ms() - inizio < (unsigned int)timeout)) {
                dormi_ms(10);
                continue;
            }
            return codice == -EBUSY ? 0 : presa_errore(codice < 0 ? codice : -EIO);
        }
        break;
    }
    if (r.n > P_INS_EVENTI_MAX) r.n = P_INS_EVENTI_MAX;
    if (rotto && r.n == 0) return presa_errore(EINTR);
    for (i = 0; i < r.n; i++) {
        unsigned char *e = (unsigned char *)eventi + i * 12u;

        memcpy(e, &r.ev[i].eventi, 4);
        memcpy(e + 4, r.ev[i].dati, 8);
    }
    return (int)r.n;
}

int epoll_wait(int epfd, void *eventi, int max, int timeout)
{
    void *pf = punto_entra();           /* a cancellation point (0.349) */

    return (int)punto_fine(pf, (long)epoll_wait_corpo(epfd, eventi, max, timeout));
}

int epoll_pwait(int epfd, void *eventi, int max, int timeout, const void *maschera)
{
    (void)maschera;
    return epoll_wait(epfd, eventi, max, timeout);
}

static int epoll_chiudi(int fd)
{
    unsigned int ins = ep_di(fd);

    if (ins == 0) return presa_errore(EBADF);
    ip_esito(P_IP_MSG_INS_CHIUDI, &ins, sizeof(ins));
    fdl_lascia(fd);
    return 0;
}

/* --- indirizzi in testo -------------------------------------------------------------- */
/* ! AF_INET6 TOO (9 December 2026): Gecko's netlink service parses
 * 2001:4860:4860::8888 at start and crashes on purpose when it cannot - only
 * AF_INET was known. POSIX wants both, whatever the stack carries. */
#define S_AF_INET6      10

static int pton4(const char *s, unsigned char *ip)
{
    int i;

    for (i = 0; i < 4; i++) {
        int v = 0, cifre = 0;

        while (*s >= '0' && *s <= '9') {
            if (cifre == 1 && v == 0) return 0;     /* no leading zeros, as glibc */
            v = v * 10 + (*s++ - '0');
            if (++cifre > 3 || v > 255) return 0;
        }
        if (cifre == 0) return 0;
        ip[i] = (unsigned char)v;
        if (i < 3 && *s++ != '.') return 0;
    }
    return *s == 0;
}

/* RFC 4291 2.2: hex groups, one "::", an IPv4 tail in the last 32 bits */
static int pton6(const char *s, unsigned char *ip)
{
    unsigned char b[16];
    int           n = 0, buco = -1;

    memset(b, 0, sizeof(b));
    if (s[0] == ':') { if (s[1] != ':') return 0; s++; }
    while (*s) {
        const char *g = s;
        unsigned    v = 0;
        int         cifre = 0;

        if (*s == ':') {                    /* the second ':' of "::" */
            if (buco >= 0) return 0;
            buco = n; s++;
            if (*s == 0) break;
            continue;
        }
        while (cifre < 5) {
            int c = *s, d;

            if (c >= '0' && c <= '9') d = c - '0';
            else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
            else break;
            v = (v << 4) | (unsigned)d; s++; cifre++;
        }
        if (*s == '.') {                    /* a.b.c.d in the last 4 bytes */
            if (n > 12 || !pton4(g, b + n)) return 0;
            n += 4;
            break;
        }
        if (cifre == 0 || cifre > 4 || n > 14) return 0;
        b[n++] = (unsigned char)(v >> 8);
        b[n++] = (unsigned char)v;
        if (*s == ':') { s++; if (*s == 0) return 0; }
        else if (*s) return 0;
    }
    if (buco >= 0) {
        int sposta = n - buco;

        if (n == 16) return 0;              /* "::" must stand for a group at least */
        memmove(b + 16 - sposta, b + buco, (size_t)sposta);
        memset(b + buco, 0, (size_t)(16 - n));
    } else if (n != 16) return 0;
    memcpy(ip, b, 16);
    return 1;
}

int inet_pton(int famiglia, const char *s, void *dst)
{
    unsigned char ip[16];

    if (famiglia == S_AF_INET) {
        if (!pton4(s, ip)) return 0;
        memcpy(dst, ip, 4);
        return 1;
    }
    if (famiglia == S_AF_INET6) {
        if (!pton6(s, ip)) return 0;
        memcpy(dst, ip, 16);
        return 1;
    }
    errno = E_AFNOSUPPORT;
    return -1;
}

const char *inet_ntop(int famiglia, const void *src, char *dst, unsigned int n)
{
    const unsigned char *b = (const unsigned char *)src;
    char                 t[48];

    if (famiglia == S_AF_INET) {
        snprintf(t, sizeof(t), "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
    } else if (famiglia == S_AF_INET6) {
        /* RFC 5952: lowercase, no leading zeros, the longest run of two or
         * more zero groups as "::" (the first if tied), ::ffff:a.b.c.d */
        unsigned g[8];
        int      i, da = -1, lung = 0, k = 0;

        for (i = 0; i < 8; i++) g[i] = ((unsigned)b[2 * i] << 8) | b[2 * i + 1];
        for (i = 0; i < 8; ) {
            int j = i;

            while (j < 8 && g[j] == 0) j++;
            if (j - i > lung && j - i >= 2) { da = i; lung = j - i; }
            i = (j == i) ? i + 1 : j;
        }
        if (da == 0 && (lung == 6 || (lung == 5 && g[5] == 0xffff))) {
            k = snprintf(t, sizeof(t), "::%s%u.%u.%u.%u", lung == 5 ? "ffff:" : "",
                         b[12], b[13], b[14], b[15]);
        } else {
            for (i = 0; i < 8; i++) {
                if (i == da) { k += snprintf(t + k, sizeof(t) - (size_t)k, "::"); i += lung - 1; continue; }
                k += snprintf(t + k, sizeof(t) - (size_t)k, "%s%x",
                              (i > 0 && i != da + lung) ? ":" : "", g[i]);
            }
        }
    } else {
        errno = E_AFNOSUPPORT;
        return NULL;
    }
    if (strlen(t) + 1 > n) { errno = 28; return NULL; }   /* ENOSPC */
    strcpy(dst, t);
    return dst;
}

int inet_aton(const char *s, struct in_addr *out)
{
    return inet_pton(S_AF_INET, s, &out->s_addr) == 1;
}

unsigned int inet_addr(const char *s)
{
    unsigned int a;

    return inet_pton(S_AF_INET, s, &a) == 1 ? a : 0xFFFFFFFFu;
}

char *inet_ntoa(struct in_addr a)
{
    static char t[16];

    inet_ntop(S_AF_INET, &a.s_addr, t, sizeof(t));
    return t;
}

/* <netinet/ether.h> (D20c: Firefox's netlink includes it): MAC addresses
 * as text, "0:1:2:a:b:c" as glibc writes them; aton takes one or two hex
 * digits per byte, ':' between */
struct ether_addr { unsigned char ether_addr_octet[6]; };

char *ether_ntoa_r(const struct ether_addr *a, char *buf)
{
    const unsigned char *o = a->ether_addr_octet;

    sprintf(buf, "%x:%x:%x:%x:%x:%x", o[0], o[1], o[2], o[3], o[4], o[5]);
    return buf;
}

char *ether_ntoa(const struct ether_addr *a)
{
    static char t[18];

    return ether_ntoa_r(a, t);
}

struct ether_addr *ether_aton_r(const char *s, struct ether_addr *a)
{
    int i;

    for (i = 0; i < 6; i++) {
        unsigned int v = 0, cifre = 0;

        while (cifre < 2) {
            char c = *s;

            if (c >= '0' && c <= '9')      v = v * 16u + (unsigned int)(c - '0');
            else if (c >= 'a' && c <= 'f') v = v * 16u + (unsigned int)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v = v * 16u + (unsigned int)(c - 'A' + 10);
            else break;
            s++; cifre++;
        }
        if (cifre == 0) return NULL;
        a->ether_addr_octet[i] = (unsigned char)v;
        if (i < 5) { if (*s != ':') return NULL; s++; }
    }
    while (*s == ' ' || *s == '\t') s++;
    return *s ? NULL : a;
}

struct ether_addr *ether_aton(const char *s)
{
    static struct ether_addr a;

    return ether_aton_r(s, &a);
}

int gethostname(char *nome, size_t n)
{
    if (!nome || n < 5) { errno = EINVAL; return -1; }
    strcpy(nome, "exos");
    return 0;
}

/* --- il risolutore ---------------------------------------------------------------------
 * Una domanda A al DNS che il DHCP ha dato allo stack (IpConfig.dns), sopra un
 * socket UDP di questa sezione. Three attempts, waiting 2, 3 and 5 seconds.
 * ! A TIMEOUT ENDED THE SEARCH (voce 132, the user 26/11/2026: in Exilla a
 * site needs several tries). The loop went on only while esito was -2, and
 * a recvfrom that timed out set -3: one lost or slow answer and the name
 * "did not exist" - the next try found it in the router's cache. Now a
 * timeout sends the question again, and only the last one says EAI_AGAIN.
 * ! THE IDENTIFIER WAS THE CLOCK, and any datagram with it was believed
 * (what debug/bug_DNS001 fixed in lib/dns.c): now 16 random bits, and the
 * answer must come from the server asked, from port 53, to our question.
 * Somebody else's datagram does not cost an attempt: it is waited out. */
/* the DNS server DHCP gave the stack; -4 (EAI_FAIL) without one */
static int dns_server(unsigned char srv[4])
{
    unsigned char buf[IPC_MSG_MAX_DATA];
    PIpConfig     cfg;
    unsigned int  t = 0;
    int           n = ip_chiedi(P_IP_MSG_STATO, NULL, 0, P_IP_MSG_STATO_R, buf, sizeof(buf), &t);

    if (n < (int)sizeof(cfg) || t != P_IP_MSG_STATO_R) return -11;    /* EAI_SYSTEM */
    memcpy(&cfg, buf, sizeof(cfg));
    if (!cfg.dns[0] && !cfg.dns[1] && !cfg.dns[2] && !cfg.dns[3]) return -4;
    memcpy(srv, cfg.dns, 4);
    return 0;
}

/* a question in DNS form: header, name in labels, type, class. Returns its
 * length, or -1 (a label empty or over 63, the name over 255). A trailing
 * dot is the root and is allowed. */
static int dns_componi(const char *nome, int classe, int tipo, int op,
                       unsigned char *q, unsigned int max)
{
    unsigned char rnd[2];
    unsigned int  o = 12, id;
    const char   *s;
    int           giro;

    if (!nome || max < 18) return -1;
    for (giro = 0; giro < 5 && getentropy(rnd, 2) != 0; giro++) dormi_ms(20);
    id = giro < 5 ? ((unsigned int)rnd[0] << 8 | rnd[1])
                  : ((uptime_ms() * 2654435761u) >> 16) ^ ((unsigned int)getpid() << 5);
    memset(q, 0, 12);
    q[0] = (unsigned char)(id >> 8); q[1] = (unsigned char)id;
    q[2] = (unsigned char)(((op & 0x0F) << 3) | 0x01);    /* opcode, recursion desired */
    q[5] = 1;                                   /* one question */
    for (s = nome; *s; ) {
        const char  *pt = strchr(s, '.');
        unsigned int l  = pt ? (unsigned int)(pt - s) : (unsigned int)strlen(s);

        if (l == 0 || l > 63 || o + l + 6 > max || o + l - 12 > 254) return -1;
        q[o++] = (unsigned char)l;
        memcpy(q + o, s, l); o += l;
        s += l;
        if (*s == '.') s++;
    }
    q[o++] = 0;
    q[o++] = (unsigned char)(tipo >> 8);   q[o++] = (unsigned char)tipo;
    q[o++] = (unsigned char)(classe >> 8); q[o++] = (unsigned char)classe;
    return (int)o;
}

/* ! A TRUNCATED ANSWER (TC) IS ASKED AGAIN OVER TCP, as every resolver does:
 * a domain with many MX or TXT records does not fit the 512 bytes of UDP.
 * Two bytes of length, the question, two bytes of length, the answer. */
static int dns_tcp(const unsigned char srv[4], const unsigned char *q, unsigned int ql,
                   unsigned char *r, unsigned int max)
{
    struct sockaddr_in a;
    struct timeval     tv = { 5, 0 };
    unsigned char      l[2];
    unsigned int       fatti, lung;
    int                fd, n;

    fd = socket(S_AF_INET, S_SOCK_STREAM, 0);
    if (fd < 0) return -1;
    setsockopt(fd, S_SOL_SOCKET, 20, &tv, sizeof(tv));
    memset(&a, 0, sizeof(a));
    a.sin_family = S_AF_INET;
    a.sin_port   = htons(53);
    memcpy(&a.sin_addr.s_addr, srv, 4);
    if (connect(fd, (struct sockaddr *)&a, sizeof(a)) < 0) { close(fd); return -1; }
    l[0] = (unsigned char)(ql >> 8); l[1] = (unsigned char)ql;
    if (send(fd, l, 2, 0) != 2 || send(fd, q, ql, 0) != (long)ql) { close(fd); return -1; }
    for (fatti = 0; fatti < 2; fatti += (unsigned int)n)
        if ((n = (int)recv(fd, l + fatti, 2 - fatti, 0)) <= 0) { close(fd); return -1; }
    lung = (unsigned int)l[0] << 8 | l[1];
    for (fatti = 0; fatti < lung; fatti += (unsigned int)n) {
        unsigned char scarto[512];

        /* past the caller's buffer: read and drop, the length says the size */
        if (fatti < max) n = (int)recv(fd, r + fatti, (lung < max ? lung : max) - fatti, 0);
        else n = (int)recv(fd, scarto, lung - fatti < sizeof(scarto) ? lung - fatti : sizeof(scarto), 0);
        if (n <= 0) { close(fd); return -1; }
    }
    close(fd);
    return (int)lung;
}

/* --- il risolutore ---------------------------------------------------------------------
 * Una domanda al DNS che il DHCP ha dato allo stack (IpConfig.dns), sopra un
 * socket UDP di questa sezione. Three attempts, waiting 2, 3 and 5 seconds.
 * ! A TIMEOUT ENDED THE SEARCH (voce 132, the user 26/11/2026: in Exilla a
 * site needs several tries). The loop went on only while esito was -2, and
 * a recvfrom that timed out set -3: one lost or slow answer and the name
 * "did not exist" - the next try found it in the router's cache. Now a
 * timeout sends the question again, and only the last one says EAI_AGAIN.
 * ! THE IDENTIFIER WAS THE CLOCK, and any datagram with it was believed
 * (what debug/bug_DNS001 fixed in lib/dns.c): now 16 random bits, and the
 * answer must come from the server asked, from port 53, to our question.
 * Somebody else's datagram does not cost an attempt: it is waited out.
 * (30/11/2026, res_query) Any question, the whole answer back: the length
 * (the answer may be longer than max: the length says how long, as
 * res_query does), -3 no answer, -11 no network. */
static int dns_manda(const unsigned char *q, unsigned int o, unsigned char *r, unsigned int max)
{
    static const unsigned int attesa[3] = { 2000, 3000, 5000 };
    unsigned char      buf[IPC_MSG_MAX_DATA], srv_ip[4];
    struct sockaddr_in srv, da;
    struct timeval     tv;
    unsigned int       dl;
    int                n, fd, giro, esito = -3;

    if ((n = dns_server(srv_ip)) != 0) return n;
    fd = socket(S_AF_INET, S_SOCK_DGRAM, 0);
    if (fd < 0) return -11;
    memset(&srv, 0, sizeof(srv));
    srv.sin_family = S_AF_INET;
    srv.sin_port   = htons(53);
    memcpy(&srv.sin_addr.s_addr, srv_ip, 4);

    for (giro = 0; giro < 3 && esito == -3; giro++) {
        unsigned int fine;

        if (sendto(fd, q, o, 0, (struct sockaddr *)&srv, sizeof(srv)) < 0) {
            dormi_ms(attesa[giro] / 4);         /* no route yet (ARP): try again */
            continue;
        }
        fine = uptime_ms() + attesa[giro];
        for (;;) {
            int resta = (int)(fine - uptime_ms());

            if (resta <= 0) break;              /* this attempt is over */
            tv.tv_sec = resta / 1000; tv.tv_usec = (resta % 1000) * 1000;
            setsockopt(fd, S_SOL_SOCKET, 20, &tv, sizeof(tv));
            dl = sizeof(da);
            n = (int)recvfrom(fd, buf, sizeof(buf), 0, (struct sockaddr *)&da, &dl);
            if (n < 0) break;                   /* timed out: ask again */
            /* not the server asked, not port 53, not our question: wait on */
            if (n < 12 || memcmp(&da.sin_addr.s_addr, srv_ip, 4) != 0 || da.sin_port != htons(53))
                continue;
            if (buf[0] != q[0] || buf[1] != q[1] || !(buf[2] & 0x80)) continue;
            if ((unsigned int)n < o || memcmp(buf + 12, q + 12, o - 12) != 0) continue;
            if (buf[2] & 0x02) {                /* TC: the whole answer over TCP */
                int t = dns_tcp(srv_ip, q, o, r, max);

                if (t >= 12) { esito = t; break; }
            }
            memcpy(r, buf, (unsigned int)n < max ? (unsigned int)n : max);
            esito = n;
            break;
        }
    }
    close(fd);
    return esito;
}

int dn_expand(const unsigned char *msg, const unsigned char *eom, const unsigned char *src,
              char *dst, int dstsiz);
int dn_skipname(const unsigned char *ptr, const unsigned char *eom);

/* ! ONLY THE NAME ASKED, OR WHAT IT IS AN ALIAS OF (voce 180 L 4.2): the
 * first A of any name in the answer was taken, whoever it belonged to; and
 * a CNAME whose address was not in the same answer said "no such name".
 * Now the owner of every record is compared, a CNAME moves the name looked
 * for, and an alias without its address is asked again (RFC 1034 5.3.3),
 * at most 8 links - a loop of aliases ends there. */
#define DNS_ALIAS_MAX 8

static void dns_senza_punto(char *s)
{
    size_t l = strlen(s);

    if (l > 1 && s[l - 1] == '.') s[l - 1] = 0;
}

static int dns_chiedi(const char *nome, unsigned char ip[4])
{
    unsigned char buf[IPC_MSG_MAX_DATA], q[300];
    char          cerco[256], proprio[256];
    unsigned int  k, dom, ris, p;
    int           o, n, giro;

    if (strlen(nome) >= sizeof(cerco)) return -2;
    strcpy(cerco, nome);
    dns_senza_punto(cerco);
    for (giro = 0; giro <= DNS_ALIAS_MAX; giro++) {
        const unsigned char *eom;
        int                  alias = 0, s;

        o = dns_componi(cerco, 1, 1, 0, q, sizeof(q));      /* IN, A */
        if (o < 0) return -2;
        n = dns_manda(q, (unsigned int)o, buf, sizeof(buf));
        if (n < 0) return n;
        if (n > (int)sizeof(buf)) n = (int)sizeof(buf);
        if (n < 12) return -4;
        if ((buf[3] & 0x0F) == 3) return -2;                /* NXDOMAIN */
        if ((buf[3] & 0x0F) != 0) return -4;
        eom = buf + n;
        dom = (unsigned int)buf[4] << 8 | buf[5];
        ris = (unsigned int)buf[6] << 8 | buf[7];
        p = 12;
        for (k = 0; k < dom; k++) {                         /* the questions */
            s = dn_skipname(buf + p, eom);
            if (s < 0 || p + (unsigned int)s + 4 > (unsigned int)n) return -4;
            p += (unsigned int)s + 4;
        }
        for (k = 0; k < ris; k++) {                         /* the answers */
            unsigned int tipo, classe, lung;

            if (dn_expand(buf, eom, buf + p, proprio, sizeof(proprio)) < 0) return -4;
            s = dn_skipname(buf + p, eom);
            if (s < 0 || p + (unsigned int)s + 10 > (unsigned int)n) return -4;
            p += (unsigned int)s;
            tipo   = (unsigned int)buf[p] << 8 | buf[p + 1];
            classe = (unsigned int)buf[p + 2] << 8 | buf[p + 3];
            lung   = (unsigned int)buf[p + 8] << 8 | buf[p + 9];
            p += 10;
            if (p + lung > (unsigned int)n) return -4;
            dns_senza_punto(proprio);
            if (classe == 1 && strcasecmp(proprio, cerco) == 0) {
                if (tipo == 1 && lung == 4) {
                    memcpy(ip, buf + p, 4);
                    return 0;
                }
                if (tipo == 5) {                            /* CNAME: its target now */
                    if (dn_expand(buf, eom, buf + p, cerco, sizeof(cerco)) < 0) return -4;
                    dns_senza_punto(cerco);
                    alias = 1;
                }
            }
            p += lung;
        }
        if (!alias) return -2;      /* an answer without an address: no name */
    }
    return -2;                      /* a chain longer than 8 aliases */
}

/* the services EX-OS knows by name (there is no /etc/services): getaddrinfo
 * and getservbyname/getservbyport read the same table */
static const struct { const char *nome; int porta; } g_servizi[] = {
    { "http", 80 }, { "https", 443 }, { "ftp", 21 }, { "ssh", 22 },
    { "telnet", 23 }, { "domain", 53 }, { "smtp", 25 }, { "pop3", 110 },
    { "imap", 143 }, { "ntp", 123 }, { "mysql", 3306 },
};

static int servizio_porta(const char *s, int solo_numeri)
{
    unsigned int i;
    char        *fine;
    long         v;

    if (!s || !*s) return 0;
    v = strtol(s, &fine, 10);
    if (*fine == '\0') return (v >= 0 && v <= 65535) ? (int)v : -1;
    if (solo_numeri) return -1;
    for (i = 0; i < sizeof(g_servizi) / sizeof(g_servizi[0]); i++)
        if (strcmp(s, g_servizi[i].nome) == 0) return g_servizi[i].porta;
    return -1;
}

struct servent { char *s_name; char **s_aliases; int s_port; char *s_proto; };

/* getservbyname/getservbyport (OpenSSL's BIO_lookup without getaddrinfo):
 * the table above, any protocol; static, not reentrant, as in every libc.
 * s_port is in network order. */
static struct servent *servizio(const char *nome, int porta, const char *proto)
{
    static char          *niente[1] = { 0 };
    static char           p_tcp[] = "tcp", p_udp[] = "udp";
    static struct servent se;
    unsigned int i;

    for (i = 0; i < sizeof(g_servizi) / sizeof(g_servizi[0]); i++)
        if (nome ? strcmp(nome, g_servizi[i].nome) == 0 : porta == g_servizi[i].porta) {
            se.s_name = (char *)g_servizi[i].nome;
            se.s_aliases = niente;
            se.s_port = (int)htons((unsigned short)g_servizi[i].porta);
            se.s_proto = (proto && strcmp(proto, "udp") == 0) ? p_udp : p_tcp;
            return &se;
        }
    return NULL;
}

struct servent *getservbyname(const char *nome, const char *proto)
{
    return nome ? servizio(nome, -1, proto) : NULL;
}

struct servent *getservbyport(int porta, const char *proto)
{
    return servizio(NULL, ntohs((unsigned short)porta), proto);
}

void freeaddrinfo(struct addrinfo *ai);

/* =============================================================================
 * hosts_cerca (D63, 17 December 2026): /boot/hosts, Linux's /etc/hosts format
 * - "192.168.0.30  nas nas.casa", # comments, any blanks - read before the
 * DNS by getaddrinfo, gethostbyname and lib/dns.c, so a name is the same
 * everywhere. IPv4 lines only (the stack has no IPv6: those lines are
 * skipped, as unparsable ones). Names compared without case, as the DNS.
 * Read at every lookup: a few lines, no cache to go stale. 1 found (ip, and
 * the line's first name in canon if not NULL), 0 not there or no file.
 * ============================================================================= */
#define HOSTS_FILE "/boot/hosts"    /* the same in libc.h */
int hosts_cerca(const char *nome, unsigned char ip[4], char *canon, size_t ncanon)
{
    char  riga[512];
    FILE *f;
    int   trovato = 0;

    if (nome == NULL || nome[0] == '\0') return 0;
    f = fopen(HOSTS_FILE, "r");
    if (f == NULL) return 0;
    while (!trovato && fgets(riga, sizeof(riga), f) != NULL) {
        char         *p = strchr(riga, '#'), *ind, *n, *salva = NULL, *primo;
        unsigned char a[4];

        if (p) *p = '\0';
        ind = strtok_r(riga, " \t\r\n", &salva);
        if (ind == NULL || inet_pton(S_AF_INET, ind, a) != 1) continue;
        primo = NULL;
        while ((n = strtok_r(NULL, " \t\r\n", &salva)) != NULL) {
            if (primo == NULL) primo = n;
            if (strcasecmp(n, nome) != 0) continue;
            memcpy(ip, a, 4);
            if (canon != NULL && ncanon > 0) {
                strncpy(canon, primo, ncanon - 1);
                canon[ncanon - 1] = '\0';
            }
            trovato = 1;
            break;
        }
    }
    fclose(f);
    return trovato;
}

int getaddrinfo(const char *nodo, const char *servizio,
                const struct addrinfo *consigli, struct addrinfo **ris)
{
    unsigned char    ip[4] = { 0, 0, 0, 0 };
    int              flag = consigli ? consigli->ai_flags : 0;
    int              fam  = consigli ? consigli->ai_family : 0;
    int              tipo = consigli ? consigli->ai_socktype : 0;
    int              porta, t;
    struct addrinfo *testa = NULL, **coda = &testa;

    if (!ris) return -1;
    *ris = NULL;
    if (!nodo && !servizio) return -2;
    if (fam != 0 && fam != S_AF_INET) return -6;                         /* EAI_FAMILY */
    if (tipo != 0 && tipo != S_SOCK_STREAM && tipo != S_SOCK_DGRAM) return -7;
    porta = servizio_porta(servizio, flag & 0x400);
    if (porta < 0) return -8;                                            /* EAI_SERVICE */

    if (!nodo) {
        if (!(flag & 0x01)) { ip[0] = 127; ip[3] = 1; }                  /* non passivo */
    } else if (inet_pton(S_AF_INET, nodo, ip) != 1) {
        if (flag & 0x04) return -2;                                      /* NUMERICHOST */
        if (hosts_cerca(nodo, ip, NULL, 0)) { /* /boot/hosts first (D63) */ }
        else if (strcmp(nodo, "localhost") == 0) { ip[0] = 127; ip[3] = 1; }
        else {
            int r = dns_chiedi(nodo, ip);

            if (r != 0) return r;
        }
    }

    for (t = S_SOCK_STREAM; t <= S_SOCK_DGRAM; t++) {
        struct addrinfo    *a;
        struct sockaddr_in *s;
        size_t              ln = (flag & 0x02) && nodo ? strlen(nodo) + 1 : 0;

        if (tipo && tipo != t) continue;
        a = (struct addrinfo *)malloc(sizeof(*a) + sizeof(*s) + ln);
        if (!a) { freeaddrinfo(testa); return -10; }                     /* EAI_MEMORY */
        memset(a, 0, sizeof(*a) + sizeof(*s));
        s = (struct sockaddr_in *)(a + 1);
        s->sin_family = S_AF_INET;
        s->sin_port   = htons((unsigned short)porta);
        memcpy(&s->sin_addr.s_addr, ip, 4);
        a->ai_family   = S_AF_INET;
        a->ai_socktype = t;
        a->ai_protocol = t == S_SOCK_STREAM ? S_IPPROTO_TCP : S_IPPROTO_UDP;
        a->ai_addrlen  = sizeof(*s);
        a->ai_addr     = (struct sockaddr *)s;
        if (ln) { a->ai_canonname = (char *)(s + 1); memcpy(a->ai_canonname, nodo, ln); }
        *coda = a;
        coda  = &a->ai_next;
    }
    *ris = testa;
    return 0;
}

void freeaddrinfo(struct addrinfo *ai)
{
    while (ai) {
        struct addrinfo *dopo = ai->ai_next;

        free(ai);
        ai = dopo;
    }
}

const char *gai_strerror(int e)
{
    switch (e) {
    case 0:   return "nessun errore";
    case -2:  return "nome sconosciuto";
    case -3:  return "il DNS non risponde, riprovare";
    case -4:  return "errore del DNS";
    case -6:  return "famiglia di indirizzi non supportata";
    case -7:  return "tipo di socket non supportato";
    case -8:  return "servizio sconosciuto";
    case -10: return "memoria esaurita";
    case -11: return "errore di sistema (vedi errno)";
    default:  return "errore di risoluzione";
    }
}

int getnameinfo(const struct sockaddr *a, unsigned int len, char *host,
                unsigned int hlen, char *serv, unsigned int slen, int flag)
{
    unsigned char ip[4];
    unsigned int  porta;

    /* solo numerico: non c'e' la ricerca inversa, quindi chi pretende un
     * nome (NI_NAMEREQD, 8) riceve EAI_NONAME, come per un indirizzo senza */
    if (indirizzo_in(a, len, ip, &porta) < 0) return -6;
    if ((flag & 8) && host && hlen) return -2;
    if (host && hlen && !inet_ntop(S_AF_INET, ip, host, hlen)) return -11;
    if (serv && slen) snprintf(serv, slen, "%u", porta);
    return 0;
}

/* Nessuna ricerca inversa: il nome e' il numero (vedi libc.h). */
struct hostent *gethostbyaddr(const void *ind, unsigned int len, int famiglia)
{
    static unsigned char  ip[4];
    static char          *lista[2], *alias[1];
    static char           nome[16];
    static struct hostent h;
    extern int            h_errno;

    if (!ind || len != 4 || famiglia != S_AF_INET) { h_errno = 1; return NULL; }
    memcpy(ip, ind, 4);
    inet_ntop(S_AF_INET, ip, nome, sizeof(nome));
    lista[0] = (char *)ip; lista[1] = NULL; alias[0] = NULL;
    h.h_name = nome; h.h_aliases = alias; h.h_addrtype = S_AF_INET;
    h.h_length = 4; h.h_addr_list = lista;
    return &h;
}

/* =============================================================================
 * THE RESOLVER INTERFACE (30 November 2026, kernel 0.374): res_query and its
 * family, dn_expand, ns_get16... - in the libc, as glibc does since 2.34;
 * /lib/libresolv.so only names the libc, for programs that open it by name.
 * ! EXBIRD STOPPED ON "LOOKING UP CONFIGURATION" (the user, on the .253):
 * Thunderbird asks the MX records of the mail domain through ctypes on
 * libresolv (DNS.worker.mjs); without it the worker threw an Error it cannot
 * send back, the promise never settled and the wizard spun forever.
 * The server is the one DHCP gave the stack, read at every question
 * (dns_server): res_init has nothing to load; the _res state is filled for
 * who reads it (Qt's QHostInfo, res_ninit). No search list on EX-OS: the
 * local domain is empty, res_search is res_query (a trailing dot removed).
 * h_errno as on Linux: 1 HOST_NOT_FOUND, 2 TRY_AGAIN, 3 NO_RECOVERY,
 * 4 NO_DATA.
 * ============================================================================= */
/* the shape of lib/include/resolv.h (that header pulls libc.h in again) */
#define MAXNS         3
#define MAXDNSRCH     6
#define NS_MAXDNAME   1025
#define RES_INIT      0x00000001
#define RES_RECURSE   0x00000040
#define RES_DEFNAMES  0x00000080
#define RES_DNSRCH    0x00000200
struct __res_state {
    int                retrans, retry;
    unsigned long      options;
    int                nscount;
    struct sockaddr_in nsaddr_list[MAXNS];
    unsigned short     id;
    char              *dnsrch[MAXDNSRCH + 1];
    char               defdname[256];
};
typedef struct __res_state *res_state;

struct __res_state _res;

static void res_riempi(res_state st)
{
    unsigned char srv[4];

    if (!st) return;
    memset(st, 0, sizeof(*st));
    st->retrans = 2; st->retry = 3;
    st->options = RES_INIT | RES_RECURSE | RES_DEFNAMES | RES_DNSRCH;
    if (dns_server(srv) == 0) {
        st->nscount = 1;
        st->nsaddr_list[0].sin_family = S_AF_INET;
        st->nsaddr_list[0].sin_port   = htons(53);
        memcpy(&st->nsaddr_list[0].sin_addr.s_addr, srv, 4);
    }
}

int res_init(void)              { res_riempi(&_res); return 0; }
int res_ninit(res_state st)     { if (!st) { errno = EINVAL; return -1; } res_riempi(st); return 0; }
void res_nclose(res_state st)   { if (st) st->options &= ~(unsigned long)RES_INIT; }
void res_close(void)            { res_nclose(&_res); }
struct __res_state *__res_state(void) { return &_res; }

int res_mkquery(int op, const char *dname, int classe, int tipo, const unsigned char *dati,
                int datilen, const unsigned char *newrr, unsigned char *buf, int buflen)
{
    int n;

    (void)dati; (void)datilen; (void)newrr;     /* QUERY only, as glibc */
    if (op != 0 || buflen < 0) { errno = EINVAL; return -1; }
    n = dns_componi(dname, classe, tipo, op, buf, (unsigned int)buflen);
    if (n < 0) { errno = E_MSGSIZE; return -1; }
    return n;
}

int res_nmkquery(res_state st, int op, const char *dname, int classe, int tipo,
                 const unsigned char *dati, int datilen, const unsigned char *newrr,
                 unsigned char *buf, int buflen)
{
    (void)st;
    return res_mkquery(op, dname, classe, tipo, dati, datilen, newrr, buf, buflen);
}

int res_send(const unsigned char *msg, int msglen, unsigned char *risp, int rlen)
{
    int n;

    if (!msg || msglen < 12 || !risp || rlen < 12) { errno = EINVAL; return -1; }
    n = dns_manda(msg, (unsigned int)msglen, risp, (unsigned int)rlen);
    if (n < 0) { errno = n == -3 ? ETIMEDOUT : E_CONNREFUSED; return -1; }
    return n;
}

int res_nsend(res_state st, const unsigned char *msg, int msglen, unsigned char *risp, int rlen)
{
    (void)st;
    return res_send(msg, msglen, risp, rlen);
}

int res_query(const char *dname, int classe, int tipo, unsigned char *risp, int rlen)
{
    unsigned char q[300];
    int           o, n, rc;

    if (!dname || !risp || rlen < 12) { h_errno = 3; errno = EINVAL; return -1; }
    o = dns_componi(dname, classe, tipo, 0, q, sizeof(q));
    if (o < 0) { h_errno = 3; errno = E_MSGSIZE; return -1; }
    n = dns_manda(q, (unsigned int)o, risp, (unsigned int)rlen);
    if (n < 0) { h_errno = n == -3 ? 2 : 3; return -1; }
    rc = risp[3] & 0x0F;
    if (rc == 3) { h_errno = 1; return -1; }                    /* NXDOMAIN */
    if (rc == 2) { h_errno = 2; return -1; }                    /* SERVFAIL */
    if (rc != 0) { h_errno = 3; return -1; }
    if (risp[6] == 0 && risp[7] == 0) { h_errno = 4; return -1; } /* no records */
    return n;
}

int res_nquery(res_state st, const char *dname, int classe, int tipo, unsigned char *risp, int rlen)
{
    (void)st;
    return res_query(dname, classe, tipo, risp, rlen);
}

int res_querydomain(const char *nome, const char *dominio, int classe, int tipo,
                    unsigned char *risp, int rlen)
{
    char   tutto[NS_MAXDNAME + 2];
    size_t a, b;

    if (!nome) { h_errno = 3; return -1; }
    if (!dominio || !dominio[0]) return res_query(nome, classe, tipo, risp, rlen);
    a = strlen(nome); b = strlen(dominio);
    if (a && nome[a - 1] == '.') a--;
    if (a + 1 + b + 1 > sizeof(tutto)) { h_errno = 3; errno = E_MSGSIZE; return -1; }
    memcpy(tutto, nome, a); tutto[a] = '.'; memcpy(tutto + a + 1, dominio, b + 1);
    return res_query(tutto, classe, tipo, risp, rlen);
}

int res_nquerydomain(res_state st, const char *nome, const char *dominio, int classe, int tipo,
                     unsigned char *risp, int rlen)
{
    (void)st;
    return res_querydomain(nome, dominio, classe, tipo, risp, rlen);
}

int res_search(const char *dname, int classe, int tipo, unsigned char *risp, int rlen)
{
    char   n[NS_MAXDNAME + 1];
    size_t l;

    if (!dname) { h_errno = 3; return -1; }
    l = strlen(dname);
    if (l == 0 || l > NS_MAXDNAME) { h_errno = 3; errno = E_MSGSIZE; return -1; }
    memcpy(n, dname, l + 1);
    if (l > 1 && n[l - 1] == '.') n[l - 1] = 0;         /* absolute: the root dot */
    return res_query(n, classe, tipo, risp, rlen);
}

int res_nsearch(res_state st, const char *dname, int classe, int tipo, unsigned char *risp, int rlen)
{
    (void)st;
    return res_search(dname, classe, tipo, risp, rlen);
}

/* a name of the message at src in dotted text; the bytes it takes at src
 * (a pointer is 2), or -1: past eom, a pointer loop, too long for dst */
int dn_expand(const unsigned char *msg, const unsigned char *eom, const unsigned char *src,
              char *dst, int dstsiz)
{
    const unsigned char *p = src;
    int                  usati = -1, scritti = 0, salti = 0;

    if (!msg || !eom || !src || !dst || dstsiz <= 0 || src < msg || src >= eom) return -1;
    for (;;) {
        unsigned int l;

        if (p >= eom) return -1;
        l = *p;
        if ((l & 0xC0) == 0xC0) {
            unsigned int off;

            if (p + 1 >= eom) return -1;
            off = (l & 0x3F) << 8 | p[1];
            if (usati < 0) usati = (int)(p + 2 - src);
            if (++salti > 127 || msg + off >= eom) return -1;   /* a loop */
            p = msg + off;
            continue;
        }
        if (l & 0xC0) return -1;                /* 0x40, 0x80: not used */
        p++;
        if (l == 0) break;
        if (p + l > eom) return -1;
        if (scritti && scritti + 1 >= dstsiz) return -1;
        if (scritti) dst[scritti++] = '.';
        if (scritti + (int)l + 1 > dstsiz) return -1;
        {
            unsigned int i;

            for (i = 0; i < l; i++) {
                unsigned char c = p[i];

                /* the escapes of dn_expand: \. \\ and \DDD for the rest */
                if (c == '.' || c == '\\') {
                    if (scritti + 3 > dstsiz) return -1;
                    dst[scritti++] = '\\'; dst[scritti++] = (char)c;
                } else if (c <= 0x20 || c >= 0x7F) {
                    if (scritti + 5 > dstsiz) return -1;
                    dst[scritti++] = '\\';
                    dst[scritti++] = (char)('0' + c / 100);
                    dst[scritti++] = (char)('0' + c / 10 % 10);
                    dst[scritti++] = (char)('0' + c % 10);
                } else dst[scritti++] = (char)c;
            }
        }
        p += l;
    }
    if (scritti + 1 > dstsiz) return -1;
    dst[scritti] = 0;
    if (scritti == 0 && dstsiz > 1) { dst[0] = '.'; dst[1] = 0; }   /* the root */
    if (usati < 0) usati = (int)(p - src);
    return usati;
}

/* dotted text in labels at dst; no compression (dnptrs is allowed to be
 * NULL in the interface, and an uncompressed name is always valid) */
int dn_comp(const char *src, unsigned char *dst, int dstsiz, unsigned char **dnptrs,
            unsigned char **lastdnptr)
{
    int o = 0;
    const char *s = src;

    (void)dnptrs; (void)lastdnptr;
    if (!src || !dst || dstsiz <= 0) return -1;
    if (s[0] == '.' && s[1] == 0) s++;
    while (*s) {
        unsigned char lab[64];
        int           l = 0;

        while (*s && *s != '.') {
            int c = (unsigned char)*s++;

            if (c == '\\' && *s) {
                if (s[0] >= '0' && s[0] <= '9' && s[1] >= '0' && s[1] <= '9' && s[2] >= '0' && s[2] <= '9') {
                    c = (s[0] - '0') * 100 + (s[1] - '0') * 10 + (s[2] - '0');
                    s += 3;
                    if (c > 255) return -1;
                } else c = (unsigned char)*s++;
            }
            if (l >= 63) return -1;
            lab[l++] = (unsigned char)c;
        }
        if (l == 0) return -1;                  /* an empty label */
        if (o + 1 + l + 1 > dstsiz || o + 1 + l > 254) return -1;
        dst[o++] = (unsigned char)l;
        memcpy(dst + o, lab, (size_t)l); o += l;
        if (*s == '.') s++;
    }
    if (o + 1 > dstsiz) return -1;
    dst[o++] = 0;
    return o;
}

/* the bytes of the name at ptr, or -1 */
int dn_skipname(const unsigned char *ptr, const unsigned char *eom)
{
    const unsigned char *p = ptr;

    if (!ptr || !eom) return -1;
    while (p < eom) {
        unsigned int l = *p;

        if ((l & 0xC0) == 0xC0) return p + 2 <= eom ? (int)(p + 2 - ptr) : -1;
        if (l & 0xC0) return -1;
        p += 1 + l;
        if (l == 0) return (int)(p - ptr);
    }
    return -1;
}

unsigned int ns_get16(const unsigned char *p) { return (unsigned int)p[0] << 8 | p[1]; }
unsigned long ns_get32(const unsigned char *p)
{
    return (unsigned long)p[0] << 24 | (unsigned long)p[1] << 16 | (unsigned long)p[2] << 8 | p[3];
}
void ns_put16(unsigned int v, unsigned char *p)  { p[0] = (unsigned char)(v >> 8); p[1] = (unsigned char)v; }
void ns_put32(unsigned long v, unsigned char *p)
{
    p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);  p[3] = (unsigned char)v;
}
/* the old names (BIND 4), still declared by some programs */
unsigned short _getshort(const unsigned char *p) { return (unsigned short)ns_get16(p); }
unsigned int _getlong(const unsigned char *p)    { return (unsigned int)ns_get32(p); }

struct hostent *gethostbyname(const char *nome)
{
    static unsigned char  ip[4];
    static char          *lista[2];
    static char           nome_c[256];
    static struct hostent h;
    static char          *alias[1];

    if (!nome) return NULL;
    strncpy(nome_c, nome, sizeof(nome_c) - 1);
    if (inet_pton(S_AF_INET, nome, ip) != 1) {
        /* /boot/hosts first (D63): h_name is the line's first name, as glibc */
        if (hosts_cerca(nome, ip, nome_c, sizeof(nome_c))) { }
        else if (strcmp(nome, "localhost") == 0) { ip[0] = 127; ip[1] = 0; ip[2] = 0; ip[3] = 1; }
        else if (dns_chiedi(nome, ip) != 0) return NULL;
    }
    lista[0] = (char *)ip; lista[1] = NULL; alias[0] = NULL;
    h.h_name = nome_c; h.h_aliases = alias; h.h_addrtype = S_AF_INET;
    h.h_length = 4; h.h_addr_list = lista;
    return &h;
}

/* =============================================================================
 * sem_open, sem_close, sem_unlink (0.373, Qt's QSystemSemaphore): a named
 * semaphore is a named zone (shm_open "/sem.<name>", a page) holding the
 * sem_t and a "ready" word. Who creates it (O_CREAT | O_EXCL succeeded)
 * sizes it, writes the value, then ready; who opens it waits for ready.
 * The same name in one process gives the same sem_t, counted (POSIX).
 * ! LIKE EVERY ZONE IT LIVES WHILE SOMEONE HOLDS IT (kernel/include/shm.h):
 * sem_unlink does nothing, the name goes with the last sem_close or exit.
 * ============================================================================= */
typedef struct SemAperto {
    struct SemAperto *succ;
    sem_t            *s;
    int               quanti;
    char              nome[];
} SemAperto;
typedef struct { sem_t s; volatile int pronto; } SemZona;
static SemAperto   *g_sem_aperti;
static volatile int g_sem_m;

sem_t *sem_open(const char *nome, int flag, ...)
{
    SemAperto *a;
    SemZona   *z;
    char       k[300];
    mode_t     modo = 0600;
    unsigned   v = 0, giri;
    int        fd, creato = 0;
    struct stat st;

    if (!nome || !nome[0] || strlen(nome) > 250) { errno = EINVAL; return (sem_t *)0; }
    if (flag & O_CREAT) {
        __builtin_va_list ap;

        __builtin_va_start(ap, flag);
        modo = (mode_t)__builtin_va_arg(ap, unsigned int);
        v    = __builtin_va_arg(ap, unsigned int);
        __builtin_va_end(ap);
        if (v > SEM_CONTA) { errno = EINVAL; return (sem_t *)0; }
    }
    while (*nome == '/') nome++;
    snprintf(k, sizeof(k), "/sem.%s", nome);

    mutex_prendi(&g_sem_m);
    for (a = g_sem_aperti; a; a = a->succ)
        if (strcmp(a->nome, k) == 0) {
            if ((flag & (O_CREAT | 0x80)) == (O_CREAT | 0x80)) {
                mutex_lascia(&g_sem_m); errno = EEXIST; return (sem_t *)0;
            }
            a->quanti++;
            mutex_lascia(&g_sem_m);
            return a->s;
        }
    fd = -1;
    if (flag & O_CREAT) {
        fd = shm_open(k, 2 /* O_RDWR */ | O_CREAT | 0x80 /* O_EXCL */, modo);
        if (fd >= 0) creato = 1;
        else if (errno != EEXIST || (flag & 0x80)) { mutex_lascia(&g_sem_m); return (sem_t *)0; }
    }
    if (fd < 0 && (fd = shm_open(k, 2, 0)) < 0) { mutex_lascia(&g_sem_m); return (sem_t *)0; }
    if (creato && ftruncate(fd, 4096) != 0) { close(fd); mutex_lascia(&g_sem_m); return (sem_t *)0; }
    /* who opens it may come before the creator sized it: a few ms */
    for (giri = 0; !creato && fstat(fd, &st) == 0 && st.st_size == 0 && giri < 2000; giri++)
        dormi_ms(1);
    z = (SemZona *)mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (z == (SemZona *)MAP_FAILED) { mutex_lascia(&g_sem_m); return (sem_t *)0; }
    if (creato) {
        z->s.s = (int)v | SEM_COMUNE;
        __sync_synchronize();
        z->pronto = 1;
    } else {
        for (giri = 0; !z->pronto && giri < 2000; giri++) dormi_ms(1);
        if (!z->pronto) { munmap(z, 4096); mutex_lascia(&g_sem_m); errno = EAGAIN; return (sem_t *)0; }
    }
    a = (SemAperto *)malloc(sizeof(SemAperto) + strlen(k) + 1);
    if (!a) { munmap(z, 4096); mutex_lascia(&g_sem_m); errno = ENOMEM; return (sem_t *)0; }
    strcpy(a->nome, k);
    a->s = &z->s; a->quanti = 1;
    a->succ = g_sem_aperti; g_sem_aperti = a;
    mutex_lascia(&g_sem_m);
    return a->s;
}

int sem_close(sem_t *s)
{
    SemAperto **pa, *a;

    mutex_prendi(&g_sem_m);
    for (pa = &g_sem_aperti; (a = *pa) != NULL; pa = &a->succ)
        if (a->s == s) {
            if (--a->quanti == 0) {
                *pa = a->succ;
                munmap((void *)a->s, 4096);
                free(a);
            }
            mutex_lascia(&g_sem_m);
            return 0;
        }
    mutex_lascia(&g_sem_m);
    errno = EINVAL;
    return -1;
}

int sem_unlink(const char *nome)
{
    char k[300];

    if (!nome || !nome[0]) { errno = ENOENT; return -1; }
    while (*nome == '/') nome++;
    snprintf(k, sizeof(k), "/sem.%s", nome);
    return shm_unlink(k);
}

/* =============================================================================
 * System V IPC (0.373, voce 85): <sys/ipc.h>, <sys/shm.h>, <sys/sem.h>.
 * A segment or a set is a named zone, "/sysvshm.<id>" or "/sysvsem.<id>":
 * any process that knows the id finds it. A process holds a descriptor on
 * every one it got or used (the zone lives while someone holds it), kept
 * in g_sysv until IPC_RMID or the end. The first page of a zone is a header
 * written by the creator, then "pronto"; the data of a segment follow it.
 * ============================================================================= */
/* as in lib/include/sys/ipc.h, shm.h, sem.h: THEY MUST MATCH */
#ifndef EXOS_KEY_T
#define EXOS_KEY_T
typedef int key_t;
#endif
struct ipc_perm { key_t __key; uid_t uid; gid_t gid; uid_t cuid; gid_t cgid; unsigned short mode, __seq; };
struct shmid_ds { struct ipc_perm shm_perm; size_t shm_segsz; time_t shm_atime, shm_dtime, shm_ctime;
                  pid_t shm_cpid, shm_lpid; unsigned long shm_nattch; };
struct sembuf   { unsigned short sem_num; short sem_op; short sem_flg; };
struct semid_ds { struct ipc_perm sem_perm; time_t sem_otime, sem_ctime; unsigned long sem_nsems; };
#define IPC_PRIVATE ((key_t)0)
#define IPC_CREAT   01000
#define IPC_EXCL    02000
#define IPC_NOWAIT  04000
#define IPC_RMID    0
#define IPC_SET     1
#define IPC_STAT    2
#define SEM_UNDO    0x1000
#define GETPID      11
#define GETVAL      12
#define GETALL      13
#define GETNCNT     14
#define GETZCNT     15
#define SETVAL      16
#define SETALL      17
#define SEMVMX      32767
#ifndef EIDRM
#define EIDRM       43
#endif
#define SYSV_PAGINA 4096u
#define SYSV_MAGICO_SHM 0x53484D31
#define SYSV_MAGICO_SEM 0x53454D31

typedef struct {
    int            magico;
    volatile int   pronto, rimosso;
    unsigned int   modo, cuid, cgid;
    int            cpid, lpid;
    volatile int   nattch;
    unsigned long  byte;            /* the segment's size, as asked */
    long long      atime, dtime, ctime_;
} SysvShmTesta;

typedef struct {
    volatile int val, pid, ncnt, zcnt;
} SysvSem;

typedef struct {
    int            magico;
    volatile int   pronto, rimosso;
    unsigned int   modo, cuid, cgid;
    int            nsem;
    volatile int   lucchetto;
    volatile int   turno;           /* moves at every change: the sleepers wait on it */
    long long      otime, ctime_;
    SysvSem        s[];
} SysvSemTesta;

typedef struct SysvTenuto {
    struct SysvTenuto *succ;
    int    id, sem, fd;
    void  *base;                    /* a set: its mapping */
    size_t lung;
} SysvTenuto;

typedef struct SysvAttacco {
    struct SysvAttacco *succ;
    char  *base;
    size_t lung;
    int    id;
} SysvAttacco;

typedef struct SysvAnnulla {
    struct SysvAnnulla *succ;
    int id, num, quanto;
} SysvAnnulla;

static SysvTenuto  *g_sysv;
static SysvAttacco *g_sysv_att;
static SysvAnnulla *g_sysv_ann;
static volatile int g_sysv_m;

key_t ftok(const char *percorso, int id)
{
    struct stat st;

    if (stat(percorso, &st) != 0) return (key_t)-1;
    return (key_t)(((unsigned)id & 0xFFu) << 24 | ((unsigned)st.st_dev & 0xFFu) << 16 |
                   ((unsigned)st.st_ino & 0xFFFFu));
}

static void sysv_nome(char *k, int sem, int id)
{
    snprintf(k, 32, "/sysv%s.%d", sem ? "sem" : "shm", id);
}

static SysvTenuto *sysv_tenuto(int sem, int id)
{
    SysvTenuto *t;

    for (t = g_sysv; t; t = t->succ) if (t->sem == sem && t->id == id) return t;
    return (SysvTenuto *)0;
}

/* the header page (or the whole set) mapped; waits for "pronto" a little */
static void *sysv_mappa(int fd, size_t lung)
{
    void *p = mmap(NULL, lung, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);

    return p == MAP_FAILED ? (void *)0 : p;
}

static int sysv_aspetta_pronto(volatile int *pronto)
{
    unsigned giri;

    for (giri = 0; !*pronto && giri < 2000; giri++) dormi_ms(1);
    return *pronto;
}

/* get or make: the id, or -1 with errno. byte: what the zone must hold. */
static int sysv_prendi(int sem, key_t chiave, int flag, size_t byte, int *creato, int *fd_out)
{
    char k[32];
    int  id, fd = -1, giri;

    *creato = 0;
    if (chiave == IPC_PRIVATE) {
        for (giri = 0; giri < 64 && fd < 0; giri++) {
            id = (int)(((unsigned)uptime_ms() * 2654435761u ^ (unsigned)getpid() << 16 ^ (unsigned)giri * 40503u) & 0x7FFFFFFFu);
            if (id == 0) continue;
            sysv_nome(k, sem, id);
            fd = shm_open(k, 2 | O_CREAT | 0x80, (mode_t)(flag & 0777));
        }
        if (fd < 0) return -1;
        *creato = 1;
    } else {
        id = (int)((unsigned)chiave & 0x7FFFFFFFu);
        if (id == 0) id = 1;
        sysv_nome(k, sem, id);
        if (flag & IPC_CREAT) {
            fd = shm_open(k, 2 | O_CREAT | 0x80, (mode_t)(flag & 0777));
            if (fd >= 0) *creato = 1;
            else if (errno != EEXIST || (flag & IPC_EXCL)) return -1;
        }
        if (fd < 0 && (fd = shm_open(k, 2, 0)) < 0) return -1;
    }
    if (*creato && ftruncate(fd, (off_t)byte) != 0) { close(fd); return -1; }
    *fd_out = fd;
    return id;
}

static void sysv_tieni(int sem, int id, int fd, void *base, size_t lung)
{
    SysvTenuto *t = (SysvTenuto *)malloc(sizeof(SysvTenuto));

    if (!t) return;                 /* the descriptor stays open: still held */
    t->id = id; t->sem = sem; t->fd = fd; t->base = base; t->lung = lung;
    t->succ = g_sysv; g_sysv = t;
}

int shmget(key_t chiave, size_t dim, int flag)
{
    SysvShmTesta *t;
    SysvTenuto   *h;
    struct stat   st;
    int           id, fd, creato;

    mutex_prendi(&g_sysv_m);
    id = sysv_prendi(0, chiave, flag, SYSV_PAGINA + ((dim + SYSV_PAGINA - 1u) & ~(size_t)(SYSV_PAGINA - 1u)),
                     &creato, &fd);
    if (id < 0) { mutex_lascia(&g_sysv_m); return -1; }
    if (creato && dim == 0) { close(fd); mutex_lascia(&g_sysv_m); errno = EINVAL; return -1; }
    if (!creato) {      /* the creator may not have sized it yet */
        unsigned giri;
        for (giri = 0; fstat(fd, &st) == 0 && st.st_size == 0 && giri < 2000; giri++) dormi_ms(1);
    }
    if ((t = (SysvShmTesta *)sysv_mappa(fd, SYSV_PAGINA)) == NULL) { close(fd); mutex_lascia(&g_sysv_m); return -1; }
    if (creato) {
        t->magico = SYSV_MAGICO_SHM; t->byte = dim; t->modo = (unsigned)flag & 0777u;
        t->cuid = (unsigned)getuid(); t->cgid = (unsigned)getgid(); t->cpid = getpid();
        t->ctime_ = (long long)time(NULL);
        __sync_synchronize();
        t->pronto = 1;
    } else if (!sysv_aspetta_pronto(&t->pronto) || t->magico != SYSV_MAGICO_SHM || dim > t->byte) {
        int e = t->pronto && t->magico == SYSV_MAGICO_SHM ? EINVAL : EAGAIN;
        munmap(t, SYSV_PAGINA); close(fd); mutex_lascia(&g_sysv_m); errno = e; return -1;
    }
    munmap(t, SYSV_PAGINA);
    if ((h = sysv_tenuto(0, id)) != NULL) close(fd);    /* held already */
    else sysv_tieni(0, id, fd, NULL, 0);
    mutex_lascia(&g_sysv_m);
    return id;
}

/* a descriptor on the zone of id: the one held, or opened (and held) */
static int sysv_fd(int sem, int id)
{
    SysvTenuto *t = sysv_tenuto(sem, id);
    char        k[32];
    int         fd;

    if (t) return t->fd;
    sysv_nome(k, sem, id);
    if ((fd = shm_open(k, 2, 0)) < 0) { errno = EINVAL; return -1; }
    sysv_tieni(sem, id, fd, NULL, 0);
    return fd;
}

void *shmat(int id, const void *dove, int flag)
{
    SysvShmTesta *t;
    SysvAttacco  *a;
    struct stat   st;
    char         *p;
    int           fd;

    (void)dove; (void)flag;     /* the kernel chooses the address; SHM_RDONLY maps it writable */
    mutex_prendi(&g_sysv_m);
    if ((fd = sysv_fd(0, id)) < 0 || fstat(fd, &st) != 0 || st.st_size <= (off_t)SYSV_PAGINA) {
        mutex_lascia(&g_sysv_m); errno = EINVAL; return (void *)-1;
    }
    p = (char *)sysv_mappa(fd, (size_t)st.st_size);
    a = (SysvAttacco *)malloc(sizeof(SysvAttacco));
    if (!p || !a) {
        if (p) munmap(p, (size_t)st.st_size);
        free(a); mutex_lascia(&g_sysv_m); errno = ENOMEM; return (void *)-1;
    }
    t = (SysvShmTesta *)p;
    if (t->rimosso) { munmap(p, (size_t)st.st_size); free(a); mutex_lascia(&g_sysv_m); errno = EIDRM; return (void *)-1; }
    __sync_fetch_and_add(&t->nattch, 1);
    t->lpid = getpid(); t->atime = (long long)time(NULL);
    a->base = p; a->lung = (size_t)st.st_size; a->id = id;
    a->succ = g_sysv_att; g_sysv_att = a;
    mutex_lascia(&g_sysv_m);
    return p + SYSV_PAGINA;
}

int shmdt(const void *dove)
{
    SysvAttacco **pa, *a;

    mutex_prendi(&g_sysv_m);
    for (pa = &g_sysv_att; (a = *pa) != NULL; pa = &a->succ)
        if (a->base + SYSV_PAGINA == (const char *)dove) {
            SysvShmTesta *t = (SysvShmTesta *)a->base;

            __sync_fetch_and_sub(&t->nattch, 1);
            t->lpid = getpid(); t->dtime = (long long)time(NULL);
            *pa = a->succ;
            munmap(a->base, a->lung);
            free(a);
            mutex_lascia(&g_sysv_m);
            return 0;
        }
    mutex_lascia(&g_sysv_m);
    errno = EINVAL;
    return -1;
}

/* IPC_RMID: marked, and this process lets its descriptor go; the zone goes
 * with the last holder (<sys/ipc.h>) */
static void sysv_lascia(int sem, int id)
{
    SysvTenuto **pt, *t;
    char         k[32];

    for (pt = &g_sysv; (t = *pt) != NULL; pt = &t->succ)
        if (t->sem == sem && t->id == id) {
            *pt = t->succ;
            if (t->base) munmap(t->base, t->lung);
            close(t->fd);
            free(t);
            break;
        }
    sysv_nome(k, sem, id);
    shm_unlink(k);
}

int shmctl(int id, int cmd, struct shmid_ds *buf)
{
    SysvShmTesta *t;
    int           fd, r = 0;

    mutex_prendi(&g_sysv_m);
    if ((fd = sysv_fd(0, id)) < 0 || (t = (SysvShmTesta *)sysv_mappa(fd, SYSV_PAGINA)) == NULL) {
        mutex_lascia(&g_sysv_m); errno = EINVAL; return -1;
    }
    switch (cmd) {
    case IPC_STAT:
        if (!buf) { r = -1; errno = EFAULT; break; }
        memset(buf, 0, sizeof(*buf));
        buf->shm_perm.__key = id; buf->shm_perm.uid = buf->shm_perm.cuid = t->cuid;
        buf->shm_perm.gid = buf->shm_perm.cgid = t->cgid; buf->shm_perm.mode = (unsigned short)t->modo;
        buf->shm_segsz = t->byte; buf->shm_atime = t->atime; buf->shm_dtime = t->dtime;
        buf->shm_ctime = t->ctime_; buf->shm_cpid = t->cpid; buf->shm_lpid = t->lpid;
        buf->shm_nattch = (unsigned long)(t->nattch > 0 ? t->nattch : 0);
        break;
    case IPC_SET:
        if (!buf) { r = -1; errno = EFAULT; break; }
        t->modo = buf->shm_perm.mode & 0777u; t->ctime_ = (long long)time(NULL);
        break;
    case IPC_RMID:
        t->rimosso = 1;
        munmap(t, SYSV_PAGINA); t = NULL;
        sysv_lascia(0, id);
        break;
    default:
        r = -1; errno = EINVAL;
    }
    if (t) munmap(t, SYSV_PAGINA);
    mutex_lascia(&g_sysv_m);
    return r;
}

/* --- the semaphores ------------------------------------------------------- */
static size_t sysv_sem_byte(int n)
{
    size_t b = sizeof(SysvSemTesta) + (size_t)n * sizeof(SysvSem);

    return (b + SYSV_PAGINA - 1u) & ~(size_t)(SYSV_PAGINA - 1u);
}

/* the set of id, mapped once per process */
static SysvSemTesta *sysv_insieme(int id)
{
    SysvTenuto   *t;
    SysvSemTesta *z;
    struct stat   st;
    int           fd;

    if ((t = sysv_tenuto(1, id)) != NULL && t->base) return (SysvSemTesta *)t->base;
    if ((fd = sysv_fd(1, id)) < 0 || fstat(fd, &st) != 0 || st.st_size == 0) { errno = EINVAL; return NULL; }
    if ((z = (SysvSemTesta *)sysv_mappa(fd, (size_t)st.st_size)) == NULL) return NULL;
    if (!sysv_aspetta_pronto(&z->pronto) || z->magico != SYSV_MAGICO_SEM) {
        munmap(z, (size_t)st.st_size); errno = EINVAL; return NULL;
    }
    t = sysv_tenuto(1, id);
    if (t) { t->base = z; t->lung = (size_t)st.st_size; }
    return z;
}

static void sysv_chiudi_insieme(SysvSemTesta *z)
{
    while (mutex_cmpxchg(&z->lucchetto, 0, 1) != 0) sched_yield();
}
static void sysv_apri_insieme(SysvSemTesta *z)
{
    __sync_synchronize();
    z->lucchetto = 0;
}

/* a change: the turn moves and every sleeper looks again */
static void sysv_sveglia(SysvSemTesta *z)
{
    __sync_fetch_and_add(&z->turno, 1);
    _syscall2(SYS_ATTESA_SVEGLIA_COMUNE, (uintptr_t)&z->turno, 0);
}

int semget(key_t chiave, int quanti, int flag)
{
    SysvSemTesta *z;
    struct stat   st;
    int           id, fd, creato;
    size_t        b;

    if (quanti < 0 || quanti > 32000) { errno = EINVAL; return -1; }
    mutex_prendi(&g_sysv_m);
    b = sysv_sem_byte(quanti > 0 ? quanti : 1);
    id = sysv_prendi(1, chiave, flag, b, &creato, &fd);
    if (id < 0) { mutex_lascia(&g_sysv_m); return -1; }
    if (creato && quanti == 0) { close(fd); mutex_lascia(&g_sysv_m); errno = EINVAL; return -1; }
    if (!creato) {
        unsigned giri;
        for (giri = 0; fstat(fd, &st) == 0 && st.st_size == 0 && giri < 2000; giri++) dormi_ms(1);
        if (fstat(fd, &st) != 0 || st.st_size == 0) { close(fd); mutex_lascia(&g_sysv_m); errno = EAGAIN; return -1; }
        b = (size_t)st.st_size;
    }
    if ((z = (SysvSemTesta *)sysv_mappa(fd, b)) == NULL) { close(fd); mutex_lascia(&g_sysv_m); return -1; }
    if (creato) {
        z->magico = SYSV_MAGICO_SEM; z->nsem = quanti; z->modo = (unsigned)flag & 0777u;
        z->cuid = (unsigned)getuid(); z->cgid = (unsigned)getgid(); z->ctime_ = (long long)time(NULL);
        __sync_synchronize();
        z->pronto = 1;
    } else if (!sysv_aspetta_pronto(&z->pronto) || z->magico != SYSV_MAGICO_SEM || quanti > z->nsem) {
        int e = z->pronto && z->magico == SYSV_MAGICO_SEM ? EINVAL : EAGAIN;
        munmap(z, b); close(fd); mutex_lascia(&g_sysv_m); errno = e; return -1;
    }
    if (sysv_tenuto(1, id)) { munmap(z, b); close(fd); }
    else sysv_tieni(1, id, fd, z, b);
    mutex_lascia(&g_sysv_m);
    return id;
}

/* SEM_UNDO: what this process took, given back at a normal exit */
static void sysv_annulla_tutto(void)
{
    SysvAnnulla *a;

    for (a = g_sysv_ann; a; a = a->succ) {
        SysvSemTesta *z;

        if (a->quanto == 0 || (z = sysv_insieme(a->id)) == NULL || a->num >= z->nsem) continue;
        sysv_chiudi_insieme(z);
        z->s[a->num].val += a->quanto;
        if (z->s[a->num].val < 0) z->s[a->num].val = 0;
        if (z->s[a->num].val > SEMVMX) z->s[a->num].val = SEMVMX;
        sysv_apri_insieme(z);
        sysv_sveglia(z);
    }
}

static void sysv_annota(int id, int num, int op)
{
    static int registrato;
    SysvAnnulla *a;

    for (a = g_sysv_ann; a; a = a->succ) if (a->id == id && a->num == num) { a->quanto -= op; return; }
    if ((a = (SysvAnnulla *)malloc(sizeof(SysvAnnulla))) == NULL) return;
    a->id = id; a->num = num; a->quanto = -op;
    a->succ = g_sysv_ann; g_sysv_ann = a;
    if (!registrato) { registrato = 1; atexit(sysv_annulla_tutto); }
}

int semtimedop(int id, struct sembuf *op, size_t n, const struct timespec *t)
{
    SysvSemTesta *z;
    unsigned int  fine = 0;
    size_t        i;
    void         *pf;

    if (!op || n == 0) { errno = EINVAL; return -1; }
    if (t) {
        long long ms = (long long)t->tv_sec * 1000ll + (t->tv_nsec + 999999l) / 1000000l;
        if (t->tv_sec < 0 || t->tv_nsec < 0 || t->tv_nsec > 999999999l) { errno = EINVAL; return -1; }
        fine = uptime_ms() + (unsigned)(ms > 0x7FFFFFFFll ? 0x7FFFFFFF : ms);
    }
    mutex_prendi(&g_sysv_m);
    z = sysv_insieme(id);
    mutex_lascia(&g_sysv_m);
    if (!z) return -1;
    for (i = 0; i < n; i++) if (op[i].sem_num >= (unsigned)z->nsem) { errno = EFBIG; return -1; }
    pf = punto_entra();
    for (;;) {
        int    turno, cambia = 0;
        size_t chi = n;
        long   r;

        sysv_chiudi_insieme(z);
        if (z->rimosso) { sysv_apri_insieme(z); punto_esci(pf); errno = EIDRM; return -1; }
        for (i = 0; i < n && chi == n; i++) {
            int v = z->s[op[i].sem_num].val, k;
            size_t j;

            for (j = 0; j < i; j++) if (op[j].sem_num == op[i].sem_num) v += op[j].sem_op;  /* earlier ops of this call */
            k = op[i].sem_op;
            if ((k < 0 && v + k < 0) || (k == 0 && v != 0)) chi = i;
            else if (k > 0 && v + k > SEMVMX) { sysv_apri_insieme(z); punto_esci(pf); errno = ERANGE; return -1; }
        }
        if (chi == n) {
            for (i = 0; i < n; i++) {
                SysvSem *s = &z->s[op[i].sem_num];

                s->val += op[i].sem_op;
                s->pid  = getpid();
                if (op[i].sem_op) cambia = 1;
                if ((op[i].sem_flg & SEM_UNDO) && op[i].sem_op) sysv_annota(id, op[i].sem_num, op[i].sem_op);
            }
            z->otime = (long long)time(NULL);
            sysv_apri_insieme(z);
            if (cambia) sysv_sveglia(z);
            punto_esci(pf);
            return 0;
        }
        if (op[chi].sem_flg & IPC_NOWAIT) { sysv_apri_insieme(z); punto_esci(pf); errno = EAGAIN; return -1; }
        if (op[chi].sem_op < 0) z->s[op[chi].sem_num].ncnt++; else z->s[op[chi].sem_num].zcnt++;
        turno = z->turno;
        sysv_apri_insieme(z);
        {
            unsigned ms = 0;

            if (t) {
                unsigned ora = uptime_ms();
                ms = (int)(fine - ora) > 0 ? fine - ora : 0;
            }
            r = (t && ms == 0) ? -ETIMEDOUT
                               : _syscall3(pn(SYS_ATTESA_DORMI_COMUNE), (uintptr_t)&z->turno, (uint32_t)turno, ms);
        }
        sysv_chiudi_insieme(z);
        if (op[chi].sem_op < 0) z->s[op[chi].sem_num].ncnt--; else z->s[op[chi].sem_num].zcnt--;
        sysv_apri_insieme(z);
        if (r == -EINTR) { punto_esci(pf); errno = EINTR; return -1; }
        if (t && (r == -ETIMEDOUT || (int)(uptime_ms() - fine) >= 0)) { punto_esci(pf); errno = EAGAIN; return -1; }
    }
}

int semop(int id, struct sembuf *op, size_t n) { return semtimedop(id, op, n, (const struct timespec *)0); }

int semctl(int id, int num, int cmd, ...)
{
    union { int val; struct semid_ds *buf; unsigned short *array; } arg;
    __builtin_va_list ap;
    SysvSemTesta *z;
    int           i, r = 0;

    __builtin_va_start(ap, cmd);
    arg.buf = (struct semid_ds *)0;
    if (cmd == SETVAL) arg.val = __builtin_va_arg(ap, int);
    else if (cmd == IPC_STAT || cmd == IPC_SET || cmd == GETALL || cmd == SETALL)
        arg.buf = __builtin_va_arg(ap, struct semid_ds *);
    __builtin_va_end(ap);

    mutex_prendi(&g_sysv_m);
    z = sysv_insieme(id);
    if (!z) { mutex_lascia(&g_sysv_m); return -1; }
    if ((cmd == GETVAL || cmd == SETVAL || cmd == GETPID || cmd == GETNCNT || cmd == GETZCNT) &&
        (num < 0 || num >= z->nsem)) { mutex_lascia(&g_sysv_m); errno = EINVAL; return -1; }
    sysv_chiudi_insieme(z);
    switch (cmd) {
    case GETVAL:  r = z->s[num].val;  break;
    case GETPID:  r = z->s[num].pid;  break;
    case GETNCNT: r = z->s[num].ncnt; break;
    case GETZCNT: r = z->s[num].zcnt; break;
    case SETVAL:
        if (arg.val < 0 || arg.val > SEMVMX) { r = -1; errno = ERANGE; break; }
        z->s[num].val = arg.val; z->ctime_ = (long long)time(NULL);
        break;
    case GETALL:
        if (!arg.array) { r = -1; errno = EFAULT; break; }
        for (i = 0; i < z->nsem; i++) arg.array[i] = (unsigned short)z->s[i].val;
        break;
    case SETALL:
        if (!arg.array) { r = -1; errno = EFAULT; break; }
        for (i = 0; i < z->nsem; i++) {
            if (arg.array[i] > SEMVMX) { r = -1; errno = ERANGE; break; }
            z->s[i].val = arg.array[i];
        }
        z->ctime_ = (long long)time(NULL);
        break;
    case IPC_STAT:
        if (!arg.buf) { r = -1; errno = EFAULT; break; }
        memset(arg.buf, 0, sizeof(*arg.buf));
        arg.buf->sem_perm.__key = id; arg.buf->sem_perm.uid = arg.buf->sem_perm.cuid = z->cuid;
        arg.buf->sem_perm.gid = arg.buf->sem_perm.cgid = z->cgid;
        arg.buf->sem_perm.mode = (unsigned short)z->modo;
        arg.buf->sem_otime = z->otime; arg.buf->sem_ctime = z->ctime_;
        arg.buf->sem_nsems = (unsigned long)z->nsem;
        break;
    case IPC_SET:
        if (!arg.buf) { r = -1; errno = EFAULT; break; }
        z->modo = arg.buf->sem_perm.mode & 0777u; z->ctime_ = (long long)time(NULL);
        break;
    case IPC_RMID:
        z->rimosso = 1;
        break;
    default:
        r = -1; errno = EINVAL;
    }
    sysv_apri_insieme(z);
    if (cmd == SETVAL || cmd == SETALL || cmd == IPC_RMID) sysv_sveglia(z);
    if (cmd == IPC_RMID && r == 0) sysv_lascia(1, id);
    mutex_lascia(&g_sysv_m);
    return r;
}

/* =============================================================================
 * inotify (0.373, voce 85): the kernel's FD_INOTIFY, see lib/include/sys/inotify.h.
 * The descriptor is a kernel one: read, poll, close, dup, fork as any other.
 * ============================================================================= */
#define SYS_INOTIFY_CREA   289
#define SYS_INOTIFY_GUARDA 290
#define SYS_INOTIFY_TOGLI  291

int inotify_init1(int flag)
{
    if (flag & ~(0x800 /* IN_NONBLOCK */ | 0x80000 /* IN_CLOEXEC */)) { errno = EINVAL; return -1; }
    return (int)err_posix(_syscall1(SYS_INOTIFY_CREA, (uint32_t)flag));
}
int inotify_init(void) { return inotify_init1(0); }

int inotify_add_watch(int fd, const char *percorso, uint32_t mask)
{
    if (!percorso) { errno = EFAULT; return -1; }
    return (int)err_posix(_syscall3(SYS_INOTIFY_GUARDA, (uint32_t)fd, (uintptr_t)percorso, mask));
}

int inotify_rm_watch(int fd, int wd)
{
    return (int)err_posix(_syscall2(SYS_INOTIFY_TOGLI, (uint32_t)fd, (uint32_t)wd));
}

#endif /* !EXOS_LIBC_SO: i socket */

#ifndef EXOS_LIBC_SO
/* =============================================================================
 * For LLVM (16 October 2026, rustc for EX-OS): wait4, sessions, statvfs.
 * Static libc only, like iconv: ported software links libc.a, and the
 * floppy's libc.so has no room for what no EX-OS program calls.
 * ============================================================================= */
/* struct statvfs as include/sys/statvfs.h has it (libc.c does not include
 * the public headers: it defines what it needs itself). */
struct statvfs {
    unsigned long f_bsize, f_frsize, f_blocks, f_bfree, f_bavail;
    unsigned long f_files, f_ffree, f_favail, f_fsid, f_flag, f_namemax; /* f_flag = f_flags */
    int           __riserva[6];
};

int wait4(int pid, int *stato, int opzioni, struct rusage *uso)
{
    if (uso) memset(uso, 0, sizeof(*uso));
    return waitpid(pid, stato, opzioni);
}
int __exos_wait4_u(int pid, int *stato, int opzioni, struct rusage *uso)   /* D44 */
{
    if (uso) memset(uso, 0, sizeof(*uso));
    return __exos_waitpid_u(pid, stato, opzioni);
}

int setsid(void)        { return getpid(); }
int getsid(int pid)     { return pid == 0 ? getpid() : pid; }
int getpgid(int pid)    { return pid == 0 ? getpid() : pid; }   /* no groups: its own */
int getpgrp(void)       { return getpid(); }                    /* the same, POSIX form */
/* setpgid: every process already leads its own group, so making it so
 * (setpgid(0, 0), setpgid(pid, pid): what the openssl program's server mode
 * does) succeeds; joining another group cannot be done */
int setpgid(int pid, int pgid)
{
    int me = getpid();
    if (pid == 0) pid = me;
    if (pgid == 0) pgid = pid;
    if (pgid == pid) return 0;
    errno = EPERM;
    return -1;
}

/* ! NO SYSCALL TELLS THE PENDING SIGNALS, so sigpending says none (17
 * October 2026, libgit2's process.c, which only asks before a sigwait). */
/* sigpending (0.373): SYS_SEG_MASCHERA with SEG_MASCHERA_PENDENTI. Before
 * that kernel there was no way to know, and it said none, as until then. */
int sigpending(sigset_t *s)
{
    uint32_t m = 0;
    int32_t  r;

    if (!s) { errno = EFAULT; return -1; }
    r = _syscall3(SYS_SEG_MASCHERA, 0x100u /* SEG_MASCHERA_PENDENTI */, 0, (uintptr_t)&m);
    *s = r == 0 ? (sigset_t)m : 0;
    return 0;
}

/* sigwait and its family (kernel 0.279, SYS_SEG_ATTENDI; 25 October 2026,
 * MariaDB's signal thread): the signal is taken, not delivered — the caller
 * blocks it. ms 0xFFFFFFFF waits for ever. Returns the signal or -errno. */
static int seg_attendi(const sigset_t *s, unsigned int ms, siginfo_t *info)
{
    uint32_t m;
    int32_t  preso = 0, r;

    if (!s) return -EINVAL;
    m = (uint32_t)*s;
    {
        void *pf = punto_entra();       /* sigwait & co: points (0.349) */

        /* (0.388) with what the signal carries: si_code, si_pid, si_value */
        r = punto_eintr(_syscall3(pn(SYS_SEG_ATTENDI_INFO), (uintptr_t)&m, ms, (uintptr_t)info));
        if (r == -ENOSYS) {             /* an older kernel: the signal only */
            r = punto_eintr(_syscall3(pn(SYS_SEG_ATTENDI), (uintptr_t)&m, ms, (uintptr_t)&preso));
            if (r == 0) r = preso;
            if (r > 0 && info) {
                memset(info, 0, sizeof(*info));
                info->si_signo = r;
            }
        }
        punto_esci(pf);
    }
    return r;
}

int sigwait(const sigset_t *s, int *sig)
{
    int r = seg_attendi(s, 0xFFFFFFFFu, NULL);

    if (r < 0) return -r;           /* sigwait returns the error, not -1 */
    if (sig) *sig = r;
    return 0;
}

int sigtimedwait(const sigset_t *s, siginfo_t *info, const struct timespec *t)
{
    unsigned int ms = 0xFFFFFFFFu;
    int          r;

    if (t) {
        long long v = (long long)t->tv_sec * 1000 + t->tv_nsec / 1000000;
        ms = v <= 0 ? 0 : (v >= 0xFFFFFFFELL ? 0xFFFFFFFEu : (unsigned int)v);
    }
    r = seg_attendi(s, ms, info);
    if (r < 0) { errno = -r; return -1; }
    return r;
}

int sigwaitinfo(const sigset_t *s, siginfo_t *info)
{
    return sigtimedwait(s, info, NULL);
}

/* =============================================================================
 * sigqueue and the POSIX timers (kernel 0.388, D29: what HotSpot and JFR ask)
 *
 * The timer_t is the kernel's id. SIGEV_THREAD is the kernel's SIGEV_ATTESA:
 * a guard thread of the libc, every signal blocked, sleeps in TIMER_ATTENDI
 * and starts the function in a new thread at each expiry, as glibc does
 * (with the sigevent's attributes, detached). timer_delete waits for the
 * guard to end, so an id the kernel gives again never has two guards.
 * TIMER_ABSTIME becomes a distance here, on the timer's own clock.
 * ============================================================================= */
union sigval { int sival_int; void *sival_ptr; };
typedef struct {
    union sigval valore;
    int          segnale;
    int          notifica;
    union {
#if defined(__x86_64__)
        int      pad[12];
#else
        int      pad[13];
#endif
        int      tid;
        struct { void (*funzione)(union sigval); pthread_attr_t *attr; } filo;
    } u;
} SegEvento;                            /* ! = struct sigevent of libc.h */
typedef struct { struct timespec it_interval, it_value; } TempiTimer;  /* = struct itimerspec */
/* ! DUPLICATED FROM kernel/include/syscall.h: keep identical */
typedef struct {
    int32_t  orologio, notifica, sig;
    uint32_t tid;
    uint64_t valore;
    int32_t  id, superi;
    long long val_s, val_ns, int_s, int_ns;
    long long vec_val_s, vec_val_ns, vec_int_s, vec_int_ns;
} TimerChiesta;
#define TIMER_CREA      0
#define TIMER_IMPOSTA   1
#define TIMER_LEGGI     2
#define TIMER_SUPERI    3
#define TIMER_CANCELLA  4
#define TIMER_ATTENDI   5
#define SIGEV_ATTESA_   0x100

int sigqueue(int pid, int sig, const union sigval valore)
{
    SegCoda c;
    int32_t r;

    if (pid <= 0) { errno = (pid == 0 || pid == -1) ? EPERM : ESRCH; return -1; }
    memset(&c, 0, sizeof(c));
    c.codice = -1;                              /* SI_QUEUE */
    memcpy(&c.valore, &valore, sizeof(valore));
    r = _syscall3(SYS_SEG_CODA, (uint32_t)pid, (uint32_t)sig, (uintptr_t)&c);
    if (r < 0) { errno = -r; return -1; }       /* ENOSYS: a kernel before 0.388 */
    return 0;
}

/* the guards of SIGEV_THREAD timers, by id: a table that grows */
typedef struct {
    int             id;
    pthread_t       custode;
    void          (*funzione)(union sigval);
    union sigval    valore;
    pthread_attr_t  attr;
    int             ha_attr;
} TimerFilo;
static TimerFilo     **g_tf;
static int             g_tf_posti;
static pthread_mutex_t g_tf_m;

typedef struct { void (*funzione)(union sigval); union sigval valore; } TimerLancio;

static void *timer_lancia(void *a)
{
    TimerLancio l = *(TimerLancio *)a;

    free(a);
    l.funzione(l.valore);
    return NULL;
}

static void *timer_custode(void *a)
{
    TimerFilo *t = (TimerFilo *)a;
    sigset_t   tutti = ~(sigset_t)0;

    pthread_sigmask(SIG_SETMASK, &tutti, NULL);
    for (;;) {
        int32_t         n = _syscall3(SYS_TIMER, TIMER_ATTENDI, (uint32_t)t->id, 0);
        pthread_attr_t  at;
        pthread_t       th;
        TimerLancio    *l;

        if (n == -EINTR) continue;
        if (n < 0) break;                       /* deleted */
        l = (TimerLancio *)malloc(sizeof(*l));
        if (!l) continue;
        l->funzione = t->funzione;
        l->valore   = t->valore;
        if (t->ha_attr) at = t->attr; else pthread_attr_init(&at);
        pthread_attr_setdetachstate(&at, 1 /* PTHREAD_CREATE_DETACHED */);
        if (pthread_create(&th, &at, timer_lancia, l) != 0) free(l);
    }
    return NULL;
}

static int timer_tf_metti(TimerFilo *t)
{
    int i;

    pthread_mutex_lock(&g_tf_m);
    for (i = 0; i < g_tf_posti && g_tf[i]; i++) { }
    if (i == g_tf_posti) {
        int         n = g_tf_posti ? g_tf_posti * 2 : 8;
        TimerFilo **v = (TimerFilo **)realloc(g_tf, (size_t)n * sizeof(*v));

        if (!v) { pthread_mutex_unlock(&g_tf_m); return -1; }
        memset(v + g_tf_posti, 0, (size_t)(n - g_tf_posti) * sizeof(*v));
        g_tf = v;
        g_tf_posti = n;
    }
    g_tf[i] = t;
    pthread_mutex_unlock(&g_tf_m);
    return 0;
}

static TimerFilo *timer_tf_togli(int id)
{
    TimerFilo *t = NULL;
    int        i;

    pthread_mutex_lock(&g_tf_m);
    for (i = 0; i < g_tf_posti; i++)
        if (g_tf[i] && g_tf[i]->id == id) { t = g_tf[i]; g_tf[i] = NULL; break; }
    pthread_mutex_unlock(&g_tf_m);
    return t;
}

int timer_create(int orologio, void *ev_, void **tm)
{
    const SegEvento *ev = (const SegEvento *)ev_;
    TimerChiesta     c;
    TimerFilo       *tf = NULL;
    int32_t          r;

    if (!tm) { errno = EINVAL; return -1; }
    memset(&c, 0, sizeof(c));
    c.orologio = orologio;
    if (!ev) {                                  /* SIGALRM with the id, as Linux */
        c.notifica = 0;
        c.sig      = SIGALRM;
        c.superi   = 1;
    } else {
        memcpy(&c.valore, &ev->valore, sizeof(ev->valore));
        c.sig = ev->segnale;
        switch (ev->notifica) {
        case 0: case 1: c.notifica = ev->notifica; break;      /* SIGEV_SIGNAL, SIGEV_NONE */
        case 4: c.notifica = 4; c.tid = (uint32_t)ev->u.tid; break;   /* SIGEV_THREAD_ID */
        case 2:                                                /* SIGEV_THREAD */
            if (!ev->u.filo.funzione) { errno = EINVAL; return -1; }
            c.notifica = SIGEV_ATTESA_;
            tf = (TimerFilo *)calloc(1, sizeof(*tf));
            if (!tf) { errno = EAGAIN; return -1; }
            tf->funzione = ev->u.filo.funzione;
            tf->valore   = ev->valore;
            if (ev->u.filo.attr) { tf->attr = *ev->u.filo.attr; tf->ha_attr = 1; }
            break;
        default:
            errno = EINVAL;
            return -1;
        }
    }
    r = _syscall3(SYS_TIMER, TIMER_CREA, 0, (uintptr_t)&c);
    if (r < 0) { free(tf); errno = -r; return -1; }
    if (tf) {
        tf->id = c.id;
        if (timer_tf_metti(tf) != 0 || pthread_create(&tf->custode, NULL, timer_custode, tf) != 0) {
            timer_tf_togli(c.id);
            _syscall3(SYS_TIMER, TIMER_CANCELLA, (uint32_t)c.id, 0);
            free(tf);
            errno = EAGAIN;
            return -1;
        }
    }
    *tm = (void *)(uintptr_t)(uint32_t)c.id;
    return 0;
}

static int timer_ns_buono(const struct timespec *t)
{
    return t->tv_sec >= 0 && t->tv_nsec >= 0 && t->tv_nsec < 1000000000L;
}

int timer_settime(void *tm, int flag, const void *nuovo_, void *vecchio_)
{
    const TempiTimer *nuovo = (const TempiTimer *)nuovo_;
    TempiTimer       *vecchio = (TempiTimer *)vecchio_;
    uint32_t          id = (uint32_t)(uintptr_t)tm;
    TimerChiesta      c;
    struct timespec   v;
    int32_t           r;

    if (!nuovo || !timer_ns_buono(&nuovo->it_value) || !timer_ns_buono(&nuovo->it_interval)) {
        errno = EINVAL;
        return -1;
    }
    memset(&c, 0, sizeof(c));
    v = nuovo->it_value;
    if ((flag & 1 /* TIMER_ABSTIME */) && (v.tv_sec || v.tv_nsec)) {
        struct timespec ora;

        r = _syscall3(SYS_TIMER, TIMER_LEGGI, id, (uintptr_t)&c);
        if (r < 0) { errno = -r; return -1; }
        if (clock_gettime(c.orologio, &ora) != 0) return -1;
        v.tv_sec  -= ora.tv_sec;
        v.tv_nsec -= ora.tv_nsec;
        if (v.tv_nsec < 0) { v.tv_nsec += 1000000000L; v.tv_sec--; }
        if (v.tv_sec < 0 || (v.tv_sec == 0 && v.tv_nsec == 0)) { v.tv_sec = 0; v.tv_nsec = 1; }   /* past: at once */
        memset(&c, 0, sizeof(c));
    }
    c.val_s  = v.tv_sec;   c.val_ns = v.tv_nsec;
    c.int_s  = nuovo->it_interval.tv_sec;
    c.int_ns = nuovo->it_interval.tv_nsec;
    r = _syscall3(SYS_TIMER, TIMER_IMPOSTA, id, (uintptr_t)&c);
    if (r < 0) { errno = -r; return -1; }
    if (vecchio) {
        vecchio->it_value.tv_sec     = (time_t)c.vec_val_s;
        vecchio->it_value.tv_nsec    = (long)c.vec_val_ns;
        vecchio->it_interval.tv_sec  = (time_t)c.vec_int_s;
        vecchio->it_interval.tv_nsec = (long)c.vec_int_ns;
    }
    return 0;
}

int timer_gettime(void *tm, void *ora_)
{
    TempiTimer  *ora = (TempiTimer *)ora_;
    TimerChiesta c;
    int32_t      r;

    if (!ora) { errno = EFAULT; return -1; }
    memset(&c, 0, sizeof(c));
    r = _syscall3(SYS_TIMER, TIMER_LEGGI, (uint32_t)(uintptr_t)tm, (uintptr_t)&c);
    if (r < 0) { errno = -r; return -1; }
    ora->it_value.tv_sec     = (time_t)c.val_s;
    ora->it_value.tv_nsec    = (long)c.val_ns;
    ora->it_interval.tv_sec  = (time_t)c.int_s;
    ora->it_interval.tv_nsec = (long)c.int_ns;
    return 0;
}

int timer_getoverrun(void *tm)
{
    TimerChiesta c;
    int32_t      r;

    memset(&c, 0, sizeof(c));
    r = _syscall3(SYS_TIMER, TIMER_SUPERI, (uint32_t)(uintptr_t)tm, (uintptr_t)&c);
    if (r < 0) { errno = -r; return -1; }
    return c.superi;
}

int timer_delete(void *tm)
{
    uint32_t   id = (uint32_t)(uintptr_t)tm;
    TimerFilo *tf = timer_tf_togli((int)id);
    int32_t    r  = _syscall3(SYS_TIMER, TIMER_CANCELLA, id, 0);

    if (tf) {                       /* its guard wakes with EINVAL and ends */
        if (!pthread_equal(tf->custode, pthread_self())) pthread_join(tf->custode, NULL);
        else pthread_detach(tf->custode);
        free(tf);
    }
    if (r < 0) { errno = -r; return -1; }
    return 0;
}

/* sigsuspend: always -1 with EINTR, after the handler of the signal that
 * woke it has run (with the old mask back) */
int sigsuspend(const sigset_t *maschera)
{
    uint32_t m;
    int32_t  r;

    if (!maschera) { errno = EFAULT; return -1; }
    m = (uint32_t)*maschera;
    {
        void *pf = punto_entra();       /* a cancellation point (0.349) */

        r = punto_eintr(_syscall1(pn(SYS_SEG_SOSPENDI), (uintptr_t)&m));
        punto_esci(pf);
    }
    errno = r < 0 ? -r : EINTR;
    return -1;
}

/* pause (0.317): sleep until a signal is delivered -- sigsuspend with the mask
 * the thread already has. Always -1 with EINTR, as POSIX. */
int pause(void)
{
    sigset_t ora;

    if (sigprocmask(SIG_BLOCK, NULL, &ora) < 0) return -1;
    return sigsuspend(&ora);
}

/* =============================================================================
 * statvfs, fstatvfs: the room of the volume (voce 131, 26/11/2026)
 * ! UNTIL HERE EVERY COUNT WAS ZERO: the struct had only the block size.
 * Firefox's QuotaManager reads the free space and gives each site a share of
 * it: zero, and localStorage and indexedDB said QuotaExceededError - the
 * Firefox account's login said "local storage or cookies are still
 * disabled". SYS_STATFS (kernel 0.372) gives the volume's real counts.
 * ============================================================================= */
#define SYS_STATFS 284
#define VFS_SPAZIO_TIPO 0x53505A02u     /* kernel 0.373: tipo filled in too */
typedef struct {                        /* VfsSpazio, kernel/include/vfs.h */
    uint32_t dim_blocco, blocchi, liberi, disponibili, inode, inode_liberi,
             sola_lettura, nome_max;
    uint32_t tipo;                      /* Linux's f_type; 0 from a 0.372 kernel */
} StatfsK;

#define VFS_SPAZIO_LINUX 0x53505A03u    /* kernel 0.395: Linux's struct (D57) */
/* Linux's struct statfs (x86_64) / statfs64 (i386, packed at 4), as the
 * kernel writes it with VFS_SPAZIO_LINUX - and as a seccomp broker does */
#if defined(__x86_64__)
typedef struct {
    long          f_type, f_bsize;
    unsigned long f_blocks, f_bfree, f_bavail, f_files, f_ffree;
    int           f_fsid[2];
    long          f_namelen, f_frsize, f_flags, f_spare[4];
} StatfsL;
#else
typedef struct __attribute__((packed, aligned(4))) {
    uint32_t f_type, f_bsize;
    uint64_t f_blocks, f_bfree, f_bavail, f_files, f_ffree;
    int32_t  f_fsid[2];
    uint32_t f_namelen, f_frsize, f_flags, f_spare[4];
} StatfsL;
#endif
_Static_assert(sizeof(StatfsL) == (sizeof(long) == 8 ? 120 : 84), "Linux's statfs");

/* ! k.tipo stays 0 with a kernel of 0.372: it does not know the fourth
 * argument and writes the struct without the field.
 * (0.395) Linux's struct first; a kernel that does not know the tag writes
 * VfsSpazio without tipo (0.372) or with it: the tag is the only way to
 * tell, so the old call follows only an error, and a reply in the old
 * shape is told by the kernel's version through the old tag. */
static int statfs_k(const char *percorso, int fd, StatfsK *k)
{
    static int linux_no;                /* 1: the kernel is before 0.395 */
    StatfsL    l;
    int32_t    r;

    memset(k, 0, sizeof(*k));
    if (!linux_no) {
        memset(&l, 0, sizeof(l));
        l.f_spare[3] = 0x5A5A5A5A;      /* untouched by an old kernel's 36 bytes */
        r = _syscall4(SYS_STATFS, (uintptr_t)percorso, (uint32_t)fd, (uintptr_t)&l,
                      VFS_SPAZIO_LINUX);
        if (r < 0) return r;
        if (l.f_spare[3] == 0 && (l.f_flags & 0x20)) {     /* ST_VALID: the new shape */
            if (l.f_blocks > 0xFFFFFFFFu || l.f_files > 0xFFFFFFFFu) return -EOVERFLOW;
            k->dim_blocco   = (uint32_t)l.f_bsize;
            k->blocchi      = (uint32_t)l.f_blocks;
            k->liberi       = (uint32_t)l.f_bfree;
            k->disponibili  = (uint32_t)l.f_bavail;
            k->inode        = (uint32_t)l.f_files;
            k->inode_liberi = (uint32_t)l.f_ffree;
            k->sola_lettura = (uint32_t)(l.f_flags & 1);
            k->nome_max     = (uint32_t)l.f_namelen;
            k->tipo         = (uint32_t)l.f_type;
            return 0;
        }
        linux_no = 1;                   /* it wrote VfsSpazio: ask the old way */
        memset(k, 0, sizeof(*k));
    }
    return _syscall4(SYS_STATFS, (uintptr_t)percorso, (uint32_t)fd, (uintptr_t)k,
                     VFS_SPAZIO_TIPO);
}

static int statvfs_da(const char *percorso, int fd, struct statvfs *v)
{
    StatfsK k;
    int32_t r = statfs_k(percorso, fd, &k);

    if (r == -ENOSYS) {
        /* a kernel before 0.372 (netupdate puts the libc in at once, the
         * kernel at the reboot): what this said before, no new failure */
        struct stat st;

        if ((percorso ? stat(percorso, &st) : fstat(fd, &st)) < 0) return -1;
        memset(v, 0, sizeof(*v));
        v->f_bsize = v->f_frsize = 4096; v->f_flag = 0x1000u; v->f_namemax = 255;
        return 0;
    }
    if (r < 0) { errno = -r; return -1; }
    memset(v, 0, sizeof(*v));
    v->f_bsize   = k.dim_blocco;
    v->f_frsize  = k.dim_blocco;
    v->f_blocks  = k.blocchi;
    v->f_bfree   = k.liberi;
    v->f_bavail  = k.disponibili;
    v->f_files   = k.inode;
    v->f_ffree   = k.inode_liberi;
    v->f_favail  = k.inode_liberi;
    v->f_flag    = 0x1000u | (k.sola_lettura ? 1u : 0u);   /* MNT_LOCAL, ST_RDONLY */
    v->f_namemax = k.nome_max;
    return 0;
}

int statvfs(const char *percorso, struct statvfs *v)
{
    if (!percorso || !v) { errno = EFAULT; return -1; }
    return statvfs_da(percorso, -1, v);
}

int fstatvfs(int fd, struct statvfs *v)
{
    if (!v) { errno = EFAULT; return -1; }
    return statvfs_da(NULL, fd, v);
}

/* -----------------------------------------------------------------------------
 * statfs, fstatfs: Linux's form, with f_type (voce 103, 27/11/2026: Gecko 161
 * checks with it that a font file is not on tmpfs, /proc or sysfs). The
 * layout of <sys/vfs.h>. From a 0.372 kernel f_type is 0 ("unknown"), and the
 * rest the same as statvfs.
 * ----------------------------------------------------------------------------- */
struct statfs {
    long          f_type, f_bsize;
    unsigned long f_blocks, f_bfree, f_bavail, f_files, f_ffree;
    struct { int __val[2]; } f_fsid;
    long          f_namelen, f_frsize, f_flags, f_spare[4];
};

static int statfs_da(const char *percorso, int fd, struct statfs *v)
{
    StatfsK k;
    int32_t r = statfs_k(percorso, fd, &k);

    if (r == -ENOSYS) {                 /* a kernel before 0.372: as statvfs did */
        struct stat st;

        if ((percorso ? stat(percorso, &st) : fstat(fd, &st)) < 0) return -1;
        memset(v, 0, sizeof(*v));
        v->f_bsize = v->f_frsize = 4096; v->f_namelen = 255;
        return 0;
    }
    if (r < 0) { errno = -r; return -1; }
    memset(v, 0, sizeof(*v));
    v->f_type    = (long)k.tipo;
    v->f_bsize   = (long)k.dim_blocco;
    v->f_frsize  = (long)k.dim_blocco;
    v->f_blocks  = k.blocchi;
    v->f_bfree   = k.liberi;
    v->f_bavail  = k.disponibili;
    v->f_files   = k.inode;
    v->f_ffree   = k.inode_liberi;
    v->f_namelen = (long)k.nome_max;
    v->f_flags   = k.sola_lettura ? 1 : 0;    /* ST_RDONLY */
    return 0;
}

int statfs(const char *percorso, struct statfs *v)
{
    if (!percorso || !v) { errno = EFAULT; return -1; }
    return statfs_da(percorso, -1, v);
}

int fstatfs(int fd, struct statfs *v)
{
    if (!v) { errno = EFAULT; return -1; }
    return statfs_da(NULL, fd, v);
}

/* -----------------------------------------------------------------------------
 * The *64 functions (25 October 2026, MariaDB at 32 bit): what lseek, pread,
 * pwrite, ftruncate, truncate, fseeko, ftello, mmap, stat, lstat and fstat
 * are in a program compiled with _FILE_OFFSET_BITS=64 (EXOS_LFS in libc.h).
 * ! THE KERNEL KEEPS 2 GB PER FILE (32-bit positions in the VFS, on both
 * architectures): a position it cannot hold is refused here, never cut. A
 * read there finds the end of the file (no file is that long), a write or
 * a size there is EFBIG, a seek EOVERFLOW (POSIX's answer when the result
 * does not fit; here it is the kernel that does not fit it). At 64 bit a
 * long holds anything the kernel can answer and nothing is refused here.
 * ----------------------------------------------------------------------------- */
#define POS_MAX64   2147483647LL        /* what the kernel's int32 holds */

static int pos_va(off64_t pos)
{
    return pos >= 0 && pos <= POS_MAX64;
}

off64_t lseek64(int fd, off64_t off, int da)
{
    if (off > POS_MAX64 || off < -POS_MAX64) { errno = EOVERFLOW; return -1; }
    return lseek(fd, (long)off, da);
}

ssize_t pread64(int fd, void *buf, size_t n, off64_t pos)
{
    if (pos < 0) { errno = EINVAL; return -1; }
    if (!pos_va(pos)) return 0;
    if ((off64_t)n > POS_MAX64 - pos) n = (size_t)(POS_MAX64 - pos);
    return pread(fd, buf, n, (long)pos);
}

ssize_t pwrite64(int fd, const void *buf, size_t n, off64_t pos)
{
    if (pos < 0) { errno = EINVAL; return -1; }
    if (!pos_va(pos) || (off64_t)n > POS_MAX64 - pos) { errno = EFBIG; return -1; }
    return pwrite(fd, buf, n, (long)pos);
}

int ftruncate64(int fd, off64_t lung)
{
    if (lung < 0) { errno = EINVAL; return -1; }
    if (!pos_va(lung)) { errno = EFBIG; return -1; }
    return ftruncate(fd, (off_t)lung);
}

int truncate64(const char *path, off64_t lung)
{
    if (lung < 0) { errno = EINVAL; return -1; }
    if (!pos_va(lung)) { errno = EFBIG; return -1; }
    return truncate(path, (unsigned int)lung);
}

off64_t ftello64(FILE *f)
{
    return (off64_t)ftell(f);
}

int fseeko64(FILE *f, off64_t off, int da)
{
    if (off > POS_MAX64 || off < -POS_MAX64) { errno = EOVERFLOW; return -1; }
    return fseek(f, (long)off, da);
}

void *mmap64(void *addr, size_t lung, int prot, int flags, int fd, off64_t off)
{
    if (off < 0 || (fd >= 0 && !(flags & MAP_ANONYMOUS) && !pos_va(off))) {
        errno = EINVAL;
        return MAP_FAILED;
    }
    return mmap(addr, lung, prot, flags, fd, (long)off);
}

static void stat_a_64(const struct stat *s, struct stat64 *d)
{
    d->st_dev     = s->st_dev;
    d->st_ino     = s->st_ino;
    d->st_mode    = s->st_mode;
    d->st_nlink   = s->st_nlink;
    d->st_uid     = s->st_uid;
    d->st_gid     = s->st_gid;
    d->st_size    = (off64_t)s->st_size;
    d->st_blksize = s->st_blksize;
    d->st_blocks  = s->st_blocks;
    d->st_atime   = s->st_atime;
    d->st_mtime   = s->st_mtime;
    d->st_ctime   = s->st_ctime;
    d->st_rdev    = s->st_rdev;
    d->st_atim    = s->st_atim;
    d->st_mtim    = s->st_mtim;
    d->st_ctim    = s->st_ctim;
}

int stat64(const char *path, struct stat64 *st)
{
    struct stat s;
    int r = st ? stat_kernel(-100, path, st, 0, sizeof(*st)) : -38;    /* 0.395 */
    if (r != -38) {
        if (r < 0) { errno = -r; return -1; }
        return 0;
    }
    if (stat(path, &s) < 0) return -1;
    stat_a_64(&s, st);
    return 0;
}

int lstat64(const char *path, struct stat64 *st)
{
    struct stat s;
    int r = st ? stat_kernel(-100, path, st, 0x100, sizeof(*st)) : -38;  /* 0.395 */
    if (r != -38) {
        if (r < 0) { errno = -r; return -1; }
        return 0;
    }
    if (lstat(path, &s) < 0) return -1;
    stat_a_64(&s, st);
    return 0;
}

int fstat64(int fd, struct stat64 *st)
{
    struct stat s;
    /* a kernel descriptor straight (0.395); sockets, shm and errors the old way */
    if (st && !E_PRESA(fd) && stat_kernel(fd, "", st, 0x1000, sizeof(*st)) == 0) return 0;
    if (fstat(fd, &s) < 0) return -1;
    stat_a_64(&s, st);
    return 0;
}

#include "libc_getopt.c"     /* getopt, getopt_long: static libc only */
#include "libc_iconv.c"      /* iconv: for ported software, static libc only */
#include "libc_glob.c"       /* fnmatch, glob: for ported software, static libc only */
#include "libc_wordexp.c"    /* wordexp, wordfree (FileZilla), after glob */
#include "libc_regex.c"      /* regcomp, regexec: for ported software, static libc only */

/* strndup, asprintf, vasprintf, bzero (5 November 2026, Valkey): POSIX 2008
 * and the BSD/GNU names every Unix has; for ported software. */
char *strndup(const char *s, size_t n)
{
    size_t l = 0;
    char  *d;

    while (l < n && s[l]) l++;
    d = (char *)malloc(l + 1);
    if (!d) return NULL;
    memcpy(d, s, l);
    d[l] = '\0';
    return d;
}

int vasprintf(char **out, const char *fmt, __builtin_va_list ap)
{
    __builtin_va_list a2;
    int  n;
    char *b;

    __builtin_va_copy(a2, ap);
    n = vsnprintf(NULL, 0, fmt, a2);
    __builtin_va_end(a2);
    if (n < 0) { *out = NULL; return -1; }
    b = (char *)malloc((size_t)n + 1);
    if (!b) { *out = NULL; return -1; }
    vsnprintf(b, (size_t)n + 1, fmt, ap);
    *out = b;
    return n;
}

/* dprintf, vdprintf (POSIX 2008; 2/12/2026, util-linux's libuuid): printf
 * straight to a descriptor, no FILE in between. A short text is made on the
 * stack - util-linux calls it from signal handlers, where malloc is not
 * safe - a longer one with vasprintf. Every byte written, or -1. */
int vdprintf(int fd, const char *fmt, __builtin_va_list ap)
{
    char              corto[512], *b = corto;
    __builtin_va_list a2;
    int               n;
    size_t            fatti = 0;

    __builtin_va_copy(a2, ap);
    n = vsnprintf(corto, sizeof(corto), fmt, a2);
    __builtin_va_end(a2);
    if (n < 0) return -1;
    if ((size_t)n >= sizeof(corto) && vasprintf(&b, fmt, ap) < 0) return -1;
    while (fatti < (size_t)n) {
        ssize_t w = write(fd, b + fatti, (size_t)n - fatti);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) { if (b != corto) free(b); return -1; }
        fatti += (size_t)w;
    }
    if (b != corto) free(b);
    return n;
}

int dprintf(int fd, const char *fmt, ...)
{
    __builtin_va_list ap;
    int n;

    __builtin_va_start(ap, fmt);
    n = vdprintf(fd, fmt, ap);
    __builtin_va_end(ap);
    return n;
}

int asprintf(char **out, const char *fmt, ...)
{
    __builtin_va_list ap;
    int n;

    __builtin_va_start(ap, fmt);
    n = vasprintf(out, fmt, ap);
    __builtin_va_end(ap);
    return n;
}

void bzero(void *p, size_t n) { memset(p, 0, n); }

/* explicit_bzero (27/11/2026, Botan in Thunderbird): a clear the compiler
 * cannot drop as a dead store - keys and passwords leave no copy behind.
 * The asm says the memory is read after the memset. */
void explicit_bzero(void *p, size_t n)
{
    memset(p, 0, n);
    __asm__ __volatile__("" : : "r"(p) : "memory");
}

/* =============================================================================
 * clock_nanosleep, strerror_l (19 November 2026, voce 105: VLC's POSIX
 * threads, src/posix/thread.c and error.c)
 * ============================================================================= */
#define TIMER_ABSTIME_ 1

/* ! IT RETURNS THE ERROR, NOT -1 AND errno (POSIX), and an absolute time is
 * waited for on its own clock, the realtime one too: slices of nanosleep
 * until the clock says it is there - a sleep cut short by a signal is EINTR,
 * one that ends early is slept again. */
int clock_nanosleep(int orologio, int flag, const struct timespec *req, struct timespec *rem)
{
    struct timespec ora;

    if (req == NULL || req->tv_nsec < 0 || req->tv_nsec >= 1000000000L) return EINVAL;
    if (orologio == 2 || orologio == 3) return 95;  /* ENOTSUP: CPU time is not a sleep */
    if (clock_gettime(orologio, &ora) != 0) return EINVAL;
    if (!(flag & TIMER_ABSTIME_))
        return nanosleep(req, rem) == 0 ? 0 : errno;
    for (;;) {
        struct timespec resta;
        long long       s;
        long            ns;

        if (clock_gettime(orologio, &ora) != 0) return EINVAL;
        s  = (long long)req->tv_sec - (long long)ora.tv_sec;
        ns = req->tv_nsec - ora.tv_nsec;
        if (ns < 0) { ns += 1000000000L; s--; }
        if (s < 0 || (s == 0 && ns == 0)) return 0;
        resta.tv_sec  = (time_t)s;
        resta.tv_nsec = ns;
        if (nanosleep(&resta, NULL) != 0 && errno == EINTR) return EINTR;
    }
}

/* One language of messages, whatever the locale: the same text as strerror */
char *strerror_l(int err, void *locale)
{
    (void)locale;
    return strerror(err);
}

/* =============================================================================
 * posix_spawn (19 November 2026, voce 105) - <spawn.h>
 *
 * ! fork, THE ACTIONS IN THE CHILD, execve: the way POSIX describes it, now
 * that the kernel closes FD_CLOEXEC at exec (0.349) - before, the child got
 * the parent's every descriptor and the pipes never saw their end. The
 * native spawn() is another thing (the kernel builds the process, a few
 * fixed redirections) and stays as it is.
 *
 * ! THE ERROR OF exec COMES BACK THROUGH A PIPE WITH O_CLOEXEC: a good exec
 * closes it and the parent reads 0 bytes, a failed one writes errno there.
 * So posix_spawn("/no/such") says ENOENT, as glibc, and no child is left.
 *
 * ! THE ACTIONS ARE A LIST THAT GROWS (no fixed number), in the order given.
 * The structures repeat lib/include/spawn.h, as everything in this file.
 * ============================================================================= */
typedef struct {
    int   tipo;                 /* 1 open, 2 close, 3 dup2, 4 chdir */
    int   fd, fd2, flag;
    unsigned int modo;
    char *percorso;
} AzioneSp;

typedef struct {
    int       n, posti;
    AzioneSp *v;
} AzioniSp;

typedef struct {
    short    flag;
    int      gruppo;
    sigset_t predefiniti, maschera;
    int      politica;
    int      priorita;
} AttrSp;

#define SP_RESETIDS      0x01
#define SP_SETPGROUP     0x02
#define SP_SETSIGDEF     0x04
#define SP_SETSIGMASK    0x08
#define SP_SETSCHEDPARAM 0x10
#define SP_SETSCHEDULER  0x20
#define SP_USEVFORK      0x40
#define SP_SETSID        0x80
#define SP_TUTTI         0xFF

int posix_spawn_file_actions_init(AzioniSp *a)
{
    if (!a) return EINVAL;
    a->n = 0; a->posti = 0; a->v = NULL;
    return 0;
}

int posix_spawn_file_actions_destroy(AzioniSp *a)
{
    int i;

    if (!a) return EINVAL;
    for (i = 0; i < a->n; i++) free(a->v[i].percorso);
    free(a->v);
    a->n = 0; a->posti = 0; a->v = NULL;
    return 0;
}

static AzioneSp *sp_nuova(AzioniSp *a, int tipo)
{
    if (a->n == a->posti) {
        int       posti = a->posti ? a->posti * 2 : 8;
        AzioneSp *v     = (AzioneSp *)realloc(a->v, (size_t)posti * sizeof(AzioneSp));

        if (!v) return NULL;
        a->v = v; a->posti = posti;
    }
    memset(&a->v[a->n], 0, sizeof(AzioneSp));
    a->v[a->n].tipo = tipo;
    return &a->v[a->n++];
}

int posix_spawn_file_actions_addopen(AzioniSp *a, int fd, const char *percorso,
                                     int flag, unsigned int modo)
{
    AzioneSp *z;
    char     *c;

    if (!a || !percorso) return EINVAL;
    if (fd < 0) return EBADF;
    c = strdup(percorso);
    if (!c) return ENOMEM;
    z = sp_nuova(a, 1);
    if (!z) { free(c); return ENOMEM; }
    z->fd = fd; z->flag = flag; z->modo = modo; z->percorso = c;
    return 0;
}

int posix_spawn_file_actions_addclose(AzioniSp *a, int fd)
{
    AzioneSp *z;

    if (!a) return EINVAL;
    if (fd < 0) return EBADF;
    z = sp_nuova(a, 2);
    if (!z) return ENOMEM;
    z->fd = fd;
    return 0;
}

int posix_spawn_file_actions_adddup2(AzioniSp *a, int fd, int nuovo)
{
    AzioneSp *z;

    if (!a) return EINVAL;
    if (fd < 0 || nuovo < 0) return EBADF;
    z = sp_nuova(a, 3);
    if (!z) return ENOMEM;
    z->fd = fd; z->fd2 = nuovo;
    return 0;
}

int posix_spawn_file_actions_addchdir_np(AzioniSp *a, const char *percorso)
{
    AzioneSp *z;
    char     *c;

    if (!a || !percorso) return EINVAL;
    c = strdup(percorso);
    if (!c) return ENOMEM;
    z = sp_nuova(a, 4);
    if (!z) { free(c); return ENOMEM; }
    z->percorso = c;
    return 0;
}

int posix_spawnattr_init(AttrSp *a)
{
    if (!a) return EINVAL;
    memset(a, 0, sizeof(*a));
    return 0;
}
int posix_spawnattr_destroy(AttrSp *a) { return a ? 0 : EINVAL; }
int posix_spawnattr_setflags(AttrSp *a, short f)
{
    if (!a || (f & ~SP_TUTTI)) return EINVAL;
    a->flag = f;
    return 0;
}
int posix_spawnattr_getflags(const AttrSp *a, short *f)
{ if (!a || !f) return EINVAL; *f = a->flag; return 0; }
int posix_spawnattr_setpgroup(AttrSp *a, int g)
{ if (!a) return EINVAL; a->gruppo = g; return 0; }
int posix_spawnattr_getpgroup(const AttrSp *a, int *g)
{ if (!a || !g) return EINVAL; *g = a->gruppo; return 0; }
int posix_spawnattr_setsigdefault(AttrSp *a, const sigset_t *s)
{ if (!a || !s) return EINVAL; a->predefiniti = *s; return 0; }
int posix_spawnattr_getsigdefault(const AttrSp *a, sigset_t *s)
{ if (!a || !s) return EINVAL; *s = a->predefiniti; return 0; }
int posix_spawnattr_setsigmask(AttrSp *a, const sigset_t *s)
{ if (!a || !s) return EINVAL; a->maschera = *s; return 0; }
int posix_spawnattr_getsigmask(const AttrSp *a, sigset_t *s)
{ if (!a || !s) return EINVAL; *s = a->maschera; return 0; }
/* One scheduling policy, SCHED_OTHER with priority 0 (lib/include/sched.h) */
int posix_spawnattr_setschedpolicy(AttrSp *a, int p)
{ if (!a || p != 0) return EINVAL; a->politica = p; return 0; }
int posix_spawnattr_getschedpolicy(const AttrSp *a, int *p)
{ if (!a || !p) return EINVAL; *p = a->politica; return 0; }
struct sched_param_sp { int pr; };     /* struct sched_param of sched.h */
int posix_spawnattr_setschedparam(AttrSp *a, const struct sched_param_sp *q)
{ if (!a || !q || q->pr != 0) return EINVAL; a->priorita = q->pr; return 0; }
int posix_spawnattr_getschedparam(const AttrSp *a, struct sched_param_sp *q)
{ if (!a || !q) return EINVAL; q->pr = a->priorita; return 0; }

/* In the child: the attributes, then the actions in order. 0 or errno. */
static int sp_prepara(const AzioniSp *az, const AttrSp *at)
{
    int i;

    if (at) {
        if (at->flag & SP_SETSIGDEF)
            for (i = 1; i < SIG_MAX; i++)
                if ((at->predefiniti >> i) & 1u) signal(i, SIG_DFL);
        if ((at->flag & SP_SETSID) && setsid() < 0) return errno;
        if ((at->flag & SP_SETPGROUP) && setpgid(0, at->gruppo) < 0) return errno;
        if (at->flag & SP_RESETIDS) {
            if (setgid((unsigned int)getgid()) < 0) return errno;
            if (setuid((unsigned int)getuid()) < 0) return errno;
        }
        if ((at->flag & SP_SETSIGMASK) && sigprocmask(2 /* SIG_SETMASK */, &at->maschera, NULL) < 0)
            return errno;
    }
    for (i = 0; az && i < az->n; i++) {
        const AzioneSp *z = &az->v[i];

        switch (z->tipo) {
        case 1: {
            int f = open(z->percorso, z->flag, z->modo);

            if (f < 0) return errno;
            if (f != z->fd) {
                if (dup2(f, z->fd) < 0) { int e = errno; close(f); return e; }
                close(f);
            }
            break;
        }
        case 2:
            if (close(z->fd) < 0 && errno == EBADF) return EBADF;
            break;
        case 3:
            /* POSIX: dup2 onto itself clears FD_CLOEXEC, so it is inherited */
            if (z->fd == z->fd2) {
                if (fcntl(z->fd, 2 /* F_SETFD */, 0) < 0) return errno;
            } else if (dup2(z->fd, z->fd2) < 0) {
                return errno;
            }
            break;
        case 4:
            if (chdir(z->percorso) < 0) return errno;
            break;
        }
    }
    return 0;
}

/* execve along the caller's PATH, as execvp, but with envp */
static int sp_esegui(const char *file, char *const argv[], char *const envp[], int cerca)
{
    const char *path, *p;
    char       *buf;
    size_t      lf;
    int         e = ENOENT;

    if (!cerca || strchr(file, '/')) {
        execve(file, argv, envp);
        return errno;
    }
    path = getenv("PATH");
    if (!path || !*path) path = "/bin:/exos/bin";
    lf  = strlen(file);
    buf = (char *)malloc(strlen(path) + lf + 2);
    if (!buf) return ENOMEM;
    for (p = path; ; ) {
        const char *fine = strchr(p, ':');
        size_t      ld   = fine ? (size_t)(fine - p) : strlen(p);

        if (ld == 0) { buf[0] = '.'; ld = 1; }
        else memcpy(buf, p, ld);
        buf[ld] = '/';
        memcpy(buf + ld + 1, file, lf + 1);
        execve(buf, argv, envp);
        if (errno != ENOENT && errno != ENOTDIR) e = errno;     /* EACCES... */
        if (!fine) break;
        p = fine + 1;
    }
    free(buf);
    return e;
}

static int sp_fai(int *pid, const char *file, const AzioniSp *az, const AttrSp *at,
                  char *const argv[], char *const envp[], int cerca)
{
    int  tubo[2], f, e = 0, n, stato;
    char *vuoto[] = { NULL };

    if (!file || !argv) return EINVAL;
    if (!envp) envp = vuoto;
    if (pipe2(tubo, 0x80000 /* O_CLOEXEC */) < 0) return errno;
    f = fork();
    if (f < 0) {
        e = errno;
        close(tubo[0]); close(tubo[1]);
        return e;
    }
    if (f == 0) {
        close(tubo[0]);
        e = sp_prepara(az, at);
        if (e == 0) e = sp_esegui(file, argv, envp, cerca);
        while (write(tubo[1], &e, sizeof(e)) < 0 && errno == EINTR) ;
        _exit(127);
    }
    close(tubo[1]);
    do n = (int)read(tubo[0], &e, sizeof(e)); while (n < 0 && errno == EINTR);
    close(tubo[0]);
    if (n == (int)sizeof(e)) {          /* the child never became the program */
        while (waitpid(f, &stato, 0) < 0 && errno == EINTR) ;
        return e ? e : ECHILD;
    }
    if (pid) *pid = f;
    return 0;
}

int posix_spawn(int *pid, const char *percorso, const AzioniSp *az, const AttrSp *at,
                char *const argv[], char *const envp[])
{
    return sp_fai(pid, percorso, az, at, argv, envp, 0);
}

int posix_spawnp(int *pid, const char *file, const AzioniSp *az, const AttrSp *at,
                 char *const argv[], char *const envp[])
{
    return sp_fai(pid, file, az, at, argv, envp, 1);
}
#include "libc_gnu.c"        /* what Mesa asks (voce 88): static libc only */
#include "libc_glib.c"       /* what GLib asks (voce 160): static libc only */

/* =============================================================================
 * statx, copy_file_range, posix_fadvise (D29: java.base finds the first two
 * with dlsym and uses them when there, calls the third; 9 December 2026)
 * ============================================================================= */

/* statx: what fstatat knows, in Linux's struct statx. stx_mask says what is
 * filled: STATX_BASIC_STATS, never STATX_BTIME - ext2's inode has no birth
 * time the kernel gives (ext4's i_crtime is not read), and a program told
 * a birth time that is not one would believe it. dirfd, AT_EMPTY_PATH and
 * AT_SYMLINK_NOFOLLOW as fstatat; AT_STATX_* sync flags are accepted (one
 * machine, nothing to synchronise). */
struct statx_timestamp { long long tv_sec; uint32_t tv_nsec; int32_t __riservato; };
struct statx {                          /* = libc.h, Linux's 256 bytes */
    uint32_t stx_mask, stx_blksize;
    unsigned long long stx_attributes;
    uint32_t stx_nlink, stx_uid, stx_gid;
    uint16_t stx_mode, __spare0[1];
    unsigned long long stx_ino, stx_size, stx_blocks, stx_attributes_mask;
    struct statx_timestamp stx_atime, stx_btime, stx_ctime, stx_mtime;
    uint32_t stx_rdev_major, stx_rdev_minor, stx_dev_major, stx_dev_minor;
    unsigned long long stx_mnt_id;
    uint32_t stx_dio_mem_align, stx_dio_offset_align;
    unsigned long long __spare3[12];
};

#ifdef EXOS_DIRFD                       /* fstatat's dirfd */
int statx(int dirfd, const char *path, int flag, unsigned int mask, struct statx *sx)
{
    struct stat64 st;

    (void)mask;
    if (!sx) { errno = EFAULT; return -1; }
    if (flag & ~(0x100 | 0x800 | 0x1000 | 0x6000)) { errno = EINVAL; return -1; }
    if (__exos_fstatat64_3(dirfd, path, &st, flag & (0x100 | 0x800 | 0x1000)) != 0) return -1;
    memset(sx, 0, sizeof(*sx));
    sx->stx_mask       = 0x7FFu;                /* STATX_BASIC_STATS */
    sx->stx_blksize    = (uint32_t)st.st_blksize;
    sx->stx_nlink      = (uint32_t)st.st_nlink;
    sx->stx_uid        = (uint32_t)st.st_uid;
    sx->stx_gid        = (uint32_t)st.st_gid;
    sx->stx_mode       = (uint16_t)st.st_mode;
    sx->stx_ino        = (unsigned long long)st.st_ino;
    sx->stx_size       = (unsigned long long)st.st_size;
    sx->stx_blocks     = (unsigned long long)st.st_blocks;
    sx->stx_atime.tv_sec  = (long long)st.st_atim.tv_sec;  sx->stx_atime.tv_nsec = (uint32_t)st.st_atim.tv_nsec;
    sx->stx_mtime.tv_sec  = (long long)st.st_mtim.tv_sec;  sx->stx_mtime.tv_nsec = (uint32_t)st.st_mtim.tv_nsec;
    sx->stx_ctime.tv_sec  = (long long)st.st_ctim.tv_sec;  sx->stx_ctime.tv_nsec = (uint32_t)st.st_ctim.tv_nsec;
    sx->stx_rdev_major = (st.st_rdev >> 8) & 0xFFFu;     /* glibc's encoding */
    sx->stx_rdev_minor = (st.st_rdev & 0xFFu) | ((st.st_rdev >> 12) & 0xFFF00u);
    sx->stx_dev_major  = (st.st_dev >> 8) & 0xFFFu;
    sx->stx_dev_minor  = (st.st_dev & 0xFFu) | ((st.st_dev >> 12) & 0xFFF00u);
    return 0;
}
#endif /* EXOS_DIRFD */

/* copy_file_range: bytes from one file to another, by pread/pwrite through
 * a buffer (the kernel has no file-to-file path; glibc did this before
 * Linux 4.5). Linux's rules: flags must be 0, both regular files, the
 * output not O_APPEND (EBADF), the same file's ranges must not overlap;
 * a NULL offset uses and moves the file's position. Bytes copied, 0 at the
 * end of the input. */
ssize_t copy_file_range(int in, off64_t *pin, int out, off64_t *pout, size_t n, unsigned int flags)
{
    struct stat64 a, b;
    off64_t da, a_, fatto = 0;
    char   *buf;
    int     fl;

    if (flags != 0) { errno = EINVAL; return -1; }
    if (fstat64(in, &a) != 0 || fstat64(out, &b) != 0) return -1;
    if (S_ISDIR(a.st_mode) || S_ISDIR(b.st_mode)) { errno = EISDIR; return -1; }
    if (!S_ISREG(a.st_mode) || !S_ISREG(b.st_mode)) { errno = EINVAL; return -1; }
    fl = fcntl(out, 3 /* F_GETFL */);
    if (fl < 0 || (fl & 3) == 0 /* O_RDONLY */) { errno = EBADF; return -1; }
    if (fl & 02000 /* O_APPEND */) { errno = EBADF; return -1; }
    fl = fcntl(in, 3);
    if (fl < 0 || (fl & 3) == 1 /* O_WRONLY */) { errno = EBADF; return -1; }
    da = pin  ? *pin  : lseek64(in, 0, 1 /* SEEK_CUR */);
    a_ = pout ? *pout : lseek64(out, 0, 1);
    if (da < 0 || a_ < 0) { errno = EINVAL; return -1; }
    if (a.st_dev == b.st_dev && a.st_ino == b.st_ino &&
        da < a_ + (off64_t)n && a_ < da + (off64_t)n) { errno = EINVAL; return -1; }
    if (n == 0) return 0;
    if (!(buf = malloc(65536))) { errno = ENOMEM; return -1; }
    while ((size_t)fatto < n) {
        size_t  q = n - (size_t)fatto > 65536 ? 65536 : n - (size_t)fatto;
        ssize_t l = pread64(in, buf, q, da + fatto), s = 0;

        if (l <= 0) { if (l < 0 && fatto == 0) { free(buf); return -1; } break; }
        while (s < l) {
            ssize_t w = pwrite64(out, buf + s, (size_t)(l - s), a_ + fatto + s);

            if (w <= 0) { free(buf); if (fatto + s == 0) return -1; fatto += s; goto fine; }
            s += w;
        }
        fatto += l;
        if ((size_t)l < q) break;
    }
fine:
    free(buf);
    if (pin) *pin += fatto; else lseek64(in, da + fatto, 0);
    if (pout) *pout += fatto; else lseek64(out, a_ + fatto, 0);
    return (ssize_t)fatto;
}

/* posix_fadvise: advice about future reads. The kernel's file cache keeps
 * and drops pages by itself and takes no advice, so a valid call is done
 * once checked - Linux also ignores it where a filesystem has no use for
 * it. As POSIX: the error is returned, EBADF, ESPIPE on a pipe or socket,
 * EINVAL for an unknown advice or a negative length. */
int posix_fadvise(int fd, off_t da, off_t quanti, int consiglio)
{
    struct stat64 st;

    (void)da;
    if (fstat64(fd, &st) != 0) return EBADF;
    if ((st.st_mode & 0170000) == 0010000 || (st.st_mode & 0170000) == 0140000) return ESPIPE;
    if (consiglio < 0 || consiglio > 5 || quanti < 0) return EINVAL;
    return 0;
}
int posix_fadvise64(int fd, off64_t da, off64_t quanti, int consiglio)
{
    return quanti < 0 ? EINVAL : posix_fadvise(fd, (off_t)da, (off_t)(quanti > 0x7FFFFFFF && sizeof(off_t) == 4 ? 0x7FFFFFFF : quanti), consiglio);
}
#include "libc_jdk.c"        /* what OpenJDK asks (D29): static libc only */
#ifdef EXOS_LIBC_PORTATI
#include "libc_linux.c"      /* syscall() with Linux's numbers (D45): ported software */
#endif
#include "libc_avvio.c"
#endif

/* The old names of the stat functions, for code compiled before st_rdev:
 * the struct it passes ends at st_ctime (see the macros at the top). */
#undef stat
#undef lstat
#undef fstat
#undef stat64
#undef lstat64
#undef fstat64
#define STAT_VECCHIA    __builtin_offsetof(struct stat, st_rdev)
#define STAT64_VECCHIA  __builtin_offsetof(struct stat64, st_rdev)
int stat(const char *path, struct stat *st)
{
    struct stat n;
    int r = __exos_stat3(path, &n);
    if (r == 0) memcpy(st, &n, STAT_VECCHIA);
    return r;
}
int lstat(const char *path, struct stat *st)
{
    struct stat n;
    int r = __exos_lstat3(path, &n);
    if (r == 0) memcpy(st, &n, STAT_VECCHIA);
    return r;
}
int fstat(int fd, struct stat *st)
{
    struct stat n;
    int r = __exos_fstat3(fd, &n);
    if (r == 0) memcpy(st, &n, STAT_VECCHIA);
    return r;
}
#ifndef EXOS_LIBC_SO     /* the *64 are in libc.a only, as above */
int stat64(const char *path, struct stat64 *st)
{
    struct stat64 n;
    int r = __exos_stat64_3(path, &n);
    if (r == 0) memcpy(st, &n, STAT64_VECCHIA);
    return r;
}
int lstat64(const char *path, struct stat64 *st)
{
    struct stat64 n;
    int r = __exos_lstat64_3(path, &n);
    if (r == 0) memcpy(st, &n, STAT64_VECCHIA);
    return r;
}
int fstat64(int fd, struct stat64 *st)
{
    struct stat64 n;
    int r = __exos_fstat64_3(fd, &n);
    if (r == 0) memcpy(st, &n, STAT64_VECCHIA);
    return r;
}
#endif

/* The second names (7 to 18 November 2026), for code compiled with st_rdev
 * and without st_atim & c.: the struct it passes ends at st_rdev. */
#define STAT_SECONDA    __builtin_offsetof(struct stat, st_atim)
#define STAT64_SECONDA  __builtin_offsetof(struct stat64, st_atim)
int __exos_stat2(const char *path, struct stat *st);
int __exos_lstat2(const char *path, struct stat *st);
int __exos_fstat2(int fd, struct stat *st);
int __exos_stat2(const char *path, struct stat *st)
{
    struct stat n;
    int r = __exos_stat3(path, &n);
    if (r == 0) memcpy(st, &n, STAT_SECONDA);
    return r;
}
int __exos_lstat2(const char *path, struct stat *st)
{
    struct stat n;
    int r = __exos_lstat3(path, &n);
    if (r == 0) memcpy(st, &n, STAT_SECONDA);
    return r;
}
int __exos_fstat2(int fd, struct stat *st)
{
    struct stat n;
    int r = __exos_fstat3(fd, &n);
    if (r == 0) memcpy(st, &n, STAT_SECONDA);
    return r;
}
#ifndef EXOS_LIBC_SO
int __exos_stat64_2(const char *path, struct stat64 *st);
int __exos_lstat64_2(const char *path, struct stat64 *st);
int __exos_fstat64_2(int fd, struct stat64 *st);
int __exos_stat64_2(const char *path, struct stat64 *st)
{
    struct stat64 n;
    int r = __exos_stat64_3(path, &n);
    if (r == 0) memcpy(st, &n, STAT64_SECONDA);
    return r;
}
int __exos_lstat64_2(const char *path, struct stat64 *st)
{
    struct stat64 n;
    int r = __exos_lstat64_3(path, &n);
    if (r == 0) memcpy(st, &n, STAT64_SECONDA);
    return r;
}
int __exos_fstat64_2(int fd, struct stat64 *st)
{
    struct stat64 n;
    int r = __exos_fstat64_3(fd, &n);
    if (r == 0) memcpy(st, &n, STAT64_SECONDA);
    return r;
}
#endif
