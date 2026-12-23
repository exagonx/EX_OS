/* =============================================================================
 * bin/sh/shell.c
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * Shell utente EX-OS (/bin/sh)
 *
 * Gira in ring3 come primo processo utente avviato dal kernel.
 * Comunica col kernel esclusivamente tramite syscall (int 0x80).
 *
 * Comandi built-in:
 *   help      — mostra i comandi disponibili
 *   helpconfig— come si installano e configurano i driver
 *   echo      — stampa argomenti
 *   cls/clear — pulisce lo schermo
 *   pwd       — directory corrente
 *   cd        — cambia directory
 *   ls        — lista file (syscall stat)
 *   cat       — mostra contenuto file
 *   exec      — esegue un programma ELF
 *   env       — mostra variabili d'ambiente
 *   reboot    — riavvio (tramite BIOS)
 *   halt      — ferma il sistema
 *   exit      — termina la shell
 *
 * Modello di esecuzione:
 *   - Un comando non built-in (es. "hello") viene lanciato come processo
 *     FIGLIO AUTONOMO (sys_spawn) e la shell attende la sua conclusione
 *     (sys_waitpid) prima di ridare il prompt — la shell resta sempre viva.
 *   - Il built-in "exec" invece SOSTITUISCE la shell stessa (vero exec()
 *     POSIX, via sys_exec): da usare consapevolmente, la shell corrente
 *     termina quando termina il programma eseguito con exec.
 *
 * Funzionalità:
 *   - Prompt colorato "ex-os> "
 *   - Parsing argomenti (spazi come separatori)
 *   - PATH per trovare eseguibili in /bin
 *   - Variabili d'ambiente minimali
 *   - History non implementata (Fase futura)
 * ============================================================================= */

/* ============================================================================
 * NOTA COMPILAZIONE:
 * Questo file è compilato come programma utente ELF32 statico.
 * NON include nessuna libreria C standard.
 * Tutte le chiamate di sistema vanno via int 0x80.
 * Makefile: $(CC) $(CFLAGS_USER) -static -o bin/sh shell.c
 * ============================================================================ */

/* =============================================================================
 * Tipi base (senza libc)
 * ============================================================================= */
typedef unsigned int    uint32_t;
typedef unsigned short  uint16_t;
typedef unsigned char   uint8_t;
typedef int             int32_t;
typedef uint32_t        size_t;
/* larghi quanto un puntatore: gli argomenti delle chiamate di sistema, che a
 * 64 bit sono registri di otto byte (@EXOS-64) */
typedef __UINTPTR_TYPE__ uintptr_t;
typedef __INTPTR_TYPE__  intptr_t;
#define NULL    ((void*)0)

/* =============================================================================
 * Syscall numbers (identici a kernel/include/syscall.h)
 * ============================================================================= */
#define SYS_EXIT        1
#define SYS_SPAWN       2
#define SYS_IOCTL       54
#define SYS_READ        3
#define SYS_WRITE       4
#define SYS_OPEN        5
#define SYS_CLOSE       6
#define SYS_CONSOLE_INFO 231
#define SYS_SBRK         45
#define SYS_PROCINFO    188
#define SYS_IPC_SEND     220
#define SYS_IPC_RECV_TMO 228
#define SYS_IPC_LOOKUP   223
#define SYS_WAITPID     7
#define SYS_ATTENDI_UNIX 308    /* D44, kernel 0.388 */
#define SYS_UPTIME     186
#define SYS_GETPID      20
#define SYS_GETUID      24
#define SYS_EXEC        11
#define SYS_SCHED_YIELD 158
#define SYS_SLEEP       162
#define SYS_GETCWD      183
#define SYS_GETENV      184
#define SYS_VERSION     185
#define SYS_REBOOT       88

/* Comandi di SYS_REBOOT — devono restare allineati a kernel/include/power.h */
#define EXOS_RB_POWEROFF  0
#define EXOS_RB_RESTART   1
#define EXOS_RB_HALT      2
#define SYS_CHDIR       12
#define SYS_STAT        268     /* the 56-byte Stat, kernel 0.339 */
#define SYS_CONSOLE_SETFG 232   /* dichiara il processo in primo piano */
#define SYS_PTY_CTL       252   /* lo stesso, ma per uno pseudo-terminale */
#define SYS_LOGO          293   /* the boot logo, kernel 0.378 (voce 150) */
#define PTY_CTL_FG          1   /* arg = chi Ctrl+C deve interrompere */
#define PTY_CTL_LEGGI_MISURA 4  /* rende la misura, o -ENOTTY se non e' un pty */

/* Opzioni di waitpid — identiche a kernel/include/syscall.h */
#define WNOHANG         0x0001

/* I due esiti che la shell deve saper distinguere quando un avvio va male.
 * Le syscall rendono l'errno cambiato di segno, quindi si confrontano con
 * il meno davanti. Valori identici a kernel/include/syscall.h.
 *
 *   ENOENT   il file non c'e'                 -> «comando non trovato»
 *   ENOEXEC  il file c'e' e non e' un ELF     -> il comando c'e', e' rotto
 *
 * Senza la seconda, un binario corrotto veniva annunciato come assente. */
#define SH_ENOENT       2
#define SH_ENOTDIR     20      /* /a/file/x: the kernel says it since 0.404 */
#define SH_ENOEXEC      8
/* ! SERVE DA QUANDO ESISTONO I PERMESSI (17 agosto 2026). Senza, un programma
 * rifiutato per mancanza del bit x veniva annunciato come «non e' un programma
 * eseguibile» — che e' falso: lo e', ed e' proprio per questo che ci si prova.
 * Un messaggio sbagliato manda a cercare il difetto nel binario invece che nei
 * permessi. */
#define SH_EACCES      13

/* I nomi dei servizi, per `helpconfig`: si chiede al registro IPC chi c'e'
 * gia'. Sono header di soli #define e struct, senza dipendenze — il nome
 * si prende da li' e non si ricopia, cosi' rinominare un servizio non
 * lascia indietro una stringa in questo file. */
#include "exinfo.h"
#include "kbd_proto.h"
#include "pci_proto.h"
#include "net_proto.h"
#include "ip_proto.h"

/* stdin=0, stdout=1, stderr=2 */
#define STDIN   0
#define STDOUT  1
#define STDERR  2

/* =============================================================================
 * Wrapper syscall inline ASM (stile Linux x86)
 * ============================================================================= */

/* ! DEVE RESTARE IDENTICA a ConsoleInfo in lib/include/libc.h e in
 * kernel/include/vga.h: attraversa l'ABI della syscall. La shell non
 * include libc.h (si compila da sola, vedi il commento in testa), quindi
 * la struttura si ripete qui — stessa convenzione dei numeri di syscall
 * duplicati poco sopra. */
typedef struct {
    uint32_t totale;
    uint32_t mia;
    uint32_t visibile;
    uint32_t fg;
} ConsoleInfo;

static inline int32_t syscall1(uint32_t num, uintptr_t a)
{
    int32_t ret;
    __asm__ volatile (
        "int $0x80"
        : "=a"(ret)
        : "a"(num), "b"(a)
        : "memory"
    );
    return ret;
}

static inline int32_t syscall2(uint32_t num, uintptr_t a, uintptr_t b)
{
    int32_t ret;
    __asm__ volatile (
        "int $0x80"
        : "=a"(ret)
        : "a"(num), "b"(a), "c"(b)
        : "memory"
    );
    return ret;
}

static inline int32_t syscall3(uint32_t num, uintptr_t a, uintptr_t b, uintptr_t c)
{
    int32_t ret;
    __asm__ volatile (
        "int $0x80"
        : "=a"(ret)
        : "a"(num), "b"(a), "c"(b), "d"(c)
        : "memory"
    );
    return ret;
}

/* ESI come quarto argomento: e' la stessa convenzione di lib/libc.c, e la
 * usa SYS_IPC_RECV_TMO per la scadenza. */
static inline int32_t syscall4(uint32_t num, uintptr_t a, uintptr_t b,
                               uintptr_t c, uintptr_t d)
{
    int32_t ret;
    __asm__ volatile (
        "int $0x80"
        : "=a"(ret)
        : "a"(num), "b"(a), "c"(b), "d"(c), "S"(d)
        : "memory"
    );
    return ret;
}

/* =============================================================================
 * Funzioni syscall user-friendly
 * ============================================================================= */

/* Definita piu' avanti, insieme al resto del dialogo con il driver di
 * tastiera: serve qui perche' sh_exit deve restituire la console prima di
 * sparire, e sh_exit e' il primo pezzo di codice del file. */
static void kbd_modo(unsigned int modo);
static int  g_console_raw;               /* definita piu' avanti, col dialogo con kbd */

static void sh_exit(int code)
{
    /* ! LA CONSOLE SI RESTITUISCE COME LA SI E' TROVATA.
     *
     * riga_modifica() mette la console in RAW per leggere la riga — e' la
     * modalita' in cui riceve i tasti uno per uno — e fino ad agosto 2026
     * uscire la lasciava cosi'. Non si notava perche' dopo `exit` la
     * console restava morta e nessuno leggeva piu' niente.
     *
     * ! DAL 16 SETTEMBRE 2026 IL RAW DURA UNA RIGA, non tutta la vita
     * della shell: lo toglie il guscio di riga_modifica() appena la riga
     * e' finita, prima che parta il comando. Quindi arrivati qui la
     * console e' gia' cooked e questa chiamata non fa niente. Resta, e
     * deve restare: e' la rete per chi esce da una strada che il guscio
     * non attraversa.
     *
     * Con /bin/login davanti non e' piu' vero: il login riprende il
     * prompt, chiede una riga, e trova la console in raw. Il driver se ne
     * accorge e la riporta in cooked da solo — e' la sua rete di
     * sicurezza — ma stampa "READLINE su console N in raw, ripristino
     * cooked" a ogni uscita dalla shell. Un avviso che scatta nel caso
     * NORMALE smette di segnalare quello anomalo, che e' il programma a
     * schermo intero morto senza rimettere a posto.
     *
     * Chi muore per un fault non passa di qui, ed e' giusto cosi': quello
     * e' il caso per cui la rete del driver esiste.
     *
     * ! ONLY IF THIS SHELL PUT IT IN RAW (0.016, kernel 0.359): a shell from
     * telnet never did, and the keyboard refuses a user who does not sit at
     * the console (voce 111 4b): one refusal in the log at every exit. */
    if (g_console_raw) kbd_modo(KBD_MODE_COOKED);

    syscall1(SYS_EXIT, (uint32_t)code);
    /* Non ritorna */
    for(;;) {}
}

static int sh_write(int fd, const char *buf, uint32_t n)
{
    return syscall3(SYS_WRITE, (uint32_t)fd, (uintptr_t)buf, n);
}

/* Messaggio IPC: solo l'intestazione, come in lib/include/libc.h — il
 * payload arriva nel buffer separato. Ripetuta qui perche' la shell non
 * include libc.h, stessa convenzione dei numeri di syscall. */
typedef struct {
    uint32_t sender_pid;
    uint32_t tipo;
    uint32_t len;
} ShIpcMsg;

static int sh_ipc_lookup(const char *nome)
{
    return (int)syscall1(SYS_IPC_LOOKUP, (uintptr_t)nome);
}

static int sh_ipc_send(int pid, uint32_t tipo, const void *dati, uint32_t len)
{
    return (int)syscall4(SYS_IPC_SEND, (uint32_t)pid, tipo,
                         (uintptr_t)dati, len);
}

static int sh_ipc_recv(ShIpcMsg *m, void *buf, uint32_t len, uint32_t ms)
{
    return (int)syscall4(SYS_IPC_RECV_TMO, (uintptr_t)m, (uintptr_t)buf, len, ms);
}

static int sh_console_info(ConsoleInfo *ci)
{
    return (int)syscall2(SYS_CONSOLE_INFO, (uintptr_t)ci, (uint32_t)sizeof(*ci));
}

static int sh_read(int fd, char *buf, uint32_t n)
{
    return syscall3(SYS_READ, (uint32_t)fd, (uintptr_t)buf, n);
}

static int sh_exec(const char *path)
{
    return syscall3(SYS_EXEC, (uintptr_t)path, 0, 0);
}

/* ! LA FORMA A TRE ARGOMENTI NON C'E' PIU'. C'era `sh_spawn(path, argc,
 * argv)`, che lasciava ESI a caso e quindi non passava ne' ambiente ne'
 * redirezioni. Da quando la shell li passa sempre — vedi env_vettore e
 * redir_in_extra — l'unica forma e' sh_spawn_ex, piu' avanti: tenerne due
 * avrebbe voluto dire che il figlio riceve l'ambiente o no a seconda di
 * quale chiamante lo lancia, cioe' un comportamento che dipende dal punto
 * del file in cui si e' scritto il codice. */

/* sh_waitpid — attende la terminazione di `pid`.
 *
 * Tre argomenti e non due: il terzo (le opzioni) viaggia in EDX, e un
 * wrapper a due registri ci lascerebbe dentro un valore qualunque che il
 * kernel interpreterebbe come WNOHANG. Con options=0 il comportamento e'
 * quello di sempre — si aspetta.
 *
 * Ritorna il PID raccolto, 0 con WNOHANG se non e' ancora finito nulla,
 * o un errno negativo: -10 (ECHILD) se quel figlio non esiste piu'. */
static int sh_waitpid(int pid, int32_t *status, uint32_t options)
{
    /* (D44) the kernel's status as Unix encodes it, turned into $? as bash
     * does: the exit code, or 128 + the signal (139 for a SIGSEGV - it
     * said -11). An older kernel has no SYS_ATTENDI_UNIX: its status is
     * already a code. */
    static int nuovo = 1;
    int32_t    st = 0;
    int        r;

    if (nuovo) {
        r = syscall3(SYS_ATTENDI_UNIX, (uint32_t)pid, (uintptr_t)&st, options);
        if (r != -38) {                                 /* ENOSYS */
            if (r > 0 && status)
                *status = (st & 0x7F) == 0 ? (st >> 8) & 0xFF : 128 + (st & 0x7F);
            return r;
        }
        nuovo = 0;
    }
    return syscall3(SYS_WAITPID, (uint32_t)pid, (uintptr_t)status, options);
}

/* Dichiara chi possiede la tastiera su questa console. La shell la
 * chiama con il proprio PID quando torna al prompt e con quello del
 * figlio quando ne aspetta uno in primo piano: e' cio' che impedisce a
 * un job in background di rubarle l'input (vedi la guardia su stdin in
 * sys_read). */
/* ! IL PRIMO PIANO SI DICHIARA DUE VOLTE, E NON E' UNA RIPETIZIONE: sono due
 * posti diversi che devono saperlo. La console lo usa per decidere chi puo'
 * leggere la tastiera; il pty lo usa per sapere CHI INTERROMPERE con Ctrl+C.
 * Una shell dentro un terminale in finestra ha tutt'e due, una sulla console
 * di testo ha solo la prima — e pty_ctl su uno stdin che non e' un pty rende
 * -ENOTTY e non fa niente, che e' esattamente cio' che serve. */
static int sh_getpid(void);

/* ! JOB CONTROL IS THE INTERACTIVE SHELL'S (L11), as on Unix: a script and
 * sh -c leave the foreground to who has it, and their commands stay in their
 * group. They used to name each command, so Ctrl+C killed the compiler and the
 * bloody script went on with the next one. sh -f makes the groups (what the
 * system start launches is nobody's), not the foreground. */
static int g_piano  = 0;
static int g_gruppi = 0;
static int g_anello = 0;        /* > 0: one more ring of the same pipeline */

static void sh_setfg(int pid)
{
    if (!g_piano) return;
    syscall1(SYS_CONSOLE_SETFG, (uint32_t)pid);

    /* ! AL PTY SI DICE UN ALTRO PROCESSO, MAI SE STESSA, e la differenza fra
     * le due righe e' tutta qui. Per la console «primo piano» vuol dire chi
     * puo' leggere la tastiera, e la shell al prompt e' proprio lei. Per il
     * pty vuol dire CHI MUORE con Ctrl+C: dichiararsi li' significa che un
     * Ctrl+C battuto al prompt chiude la sessione — provato, e la finestra
     * restava con l'eco che funzionava e nessuno dall'altra parte.
     *
     * Su Unix la shell resta in primo piano e IGNORA il segnale; qui non ci
     * sono gestori, quindi la stessa idea si ottiene non dichiarandosi. Al
     * prompt Ctrl+C cancella la riga in corso — lo fa la disciplina — e non
     * ammazza nessuno. */
    syscall3(SYS_PTY_CTL, 0, PTY_CTL_FG,
             (pid == sh_getpid()) ? 0u : (uint32_t)pid);
}

/* =============================================================================
 * REDIREZIONI, SEQUENZE E PIPE — agosto 2026
 *
 * ! PERCHE' UNA SHELL A UN COMANDO PER RIGA NON BASTAVA PIU'. Fino a qui
 * `esegui_riga` faceva una cosa sola: prendere una riga, spezzarla in
 * argomenti, lanciare un programma. Niente `;`, niente `>`, niente `|`.
 * Era abbastanza finche' a scrivere le righe c'era una persona.
 *
 * Da quando dentro EX-OS gira `make`, a scriverle e' un makefile, e la
 * prima ricetta della runtime di FreeBASIC e'
 *
 *     rm -f $@; $(AR) rcs $@ $^
 *
 * cioe' DUE comandi separati da un punto e virgola. GNU make non li spezza:
 * consegna la ricetta intera a `/bin/sh -c` e si aspetta che la shell sappia
 * leggerla. Senza il `;`, la shell cercava un programma chiamato
 * «rm -f libfb.a; ar» e rispondeva «comando non trovato» nominando una
 * stringa che nel makefile non c'e' — il modo piu' rapido di mandare a
 * cercare il difetto nel posto sbagliato.
 *
 * QUELLO CHE SI CAPISCE ORA, e in che ordine lo si smonta:
 *
 *     a ; b        sequenza          esegui_lista      il livello piu' esterno
 *     a && b       se a e' riuscito       "
 *     a || b       se a e' fallito        "
 *     a | b        pipe              esegui_pipeline
 *     a > f        redirezioni       esegui_comando
 *     a >> f  a < f  a 2> f  a 2>&1
 *
 *     a *.c        caratteri jolly   espandi_jolly
 *
 * ! QUELLO CHE NON SI CAPISCE, dichiarato: niente `$VAR` nelle ricette,
 * niente sostituzione di comando con i backtick, niente `for`/`if`. Non
 * sono dimenticanze: sono le costruzioni che i makefile usano nei bersagli
 * di IMPACCHETTAMENTO (`dist`, `install`), non in quelli di compilazione.
 * Aggiungerle a meta' — accettarle senza espanderle — darebbe comandi che
 * partono e lavorano sul file sbagliato, che e' peggio di un comando che si
 * rifiuta di partire.
 *
 * ! I CARATTERI JOLLY C'ERANO IN QUESTO ELENCO fino a poche ore fa, e ci
 * sono usciti per un motivo preciso: `make clean` e' `rm -f *.o`, e senza
 * espansione quella riga non cancellava niente E NON LO DICEVA, perche' il
 * `-f` di rm tace sui file assenti. La compilazione dopo riusava oggetti
 * vecchi. Vedi espandi_jolly.
 * ============================================================================= */

#define SYS_DUP          41
#define SYS_PIPE         42
#define SYS_DUP2         63

/* Identici a kernel/include/syscall.h: la shell non include quell'header
 * (si compila da sola, vedi il commento in testa) e i valori attraversano
 * l'ABI della syscall esattamente come i numeri qui sopra. */
#define O_RDONLY    0x0000
#define O_WRONLY    0x0001
#define O_CREAT     0x0040
#define O_TRUNC     0x0200
#define O_APPEND    0x0400

/* ! LA STRUTTURA NON SI RICOPIA PIU' QUI DENTRO. Fino al 17 agosto 2026 c'era
 * una copia, con la raccomandazione di tenerla identica a quella del kernel: e'
 * rimasta indietro di tre giorni, e in quei tre giorni la shell non ha avuto
 * ne' redirezioni ne' ambiente, in silenzio. La definizione e' una sola e sta
 * in lib/include/spawn_abi.h — che non tira dentro la libc e usa solo
 * `unsigned int`, apposta per poter essere inclusa proprio da qui. */
#include "spawn_abi.h"

/* =============================================================================
 * IL CANARINO DELLO STACK, QUI E NON NELLA libc
 *
 * ! LA SHELL NON COLLEGA LA libc — usa le syscall dirette — quindi non ha ne'
 * __stack_chk_guard ne' __stack_chk_fail, che il compilatore pretende quando
 * la protezione e' accesa. Definirli qui costa quindici righe.
 *
 * ! ED E' IL PROGRAMMA CHE PIU' LI MERITA: la shell legge una riga scritta da
 * una persona e la spezza in argomenti dentro buffer di lunghezza fissa. E' il
 * posto dove un overflow arriva per primo, ed e' anche quello dove conta di
 * piu' — chi riscrive lo stack della shell riscrive il processo che lancia
 * tutti gli altri.
 *
 * Il valore si compone all'avvio: una costante scritta nel binario la
 * rimetterebbe a posto chi la riscrive.
 * ============================================================================= */
static int sh_write(int fd, const char *buf, uint32_t n);
static int sh_getpid(void);

unsigned long __stack_chk_guard = 0x00AA55C3ul;

static void canarino_avvia(void)
{
    unsigned long v = (unsigned long)syscall1(SYS_UPTIME, 0);

    v ^= ((unsigned long)sh_getpid() << 16);
    /* Il byte basso resta zero: ferma gli overflow fatti con le funzioni di
     * stringa, che si arrestano sullo zero. */
    __stack_chk_guard = ((v << 8) ^ 0x5A3C0000ul) & ~0xFFul;
}

void __stack_chk_fail(void)
{
    static const char m[] =
        "\n*** sh: stack rotto, una scrittura e' andata oltre un buffer.\n"
        "    La shell si ferma: proseguire vorrebbe dire tornare a un\n"
        "    indirizzo che non e' piu' quello giusto.\n";

    sh_write(2, m, (uint32_t)(sizeof(m) - 1));
    syscall1(SYS_EXIT, 134);
    for (;;) { }
}

static int sh_open(const char *path, uint32_t flags)
{
    return syscall3(SYS_OPEN, (uintptr_t)path, flags, 0666);
}

static int sh_close(int fd)
{
    return syscall1(SYS_CLOSE, (uint32_t)fd);
}

static int sh_dup(int fd)
{
    return syscall1(SYS_DUP, (uint32_t)fd);
}

static int sh_dup2(int vecchio, int nuovo)
{
    return syscall2(SYS_DUP2, (uint32_t)vecchio, (uint32_t)nuovo);
}

static int sh_pipe(int fd[2])
{
    return syscall1(SYS_PIPE, (uintptr_t)fd);
}

/* Come sh_spawn, ma con il blocco EXTRA in ESI: l'ambiente da passare al
 * figlio e le redirezioni da applicargli prima che parta. */
static int sh_spawn_ex(const char *path, int argc, char **argv,
                       SpawnExtra *extra)
{
    return syscall4(SYS_SPAWN, (uintptr_t)path, (uint32_t)argc,
                    (uintptr_t)argv, (uintptr_t)extra);
}

/* =============================================================================
 * Leggere una directory, per i caratteri jolly.
 *
 * ! IDENTICA a DirEntry in kernel/include/syscall.h e in lib/include/libc.h.
 * Sono quattro copie in tutto — questa, quelle due e quella dentro lib/libc.c
 * — e vanno cambiate insieme: attraversano l'ABI della syscall. La shell non
 * include gli header del kernel ne' la libc (si compila da sola: vedi il
 * commento in testa al file), stessa convenzione dei numeri di syscall
 * ricopiati qui sopra.
 *
 * ! NON C'E' UNA DIR SULLO HEAP perche' la shell non ha uno heap. La
 * lettura e' a blocchi di SH_DIR_BLOCCO voci — e' cosi' che funziona
 * SYS_READDIR, che prende l'indice di partenza — e lo stato sta in una
 * struttura sullo stack di chi legge.
 * ============================================================================= */
/* 320 come PERCORSO_MAX del kernel: qui si compone "<PATH>/<comando>", e
 * un buffer piu' corto taglierebbe percorsi che la syscall accetterebbe. */
#define PATH_MAX_SH 320

#define SYS_READDIR        141
#define SH_DIRENT_NAME_MAX 256
#define SH_DIR_BLOCCO      16      /* = LISTDIR_MAX_BATCH del kernel */

typedef struct {
    char         name[SH_DIRENT_NAME_MAX];
    uint32_t     size;
    uint32_t     ident;
    unsigned char is_dir;
} ShDirEntry;

typedef struct {
    char        percorso[PATH_MAX_SH];
    ShDirEntry  voci[SH_DIR_BLOCCO];
    int         n;          /* quante ce ne sono nel blocco */
    int         i;          /* la prossima da rendere */
    uint32_t    start;      /* indice della prima del blocco, per il kernel */
    int         finito;
} ShDir;

/* Una sola alla volta: l'espansione dei jolly guarda una directory per
 * token e la chiude prima di passare al successivo. Statica e non sullo
 * stack perche' sono quattro kilobyte e mezzo, e questa shell gira anche
 * con lo stack iniziale di un processo appena nato. */
static ShDir g_dir;

static ShDir *sh_opendir(const char *percorso)
{
    uint32_t i;

    for (i = 0; i + 1 < sizeof(g_dir.percorso) && percorso[i]; i++)
        g_dir.percorso[i] = percorso[i];
    g_dir.percorso[i] = '\0';

    g_dir.n = g_dir.i = 0;
    g_dir.start  = 0;
    g_dir.finito = 0;

    /* ! SI PROVA SUBITO A LEGGERE, invece di rendere un handle e scoprire
     * dopo che il percorso non e' una directory. Chi chiama distingue cosi'
     * «directory vuota» da «non e' una directory», e nel secondo caso lascia
     * il modello com'e' invece di farlo sparire. */
    {
        int r = syscall4(SYS_READDIR, (uintptr_t)g_dir.percorso,
                         (uintptr_t)g_dir.voci, SH_DIR_BLOCCO, 0);

        if (r < 0) return 0;
        g_dir.n = r;
        if (r < SH_DIR_BLOCCO) g_dir.finito = 1;
        g_dir.start = (uint32_t)r;
    }
    return &g_dir;
}

static const char *sh_readdir(ShDir *d)
{
    if (d->i >= d->n) {
        int r;

        if (d->finito) return 0;

        r = syscall4(SYS_READDIR, (uintptr_t)d->percorso,
                     (uintptr_t)d->voci, SH_DIR_BLOCCO, d->start);
        if (r <= 0) { d->finito = 1; return 0; }

        /* Meno voci di quante ne abbiamo chieste: era l'ultimo blocco. E'
         * lo stesso idioma di ls, install e della readdir della libc. */
        if (r < SH_DIR_BLOCCO) d->finito = 1;
        d->n      = r;
        d->i      = 0;
        d->start += (uint32_t)r;
    }
    return d->voci[d->i++].name;
}

static void sh_closedir(ShDir *d) { (void)d; }

static int sh_chdir(const char *path)
{
    return syscall1(SYS_CHDIR, (uintptr_t)path);
}

/* Legge una variabile della sezione [env] di /boot/kernel.cfg.
 * Ritorna la lunghezza del valore, <0 se assente o buffer troppo piccolo. */
static int sh_getenv_kernel(const char *key, char *buf, uint32_t size)
{
    return syscall3(SYS_GETENV, (uintptr_t)key, (uintptr_t)buf, size);
}

/* Copia l'identità del sistema (g_os_version del kernel) in buf.
 * Ritorna la lunghezza, <0 su errore. */
static int sh_version(char *buf, uint32_t size)
{
    return syscall2(SYS_VERSION, (uintptr_t)buf, size);
}

static int sh_getcwd(char *buf, uint32_t size)
{
    return syscall2(SYS_GETCWD, (uintptr_t)buf, size);
}

static int sh_getpid(void)
{
    return syscall1(SYS_GETPID, 0);
}

/* =============================================================================
 * LA MEMORIA DI QUESTO PROCESSO — per `ver`
 *
 * ! LA SHELL NON SI COLLEGA ALLA libc, ED E' UNA SCELTA CHE SI PAGA QUI. E'
 * il programma con cui si ripara un sistema: deve partire anche quando
 * /lib/libc.so non c'e'. Quindi lib/exinfo, che la libc la usa, non si puo'
 * collegare — e questi venti righe sono la stessa aritmetica rifatta con le
 * sue chiamate diirette.
 *
 * ! DI exinfo.h SI PRENDE SOLO L'INTESTAZIONE, che e' fatta di #define e non
 * di codice: cosi' l'autore e l'indirizzo restano scritti in UN FILE SOLO,
 * che era il punto di avere quel modulo.
 * ========================================================================== */
extern void _start(void);
extern char _bss_end;

/* La stessa ProcInfo di libc.h e di kernel/include/syscall.h: le tre copie
 * devono restare identiche. Qui servono solo i primi campi piu' gli stack. */
typedef struct {
    uint32_t pid, ppid, state, prio;
    char     name[32];
    uint32_t ustack_top, ustack_base, ustack_limit;
    uint32_t kstack_base, kstack_top;
} ShProcInfo;

static void sh_memoria(uint32_t *immagine, uint32_t *heap, uint32_t *pila)
{
    uint32_t base = (uintptr_t)(void *)_start;
    uint32_t fine = (uintptr_t)&_bss_end;
    uint32_t inizio, cima;

    *immagine = (fine > base) ? fine - base : 0;

    inizio = (fine + 4095u) & ~4095u;
    cima   = (uint32_t)syscall1(SYS_SBRK, 0);
    *heap  = (cima > inizio) ? cima - inizio : 0;

    *pila = 0;
    {
        ShProcInfo v[8];
        uint32_t   start = 0, mio = (uint32_t)sh_getpid();
        int        n, i;

        /* ! QUATTRO ARGOMENTI, E IL QUARTO E' sizeof: il kernel rifiuta con
         * EINVAL se non combacia, ed e' cosi' che si accorge di una copia
         * della struttura andata fuori sincrono. Con syscall3 il quarto
         * registro era spazzatura, la chiamata falliva e la pila si leggeva
         * «0 KB» — un numero plausibile e sbagliato, che e' il modo peggiore
         * di sbagliare. Visto perche' zero non e' un valore possibile: uno
         * stack toccato occupa almeno una pagina. */
        while ((n = syscall4(SYS_PROCINFO, (uintptr_t)v, 8, start,
                             (uint32_t)sizeof(ShProcInfo))) > 0) {
            for (i = 0; i < n; i++) {
                if (v[i].pid != mio) continue;
                if (v[i].ustack_top > v[i].ustack_base)
                    *pila = v[i].ustack_top - v[i].ustack_base;
                return;
            }
            start += (uint32_t)n;
        }
    }
}

static void sh_yield(void)
{
    syscall1(SYS_SCHED_YIELD, 0);
}

/* =============================================================================
 * Funzioni stringa (senza libc)
 * ============================================================================= */

static uint32_t sh_strlen(const char *s)
{
    uint32_t n = 0;
    while (s && *s++) n++;
    return n;
}

static void sh_strcpy(char *dst, const char *src, uint32_t max)
{
    uint32_t i = 0;
    while (i < max - 1 && src[i]) { dst[i] = src[i]; i++; }
    dst[i] = '\0';
}

static int sh_strcmp(const char *a, const char *b)
{
    while (*a && *b && *a == *b) { a++; b++; }
    return (unsigned char)*a - (unsigned char)*b;
}

static int sh_strncmp(const char *a, const char *b, uint32_t n)
{
    while (n-- && *a && *b && *a == *b) { a++; b++; }
    return n == (uint32_t)-1 ? 0 : ((unsigned char)*a - (unsigned char)*b);
}

static char *sh_strcat(char *dst, const char *src, uint32_t max)
{
    uint32_t dl = sh_strlen(dst);
    uint32_t i  = 0;
    while (dl + i < max - 1 && src[i]) { dst[dl + i] = src[i]; i++; }
    dst[dl + i] = '\0';
    return dst;
}

static uint32_t sh_itoa(uint32_t v, char *buf, uint32_t base)
{
    static const char hex[] = "0123456789abcdef";
    char tmp[32];
    uint32_t i = 0, j;
    if (v == 0) { buf[0]='0'; buf[1]='\0'; return 1; }
    while (v > 0) { tmp[i++] = hex[v % base]; v /= base; }
    for (j = 0; j < i; j++) buf[j] = tmp[i - j - 1];
    buf[i] = '\0';
    return i;
}

/* =============================================================================
 * Output helpers
 * ============================================================================= */

static void print(const char *s)
{
    if (s) sh_write(STDOUT, s, sh_strlen(s));
}

/* ! ONE LINE = ONE write(), like bash (sh 0.011, voce 94). Since kernel
 * 0.326 a script and its background child share the file position, and on
 * two CPUs they really write at the same time: a line written in pieces
 * (text, then "\n") came out shredded, "P16/a/f.sh> echo F02". The pieces
 * go together into `riga`; a line longer than that goes in pieces, as before
 * (correct, just not atomic). */
#define RIGA_INSIEME 1024

static void scrivi_insieme(int fd, const char *const *pezzi, int n)
{
    char     riga[RIGA_INSIEME];
    uint32_t tot = 0, l;
    int      i;

    for (i = 0; i < n; i++) {
        if (!pezzi[i]) continue;
        l = sh_strlen(pezzi[i]);
        if (tot + l > sizeof(riga)) {               /* too long: in pieces */
            if (tot) sh_write(fd, riga, tot);
            tot = 0;
            if (l > sizeof(riga)) { sh_write(fd, pezzi[i], l); continue; }
        }
        { uint32_t k; for (k = 0; k < l; k++) riga[tot + k] = pezzi[i][k]; }
        tot += l;
    }
    if (tot) sh_write(fd, riga, tot);
}

static void println(const char *s)
{
    const char *p[2] = { s, "\n" };

    scrivi_insieme(STDOUT, p, 2);
}

static void printerr(const char *s)
{
    const char *p[2] = { s, "\n" };

    scrivi_insieme(STDERR, p, 2);
}

/* Stampa un numero decimale */
static void print_uint(uint32_t v)
{
    char buf[12];
    sh_itoa(v, buf, 10);
    print(buf);
}

/* Come print_uint, ma col segno.
 *
 * ! SERVE PERCHE' UN CODICE DI USCITA PUO' ESSERE NEGATIVO. Il kernel usa la
 * convenzione dei segnali col meno davanti — -11 per chi muore di page fault,
 * -4 per un'istruzione illecita — e stampato senza segno diventa
 * «4294967285», che non somiglia a niente e non si cerca da nessuna parte.
 * Visto il 7 settembre 2026 provando un filo che muore di guasto. */
static void print_int(int32_t v)
{
    if (v < 0) { print("-"); v = -v; }
    print_uint((uint32_t)v);
}

/* =============================================================================
 * Colori ANSI (il driver TTY li interpreta)
 *
 * Codici della serie 90-97 (versione CHIARA) e non 30-37: il prompt è
 * sempre stato di colori vivaci, ma li otteneva per un equivoco. Il TTY
 * aveva un proprio parser ANSI che mappava 31 su LIGHT_RED, 32 su
 * LIGHT_GREEN e così via — cioè trattava la serie scura come se fosse
 * quella chiara. Da agosto 2026 quel parser doppio non c'è più (le
 * sequenze le interpreta solo vga.c, che è l'unico a saper fare anche
 * cursore e cancellazioni), e vga.c rispetta lo standard: 32 è verde
 * scuro. Chiedere 92 significa chiedere davvero ciò che si vedeva
 * prima.
 * ============================================================================= */
#define CLR_RESET   "\x1B[0m"
#define CLR_RED     "\x1B[91m"
#define CLR_GREEN   "\x1B[92m"
#define CLR_YELLOW  "\x1B[93m"
#define CLR_CYAN    "\x1B[96m"
#define CLR_WHITE   "\x1B[97m"

/* =============================================================================
 * Variabili d'ambiente della shell (array semplice chiave=valore)
 * ============================================================================= */
#define ENV_MAX     32
#define ENV_LEN     128

static char g_env[ENV_MAX][ENV_LEN];
static uint32_t g_env_count = 0;

static const char *env_get(const char *key)
{
    uint32_t i;
    uint32_t kl = sh_strlen(key);
    for (i = 0; i < g_env_count; i++) {
        if (sh_strncmp(g_env[i], key, kl) == 0 && g_env[i][kl] == '=') {
            return &g_env[i][kl + 1];
        }
    }
    return NULL;
}

static void env_set(const char *key, const char *value)
{
    uint32_t i;
    uint32_t kl = sh_strlen(key);
    char entry[ENV_LEN];

    sh_strcpy(entry, key, ENV_LEN);
    sh_strcat(entry, "=", ENV_LEN);
    sh_strcat(entry, value, ENV_LEN);

    /* Aggiorna se esiste già */
    for (i = 0; i < g_env_count; i++) {
        if (sh_strncmp(g_env[i], key, kl) == 0 && g_env[i][kl] == '=') {
            sh_strcpy(g_env[i], entry, ENV_LEN);
            return;
        }
    }

    /* Aggiungi nuovo */
    if (g_env_count < ENV_MAX) {
        sh_strcpy(g_env[g_env_count++], entry, ENV_LEN);
    }
}

/* Chiavi che la shell eredita dalla sezione [env] di /boot/kernel.cfg.
 * I valori qui accanto sono usati SOLO se il kernel non ha quella chiave
 * (file assente, sezione incompleta): servono a far partire la shell in
 * uno stato sensato, non a duplicare la configurazione. */
static const char *const ENV_INHERITED[][2] = {
    /* ! /cdrom/bin C'E' APPOSTA: e' dove stanno gli strumenti di
     * sviluppo (as, ld, cc1, fbc), che sul floppy non ci stanno. Da
     * quando spawn() cerca nel PATH (vedi lib/libc.c), e' anche cio' che
     * permette a un compilatore di trovare il proprio assemblatore
     * chiamandolo "as" e basta, come fa su qualunque altro sistema.
     * Un lettore vuoto non e' un problema: la voce semplicemente non
     * combacia con niente. */
    { "PATH",   "/bin:/dev:/cdrom/bin" },
    { "HOME",   "/"                },
    { "TERM",   "vga"              },
    { "OSNAME", "EX-OS"            },
    { "OSVER",  "0.1"              },
    { "AUTHOR", "Graziano Falcone" },
};
#define ENV_INHERITED_COUNT (sizeof(ENV_INHERITED)/sizeof(ENV_INHERITED[0]))

/* =============================================================================
 * /boot/percorsi.txt — WHERE THE INSTALLED PROGRAMS ARE (@NETUPDATE-PATH)
 *
 * One directory per line; each one that exists and is not in PATH yet goes
 * at the END of it. netupdate appends its own directories here when it
 * installs (/exos/bin for gcc, cpp and fbc...), and anyone can add one by
 * hand.
 *
 * ! THE LIST OF WHERE PROGRAMS GO BELONGS TO WHOEVER PUTS THEM THERE. A PATH
 * written inside the shell is right until a package brings a new directory;
 * with the file, the shell no longer has to know. At the end, so /bin wins:
 * a program installed later cannot hide a system command with its name.
 * ============================================================================= */
/* Is `dir` one of the ':'-separated entries of `path`? */
static int percorso_ce(const char *path, const char *dir, uint32_t l)
{
    const char *p = path;

    while (*p) {
        const char *fine = p;
        while (*fine && *fine != ':') fine++;
        if ((uint32_t)(fine - p) == l && sh_strncmp(p, dir, l) == 0) return 1;
        p = *fine ? fine + 1 : fine;
    }
    return 0;
}

/* ! THE SHELL DOES NOT LINK THE LIBC (it is on the floppy, with its own
 * helpers): sh_open, sh_read and friends, and «a directory that opens
 * exists» in place of stat(). */
static void percorsi_aggiungi(void)
{
    char buf[512], path[ENV_LEN], *riga, *dopo;
    const char *p;
    int  fd, n;

    fd = sh_open("/boot/percorsi.txt", 0);
    if (fd < 0) return;
    n = sh_read(fd, buf, sizeof(buf) - 1);
    sh_close(fd);
    if (n <= 0) return;
    buf[n] = '\0';

    p = env_get("PATH");
    sh_strcpy(path, p ? p : "", sizeof(path));

    for (riga = buf; riga && *riga; riga = dopo) {
        uint32_t l;

        for (dopo = riga; *dopo && *dopo != '\n'; dopo++) { }
        if (*dopo) *dopo++ = '\0';
        l = sh_strlen(riga);
        while (l && (riga[l - 1] == '\r' || riga[l - 1] == ' ')) riga[--l] = '\0';
        if (riga[0] != '/' || sh_opendir(riga) == 0) continue;
        if (percorso_ce(path, riga, l)) continue;           /* already there */
        if (sh_strlen(path) + l + 2 >= sizeof(path)) break;
        sh_strcat(path, ":", sizeof(path));
        sh_strcat(path, riga, sizeof(path));
    }
    env_set("PATH", path);
}

/* =============================================================================
 * env_init — popola l'ambiente della shell
 *
 * Fino a luglio 2026 questa funzione ri-hardcodava le stesse coppie
 * chiave/valore già presenti in /boot/kernel.cfg. Erano due copie della
 * stessa verità: modificare OSNAME nel file di configurazione non aveva
 * alcun effetto visibile, perché nessuno leggeva quella sezione — il
 * kernel la parsava, la stampava nel log di boot e poi la ignorava
 * (cfg_getenv() non aveva un solo chiamante in tutto il progetto).
 *
 * Ora i valori arrivano dal kernel via SYS_GETENV, con fallback locale.
 * ============================================================================= */
static void env_init(void)
{
    char     val[ENV_LEN];
    uint32_t i;

    for (i = 0; i < ENV_INHERITED_COUNT; i++) {
        if (sh_getenv_kernel(ENV_INHERITED[i][0], val, sizeof(val)) >= 0) {
            env_set(ENV_INHERITED[i][0], val);
        } else {
            env_set(ENV_INHERITED[i][0], ENV_INHERITED[i][1]);
        }
    }

    /* Non viene da kernel.cfg: è la shell stessa a sapere cosa sta
     * eseguendo, e il kernel dichiara il percorso in [boot] shell= per
     * un altro scopo (chi lanciare), non come variabile d'ambiente. */
    env_set("SHELL", "/bin/sh");

    percorsi_aggiungi();
}

/* ! HOME = / IS NOBODY'S HOME (voce 132, the user 26/11/2026). kernel.cfg
 * says HOME = / for whoever has no login - root on the console and over
 * telnet - and every program took "/" as the profile: VLC made /.local and
 * /.config, Firefox /security_state, and getpwuid said the same. root's
 * profile is /root: when it exists, HOME goes there. A user that logged in
 * already has his own from login. */
static void casa_giusta(void)
{
    const char *h = env_get("HOME");

    if (h && h[0] && !(h[0] == '/' && h[1] == '\0')) return;
    if (syscall4(SYS_GETUID, 0, 0, 0, 0) != 0) return;
    if (sh_opendir("/root") == 0) return;       /* live CD without /root: leave it */
    env_set("HOME", "/root");
}

/* =============================================================================
 * env_eredita — l'ambiente che arriva dal padre vince su kernel.cfg
 *
 * ! FINO AD AGOSTO 2026 LA SHELL BUTTAVA VIA L'AMBIENTE DEL PADRE. `_start`
 * leggeva argc e argv e ignorava envp; env_init() ricostruiva tutto da
 * /boot/kernel.cfg. Per una shell interattiva non si vedeva — il padre e' il
 * kernel e non ha niente da passare — e per `system()` quasi neanche.
 *
 * Si vede da quando c'e' `make`. Un makefile esporta variabili, e la catena
 * e' `make -> /bin/sh -c "ricetta" -> gcc`: se l'anello di mezzo azzera
 * l'ambiente, il comando in fondo gira con quello di kernel.cfg invece che
 * con quello che il makefile ha preparato per lui. Il sintomo non e' un
 * errore, e' un comando che usa il PATH sbagliato — cioe' UN ALTRO
 * PROGRAMMA con lo stesso nome, e nessun messaggio.
 *
 * L'ordine e' quello di sempre: prima i valori di sistema, poi sopra quelli
 * del padre. Chi ci ha messo qualcosa apposta ha ragione su un default.
 * ============================================================================= */
static void env_eredita(char **envp)
{
    uint32_t i;

    if (envp == NULL) return;

    for (i = 0; i < ENV_MAX && envp[i] != NULL; i++) {
        char        chiave[ENV_LEN];
        const char *v = envp[i];
        uint32_t    k = 0;

        while (v[k] && v[k] != '=' && k < ENV_LEN - 1) { chiave[k] = v[k]; k++; }
        /* Una voce senza '=' non e' una variabile: si scarta invece di
         * inventarle un valore vuoto, che sarebbe indistinguibile da una
         * variabile davvero impostata a niente. */
        if (v[k] != '=') continue;
        chiave[k] = '\0';

        env_set(chiave, v + k + 1);
    }
}

/* =============================================================================
 * env_vettore — l'ambiente della shell nella forma che sys_spawn vuole
 *
 * ! IL VETTORE E' STATICO E VIENE RIUSATO A OGNI SPAWN. Puo' esserlo perche'
 * sys_spawn COPIA le stringhe nell'arena del kernel prima di tornare (vedi
 * spawn_arena_dup): quando questa funzione viene richiamata, del vettore
 * precedente non ha piu' bisogno nessuno. Se un giorno la syscall diventasse
 * asincrona questa assunzione cadrebbe, ed e' il motivo per cui sta scritta.
 * ============================================================================= */
static char *g_envv[ENV_MAX + 1];

static char **env_vettore(void)
{
    uint32_t i;

    for (i = 0; i < g_env_count && i < ENV_MAX; i++) g_envv[i] = g_env[i];
    g_envv[i] = NULL;
    return g_envv;
}

/* =============================================================================
 * Avvio silenzioso — verboseboot
 *
 * L'opzione vive in [kernel] di /boot/kernel.cfg, non in [env], perché è
 * una scelta di sistema; SYS_GETENV la espone comunque (vedi
 * cfg_get_option in kernel/fs/cfg.c). Se la shell non riuscisse a
 * leggerla, il default è "parla": un'interfaccia muta per un errore di
 * lettura sarebbe indistinguibile da un'interfaccia bloccata.
 *
 * Silenzioso significa: niente banner d'avvio. NON significa niente
 * prompt e niente output dei comandi - quello è "l'output normale" che va
 * mostrato sempre.
 * ============================================================================= */
static int g_verbose_boot = 1;

/* Il codice di uscita dell'ultimo comando in primo piano.
 *
 * ! SERVE A `sh -c`, che deve RIPORTARLO al proprio padre: senza, la
 * system() della libc direbbe «riuscito» a qualunque comando, compresi
 * quelli falliti — e chi la chiama non avrebbe modo di accorgersene.
 * E' anche la meta' del lavoro che servira' a `$?`, quando ci sara'. */
static int g_ultimo_stato = 0;

static void verbose_init(void)
{
    char val[8];

    if (sh_getenv_kernel("verboseboot", val, sizeof(val)) < 0) {
        g_verbose_boot = 1;
        return;
    }
    g_verbose_boot = (val[0] != '0');
}

/* =============================================================================
 * Parsing della riga di comando
 *
 * Divide la stringa in argv[] separando per spazi, tenendo insieme cio'
 * che sta fra virgolette:
 *
 *     cp "appunti di riunione.txt" /disco     due argomenti, non quattro
 *
 * ! APICI SINGOLI E DOPPI FANNO LA STESSA COSA, e non e' una
 * semplificazione affrettata. Su una shell Unix la differenza esiste
 * perche' fra virgolette doppie $VAR viene espansa e fra apici singoli no.
 * Qui NON c'e' nessuna espansione — ne' di variabili ne' di caratteri
 * jolly — quindi le due forme non avrebbero niente da distinguere.
 * Accettarle entrambe e trattarle uguale e' onesto; accettarne una sola
 * costringerebbe a ricordare quale.
 *
 * ! UNA VIRGOLETTA NON CHIUSA VIENE SEGNALATA. Prima l'argomento si
 * prendeva fino a fine riga in silenzio: `cp "prova /disco` diventava un
 * solo argomento chiamato "prova /disco" e il comando falliva lamentando
 * un file inesistente dal nome assurdo. Il difetto era nella riga, non
 * nel file, e va detto li'.
 *
 * Ritorna argc, oppure -1 se la riga e' malformata.
 * ============================================================================= */
/* Lo stesso tetto di MAX_SPAWN_ARGS nel kernel, e devono restare uguali:
 * uno piu' basso qui farebbe sparire argomenti che la syscall avrebbe
 * accettato, e la riga digitata a mano non potrebbe mai arrivare dove
 * arriva quella costruita da un programma.
 *
 * ! ERA 64 QUI E 64 NEL KERNEL, e i due sono saliti insieme a 512 per la
 * stessa ragione: la riga `ar rcs libfb.a <~200 oggetti>` che il makefile
 * di FreeBASIC costruisce. Vedi MAX_SPAWN_ARGS in
 * kernel/syscall/syscall_impl.c.
 *
 * ! E C'ERA UN SECONDO TETTO, PIU' BASSO E NASCOSTO: run_program copiava
 * argv in un `char *spawn_argv[32]` e si fermava a 31 SENZA DIRLO. Cioe'
 * proprio il troncamento silenzioso che il kernel aveva smesso di fare,
 * rifatto un livello piu' su. Adesso non c'e' piu' nessuna copia. */
#define MAX_ARGS    512
/* 512, cioe' quanto il driver di tastiera puo' consegnare in un messaggio
 * (KBD_LINE_MAX). Era 256: bastava con i nomi 8.3, non basta piu' da
 * quando un nome ext2 puo' essere di 255 byte, perche' `cp <lungo> <dest>`
 * supera i 256. Un nome che si puo' creare ed elencare ma non digitare e'
 * un nome irraggiungibile per meta'. */
/* +0.001 a ogni modifica: `sh -version` la stampa. Vedi EX_VERSIONE in libc.h. */
#define SH_VERSIONE  "0.023"   /* 0.023: each command, and each pipeline, in a group of its own: Ctrl+C reaches all of it (L11); 0.022: a/file/x is "not found", not an error of its own (ENOTDIR, kernel 0.404); 0.021: '#' at a word start comments to the end of the line; 0.020: from the CD, with the boot logo, the desktop as root after avvio.sh (voce 150); 0.019: cat prints every file it is given; 0.018: HOME = / becomes /root for root, bare cd goes to HOME (voce 132); 0.017: history and editing on a pty */


/* ! LA RIGA DI `sh -c` NON E' UNA RIGA DIGITATA, e non puo' avere lo
 * stesso tetto. MAX_LINE e' tarato su quanto una persona puo' scrivere al
 * prompt; una ricetta di make e' costruita da un programma, e quella del
 * link di FreeBASIC — centoquarantacinque percorsi di oggetti — sono
 * seimila caratteri. Con 512 la si sarebbe TAGLIATA A META', e cio' che
 * resta di una riga di comando tagliata a meta' e' quasi sempre ancora un
 * comando valido: si sarebbe collegato un compilatore con meta' dei suoi
 * pezzi, e l'errore sarebbe uscito da `ld` parlando di simboli mancanti.
 *
 * 32768 e' lo stesso numero di SPAWN_ARENA_BYTES nel kernel: e' inutile
 * accettare qui una riga che la syscall rifiutera' dopo. */
#define MAX_CMDLINE 32768

/* ! THE TYPED LINE HAS THE SAME LIMIT (sh 0.014, 21 November 2026). It was
 * 512 here, 256 in the kernel's pty and in tty.drv, 512 in kbd: a command
 * pasted over telnet stopped at 255 characters, and exide's gcc line did
 * not fit. Now one number for the prompt, the history, the scripts and -c:
 * a line the kernel will spawn is a line that can be typed. The buffers sit
 * on the stack, whose pages are taken only when touched. */
#define MAX_LINE    MAX_CMDLINE

/* Che cosa e' un token, oltre a essere una parola.
 *
 * ! SERVE UN ARRAY A PARTE E NON BASTA GUARDARE LA STRINGA: dopo il
 * parsing, un `>` che era un operatore e un `">"` che era il nome di un
 * file sono la stessa identica stringa. La differenza — le virgolette —
 * l'ha gia' mangiata il tokenizzatore, ed e' l'unica cosa che distingue
 * «scrivi su un file» da «passa questo argomento». */
#define OP_NESSUNO  0
#define OP_OUT      1   /* >     stdout su file, troncando   */
#define OP_APP      2   /* >>    stdout su file, in coda     */
#define OP_IN       3   /* <     stdin da file               */
#define OP_ERR      4   /* 2>    stderr su file, troncando   */
#define OP_ERRAPP   5   /* 2>>   stderr su file, in coda     */
#define OP_ERR2OUT  6   /* 2>&1  stderr dove va stdout       */

/* =============================================================================
 * parse_line — da una riga a un vettore di token
 *
 * ! I TOKEN SI COPIANO IN `scratch` INVECE DI SPEZZARE LA RIGA IN LOCO, e
 * il cambio non e' di stile. Spezzare in loco vuol dire piantare un '\0' al
 * posto del separatore, e funziona finche' il separatore e' uno spazio —
 * che si puo' distruggere. Non funziona piu' con `ls>f`: li' il carattere
 * che chiude il token e' il `>`, cioe' il token SUCCESSIVO, e scriverci
 * sopra il terminatore del primo cancella il secondo. Con una copia il
 * problema non esiste, e in cambio la riga originale resta leggibile — cosa
 * che serve all'elenco dei job, che vuole il comando com'e' stato scritto.
 *
 * ! LE VIRGOLETTE SI TOLGONO OVUNQUE, NON SOLO IN TESTA. Prima si
 * riconoscevano solo se il token COMINCIAVA con una virgoletta, quindi
 * `-d 'FBSHA1="abc"'` — che e' come i makefile passano una macro con dentro
 * una stringa — arrivava al programma con gli apici attaccati. Il compilatore
 * riceveva un nome di macro che nessuno aveva scritto e falliva nominandolo.
 *
 * Ritorna il numero di token, oppure -1 se la riga e' malformata.
 * ============================================================================= */
static int parse_line(const char *line, char *scratch, uint32_t scratch_len,
                      char *argv[], int oper[], char *quotato,
                      uint32_t *usato, int max_args)
{
    const char *p = line;
    uint32_t    w = 0;          /* dove scriviamo dentro scratch */
    int         argc = 0;

    for (;;) {
        char virg = 0;
        int  op   = OP_NESSUNO;
        int  len  = 0;

        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;

        if (argc >= max_args) {
            print(CLR_YELLOW);
            println("sh: troppi argomenti in un comando solo");
            print(CLR_RESET);
            return -1;
        }

        /* --- Un operatore di redirezione e' un token per conto suo -------
         *
         * Si riconosce solo IN TESTA a un token, ed e' cio' che tiene fuori
         * dai guai `echo 2 > f`: li' il `2` e' seguito da uno spazio, quindi
         * quando il ciclo ci arriva `p[1]` non e' `>` e non c'e' nessun
         * operatore da vedere.
         *
         * ! COSTO DICHIARATO: `echo 12>f` qui vuol dire `echo 12 > f`,
         * mentre una shell Unix ci leggerebbe una redirezione del
         * descrittore 12. Descrittori diversi da 0, 1 e 2 non si
         * ridirigono, e fingere di capirli sarebbe peggio. */
        if      (p[0]=='2' && p[1]=='>' && p[2]=='&' && p[3]=='1')
                                                { op=OP_ERR2OUT; len=4; }
        else if (p[0]=='2' && p[1]=='>' && p[2]=='>') { op=OP_ERRAPP; len=3; }
        else if (p[0]=='2' && p[1]=='>')        { op=OP_ERR;    len=2; }
        else if (p[0]=='1' && p[1]=='>' && p[2]=='>') { op=OP_APP; len=3; }
        else if (p[0]=='1' && p[1]=='>')        { op=OP_OUT;    len=2; }
        else if (p[0]=='>' && p[1]=='>')        { op=OP_APP;    len=2; }
        else if (p[0]=='>')                     { op=OP_OUT;    len=1; }
        else if (p[0]=='<')                     { op=OP_IN;     len=1; }

        if (op != OP_NESSUNO) {
            argv[argc] = (char *)"";    /* l'operatore non ha un testo utile */
            oper[argc] = op;
            argc++;
            p += len;
            continue;
        }

        /* --- Una parola ------------------------------------------------- */
        argv[argc]   = scratch + w;
        oper[argc]   = OP_NESSUNO;
        /* ! SI ANNOTA SE IL TOKEN AVEVA DELLE VIRGOLETTE, e serve dopo:
         * `rm *.o` espande, `rm "*.o"` no. Dopo il parsing i due token sono
         * la stessa identica stringa — le virgolette le ha gia' mangiate
         * questo ciclo — quindi l'unico posto in cui la differenza esiste
         * ancora e' qui. Senza, non si potrebbe piu' nominare un file che
         * ha davvero un asterisco nel nome. */
        quotato[argc] = 0;
        argc++;

        for (;;) {
            char c = *p;

            if (c == '\0') break;

            if (virg) {
                if (c == virg) { virg = 0; p++; continue; }
                if (w + 1 >= scratch_len) goto troppo_lunga;
                scratch[w++] = c; p++;
                continue;
            }

            if (c == ' ' || c == '\t') break;
            if (c == '"' || c == '\'') {
                virg = c; p++;
                quotato[argc - 1] = 1;
                continue;
            }
            if (c == '>' || c == '<')  break;

            /* La barra rovesciata protegge il carattere che segue. Serve ai
             * nomi con dentro uno spazio quando le virgolette darebbero piu'
             * fastidio che aiuto, ed e' cio' che i makefile usano per
             * proteggere le virgolette stesse. */
            if (c == '\\' && p[1]) {
                if (w + 1 >= scratch_len) goto troppo_lunga;
                scratch[w++] = p[1]; p += 2;
                quotato[argc - 1] = 1;   /* `\*` e' un asterisco, non un jolly */
                continue;
            }

            if (w + 1 >= scratch_len) goto troppo_lunga;
            scratch[w++] = c; p++;
        }

        if (virg) {
            print(CLR_YELLOW);
            print("sh: manca la ");
            print(virg == '"' ? "virgoletta" : "apice");
            println(" di chiusura");
            print(CLR_RESET);
            return -1;
        }

        scratch[w++] = '\0';
    }

    argv[argc] = NULL;
    *usato = w;
    return argc;

troppo_lunga:
    print(CLR_YELLOW);
    println("sh: riga di comando troppo lunga");
    print(CLR_RESET);
    return -1;
}

/* Definita piu' in basso (il motore degli script sta vicino all'autoexec,
 * che e' il suo primo utente), ma serve al dispatch dei built-in qui
 * sopra. In un file solo l'ordine non puo' accontentare tutti.
 *
 * `obbligatorio` dice cosa fare se il file non si apre. L'autoexec che non
 * c'e' non e' un errore — la maggior parte dei sistemi non ne ha uno — ma
 * uno script NOMINATO DA CHI SCRIVE LA RIGA si', e tacere li' e' il modo
 * peggiore di fallire: la shell torna al prompt come se avesse eseguito
 * qualcosa. */
static int esegui_script(const char *nome, const char *etichetta,
                         int obbligatorio);

/* =============================================================================
 * Comandi built-in
 * ============================================================================= */

/* =============================================================================
 * L'AIUTO DI RISERVA, e nient'altro.
 *
 * L'aiuto vero e' /boot/help.txt, sfogliato da /bin/help: blocchi con
 * un'intestazione, `help ls` che mostra solo quello che serve, e lo
 * scorrimento su e giu'. Vedi bin/help/help.c.
 *
 * ! QUESTO SI VEDE SOLO SE /bin/help NON C'E'. Non e' un secondo elenco
 * da tenere aggiornato — sarebbe la solita coppia di liste che divergono,
 * ed e' proprio cio' che si e' voluto togliere. Dice il minimo per
 * muoversi e dove sta l'aiuto vero.
 *
 * ! SUL FLOPPY E' NORMALE FINIRE QUI dal 2 ottobre 2026: /bin/help e
 * /boot/help.txt stanno solo sul CD (il floppy era pieno). Avviando dal CD
 * c'e' l'aiuto vero; dal floppy, col CD montato, /cdrom/bin/help.
 * ============================================================================= */
static void cmd_help(void)
{
    print(CLR_YELLOW);
    println("/bin/help non c'e': questo e' l'aiuto di riserva.");
    print(CLR_WHITE);
    println("");
    println("L'aiuto completo sta sul CD: /bin/help, che legge /boot/help.txt.");
    println("Dal floppy, col CD montato: /cdrom/bin/help.");
    println("");
    print(CLR_CYAN);
    println("Per muoversi intanto:");
    print(CLR_WHITE);
    println("  ls [percorso]     elenca i file        cd [dir]   cambia directory");
    println("  cat [file]        mostra un file       pwd        dove sei");
    println("  env / export K=V  variabili            mount      i volumi montati");
    println("  jobs / fg [n]     i comandi con '&'    stack      i processi");
    println("  ver               versione e licenza   helpconfig i driver");
    println("  reboot / halt / poweroff               exit       termina la shell");
    println("");
    println("Un programma di /bin si lancia scrivendone il nome; quasi tutti");
    println("spiegano il proprio uso se lanciati senza argomenti.");
}

/* =============================================================================
 * helpconfig — come si accendono i driver
 *
 * ! MOSTRA LO STATO, NON SOLO LE ISTRUZIONI. Un elenco di comandi da dare
 * lo si trova gia' nel leggimi; quello che al prompt non si sa e' a che
 * punto si e' arrivati. Chiedere al registro IPC chi c'e' costa una
 * syscall per servizio e trasforma "ecco la procedura" in "sei qui".
 *
 * ! SI IMPAGINA A MANO. Lo schermo e' 80x25 e questo testo e' piu' lungo:
 * senza pause le prime pagine scorrerebbero via, cioe' proprio quelle che
 * spiegano da dove si comincia. Le pause stanno dove il discorso cambia
 * argomento, non ogni N righe: una pagina che si interrompe a meta' di un
 * elenco e' peggio di una piu' corta.
 * ============================================================================= */

/* Aspetta Invio. Ritorna 0 se si vuole smettere ('q'), 1 per continuare.
 *
 * ! LEGGE UNA RIGA, NON UN TASTO. La modalita' raw della tastiera
 * appartiene alla modifica della riga di comando; qui basta una lettura
 * normale, e il driver ci torna da solo (vedi kbd_proto.h). Una lettura
 * fallita — nessun servizio tastiera — vale "continua": meglio far
 * scorrere il testo che bloccare la shell su una pausa che nessuno puo'
 * sbloccare. */
static int hc_pausa(void)
{
    char riga[8];
    int  n;

    print(CLR_CYAN);
    print("  -- Invio per continuare, q per smettere --");
    print(CLR_WHITE);

    n = sh_read(STDIN, riga, sizeof(riga) - 1);
    print("\n");
    if (n <= 0) return 1;

    return (riga[0] != 'q' && riga[0] != 'Q');
}

/* Una riga di stato: "[ok] nome" oppure "[manca] nome". */
static void hc_stato(const char *servizio, const char *descrizione)
{
    int c = sh_ipc_lookup(servizio);

    print(c > 0 ? CLR_GREEN : CLR_YELLOW);
    print(c > 0 ? "  [ok]    " : "  [manca] ");
    print(CLR_WHITE);
    println(descrizione);
}

static void cmd_helpconfig(void)
{
    print(CLR_CYAN);
    println("Installare e configurare i driver");
    print(CLR_WHITE);
    println("");
    print(CLR_GREEN);
    println("  Se non vuoi leggere il resto: `hwconfig` guarda cosa c'e' nella");
    println("  macchina e scrive kernel.cfg e autoexec.sh da solo. Mostra tutto");
    println("  prima di chiedere, e mette da parte i file di adesso.");
    print(CLR_WHITE);
    println("");
    println("Un driver di EX-OS e' un programma come gli altri: sta in /dev,");
    println("si lancia dal prompt e gira in ring3. Se si pianta si rilancia,");
    println("e il resto del sistema non se ne accorge.");
    println("");
    println("  /dev/pci.drv &      lo lancia e lo lascia acceso ('&')");
    println("  jobs                mostra che e' ancora vivo");
    println("");
    print(CLR_YELLOW);
    println("  I driver di rete stanno SOLO sul CD di EX-OS, non sul floppy:");
    print(CLR_WHITE);
    println("  in 1.44 MB non ci stanno. Con il floppy da solo i comandi di");
    println("  rete ci sono ma non trovano niente da accendere.");
    println("");
    if (!hc_pausa()) return;

    print(CLR_CYAN);
    println("A che punto sei adesso");
    print(CLR_WHITE);
    println("");
    hc_stato(PCI_SERVIZIO,   "bus PCI          /dev/pci.drv &");
    hc_stato(NET_SERVIZIO_0, "scheda di rete   netdetect -c");
    hc_stato(IP_SERVIZIO,    "stack IP         /dev/ip.drv &");
    hc_stato(KBD_SERVICE_NAME, "tastiera         [modules] in /boot/kernel.cfg");
    println("");
    print(CLR_YELLOW);
    println("  Vanno accesi IN QUEST'ORDINE: ognuno serve al successivo.");
    print(CLR_WHITE);
    println("  Lanciarli tutti insieme fa fallire quelli dopo il primo per");
    println("  un motivo diverso da quello vero.");
    println("");
    println("  L'indirizzo IP non e' un servizio: si vede con 'ipcfg'.");
    println("");
    if (!hc_pausa()) return;

    print(CLR_CYAN);
    println("La rete, dal bus all'indirizzo");
    print(CLR_WHITE);
    println("");
    println("  /dev/pci.drv &      1. enumera il bus PCI");
    println("  netdetect -c        2. riconosce la scheda e avvia il driver");
    println("  /dev/ip.drv &       3. ARP, IPv4, ICMP, UDP, TCP");
    println("  dhcp                4. chiede indirizzo, maschera, gateway, DNS");
    println("");
    println("Senza un server DHCP l'indirizzo si mette a mano:");
    println("");
    println("  ipcfg -a 192.168.1.10 -m 255.255.255.0 -g 192.168.1.1");
    println("");
    println("Poi 'ping 8.8.8.8' e 'ftp 10.0.2.2 ls' funzionano.");
    println("");
    if (!hc_pausa()) return;

    print(CLR_CYAN);
    println("Quando non funziona");
    print(CLR_WHITE);
    println("");
    println("  netdetect           quali schede ci sono e quale driver vuole");
    println("                      ognuna. Se non compare niente, il bus PCI");
    println("                      non e' acceso oppure la scheda non c'e'.");
    println("  nettest -a IP       prova ARP: se risponde, la scheda");
    println("                      trasmette E riceve, e a ping manca solo");
    println("                      software.");
    println("  ipcfg               indirizzo e contatori. 'IP ricevuti' a");
    println("                      zero, 'scartati' o 'somme errate' che");
    println("                      salgono indicano tre punti diversi.");
    println("  ipcfg -r            tabella ARP: chi si e' fatto vedere.");
    println("");
    print(CLR_YELLOW);
    println("  Una NE2000 ISA non si trova da sola: va dichiarata.");
    print(CLR_WHITE);
    println("  Cercarla vorrebbe dire scrivere sulla sua porta di reset, e");
    println("  se li' c'e' un'altra scheda le si scrive addosso.");
    println("");
    println("  /dev/ne2k.drv -p 0x300 -q 3");
    println("");
    if (!hc_pausa()) return;

    print(CLR_CYAN);
    println("Farlo fare all'avvio");
    print(CLR_WHITE);
    println("");
    println("/boot/autoexec.sh: una riga = un comando, come se fosse");
    println("digitato. '#' commenta, '@' esegue senza stampare.");
    println("");
    println("  /dev/pci.drv &");
    println("  netdetect -c");
    println("  /dev/ip.drv &");
    println("  dhcp");
    println("");
    println("Lo esegue solo la shell della prima console.");
    println("");
    print(CLR_YELLOW);
    println("  Se un comando dell'autoexec si blocca: Alt+F2 da' sempre una");
    println("  shell pulita, e 'autoexec=0' in /boot/kernel.cfg lo salta.");
    print(CLR_WHITE);
    println("");
    println("La tastiera segue un'altra strada: e' un driver di avvio, e si");
    println("dichiara nella sezione [modules] di /boot/kernel.cfg. Senza,");
    println("il kernel serve la console con la tastiera interna di ripiego");
    println("e si perde la modalita' raw (niente frecce, niente gfedit).");
}

/* One write() for the whole line (see scrivi_insieme): 2 pointers per word. */
static void cmd_echo(int argc, char *argv[])
{
    const char *p[2 * 64 + 1];
    int i, n = 0;

    for (i = 1; i < argc; i++) {
        if (n >= 2 * 64) { scrivi_insieme(STDOUT, p, n); n = 0; }
        p[n++] = argv[i];
        if (i < argc - 1) p[n++] = " ";
    }
    p[n++] = "\n";
    scrivi_insieme(STDOUT, p, n);
}

static void cmd_cls(void)
{
    /* ESC[2J = cancella schermo, ESC[H = cursore a 0,0 */
    print("\x1B[2J\x1B[H");
}

static void cmd_pwd(void)
{
    char buf[256];
    int n = sh_getcwd(buf, sizeof(buf));
    if (n > 0) println(buf);
    else printerr("pwd: errore");
}

static void cmd_cd(int argc, char *argv[])
{
    /* bare cd: the profile, as POSIX says (voce 132; it went to /) */
    const char *casa = env_get("HOME");
    const char *path = (argc >= 2) ? argv[1] : (casa && casa[0] ? casa : "/");
    int ret = sh_chdir(path);
    if (ret < 0) {
        print("cd: ");
        print(path);
        printerr(": directory non trovata");
    }
}

static void cmd_env(void)
{
    uint32_t i;
    for (i = 0; i < g_env_count; i++) {
        println(g_env[i]);
    }
}

static void cmd_export(int argc, char *argv[])
{
    if (argc < 2) { printerr("export: uso: export CHIAVE=VALORE"); return; }
    char *eq = argv[1];
    while (*eq && *eq != '=') eq++;
    if (*eq != '=') { printerr("export: formato: CHIAVE=VALORE"); return; }
    *eq = '\0';
    env_set(argv[1], eq + 1);
    *eq = '=';   /* Ripristina */
}

/* =============================================================================
 * cmd_version — comandi `ver` e `version`
 *
 * Stampa la variabile globale g_os_version del kernel, recuperata con
 * SYS_VERSION. La shell non conosce nome, versione, autore o licenza: li
 * chiede, così incrementare EXOS_VERSION in kernel/include/version.h si
 * riflette qui senza ricompilare nulla di userspace concettualmente
 * (in pratica il floppy si ricostruisce comunque, ma non esiste una
 * seconda copia della stringa da tenere allineata).
 * ============================================================================= */
static void cmd_version(void)
{
    char     buf[256];
    uint32_t img = 0, hp = 0, pl = 0;
    int      n = sh_version(buf, sizeof(buf));

    if (n < 0) {
        printerr("version: il kernel non ha fornito l'identita' di sistema");
        return;
    }

    print(CLR_GREEN);
    println(buf);
    print(CLR_WHITE);

    /* Le stesse cose che dicono le finestre «Informazioni su» delle
     * applicazioni grafiche: nome, a cosa serve, chi l'ha scritta, e quanto
     * occupa. La shell non ha un menu, quindi il posto e' `ver`. */
    println("");
    println("Shell");
    println("L'interprete di comandi di EX-OS: pipe, redirezioni, lavori in");
    println("background, cronologia e completamento.");
    println("");
    println(EXINFO_AUTORE "  -  " EXINFO_EMAIL);
    println("");

    sh_memoria(&img, &hp, &pl);
    print("Memoria di questo programma: ");
    print_uint((img + hp + pl + 1023u) / 1024u);
    println(" KB");
    print("  programma ");   print_uint((img + 1023u) / 1024u);
    print(" KB, heap ");     print_uint((hp  + 1023u) / 1024u);
    print(" KB, pila ");     print_uint((pl  + 1023u) / 1024u);
    println(" KB");
    println("  (le librerie condivise non sono contate: sono di tutti)");
}

/* ! `uname` NON E' PIU' UN BUILT-IN, ed e' un programma: /bin/uname.
 *
 * Quello che c'era qui stampava una frase per una persona — «EX-OS version
 * 0.176 (x86 32-bit) - Copyright ...» — e andava bene finche' a leggerla
 * c'era una persona. Un makefile scrive `ifeq ($(shell uname),Linux)` e
 * confronta con UNA PAROLA: una frase non combacia con niente.
 *
 * ! E soprattutto: GNU make NON PASSA DALLA SHELL per un comando senza
 * metacaratteri, lo lancia diretto. Quindi `$(shell uname)` non poteva
 * vedere nessun built-in — cercava un eseguibile, e rispondeva «fork: file
 * o directory inesistente».
 *
 * Tenerli tutti e due avrebbe voluto dire che `uname` risponde due cose
 * diverse a seconda di chi lo chiama. La frase per le persone c'era gia'
 * altrove e c'e' ancora: si chiama `ver`. */

static void cmd_pid(void)
{
    int pid = sh_getpid();
    print("PID: ");
    print_uint((uint32_t)pid);
    print("\n");
}

static void cmd_sleep(int argc, char *argv[])
{
    if (argc < 2) { printerr("sleep: uso: sleep [millisecondi]"); return; }
    uint32_t ms = 0;
    const char *s = argv[1];
    while (*s >= '0' && *s <= '9') ms = ms * 10 + (uint32_t)(*s++ - '0');
    /* syscall sleep */
    __asm__ volatile (
        "int $0x80"
        :: "a"(SYS_SLEEP), "b"(ms)
        : "memory"
    );
}

/* =============================================================================
 * JOB CONTROL
 *
 * `comando &` non aspetta e ridà subito il prompt; `jobs` elenca ciò che
 * sta ancora girando; `fg [n]` riporta un job in primo piano e ne aspetta
 * la fine.
 *
 * Non c'è `bg`, e non è una dimenticanza: `bg` riprende un processo
 * SOSPESO, e per sospenderlo servirebbe un Ctrl+Z — cioè i segnali, che
 * EX-OS non ha. Un job qui o gira o è finito, non esiste lo stato in
 * mezzo.
 *
 * DOVE FINISCE L'OUTPUT. Un job in background scrive sulla stessa
 * console della shell, quindi le sue righe si mescolano al prompt. È il
 * comportamento di qualunque shell Unix, e la via d'uscita è la stessa:
 * se il programma ha bisogno dello schermo tutto per sé, si lancia su
 * un'altra console con Alt+Fn invece che con '&'.
 *
 * L'INPUT invece è protetto: sys_read su stdin restituisce la fine
 * dell'input a chi non è in primo piano. Senza, un job in background che
 * legge sostituirebbe la shell come lettore della tastiera e il prompt
 * non riceverebbe mai più una riga (vedi la guardia in sys_read).
 * ============================================================================= */
/* 16, not 8: a boot script with the network, USB, telnetd, automount and
 * wifid (@WIFI) starts nine jobs, and a script never reaches the prompt
 * where finished ones are collected. */
#define JOBS_MAX    16
#define JOB_CMD_LEN 48

typedef struct {
    int  in_use;
    int  pid;
    int  numero;                /* numero mostrato da 'jobs', 1-based */
    char cmd[JOB_CMD_LEN];
} Job;

static Job g_jobs[JOBS_MAX];
static int g_job_seq = 0;

static void job_aggiungi(int pid, const char *cmd)
{
    int i;

    for (i = 0; i < JOBS_MAX; i++) {
        if (g_jobs[i].in_use) continue;

        g_jobs[i].in_use = 1;
        g_jobs[i].pid    = pid;
        g_jobs[i].numero = ++g_job_seq;
        sh_strcpy(g_jobs[i].cmd, cmd, JOB_CMD_LEN);

        print("[");
        print_uint((uint32_t)g_jobs[i].numero);
        print("] ");
        print_uint((uint32_t)pid);
        print("\n");
        return;
    }

    printerr("jobs: tabella piena, il processo gira ma non e' elencato");
}

/* Cerca un job per numero. Con numero <= 0 restituisce il piu' recente,
 * che e' quello che 'fg' senza argomenti deve riprendere. */
static Job *job_trova(int numero)
{
    int i;
    Job *scelto = NULL;

    for (i = 0; i < JOBS_MAX; i++) {
        if (!g_jobs[i].in_use) continue;
        if (numero > 0) {
            if (g_jobs[i].numero == numero) return &g_jobs[i];
            continue;
        }
        if (!scelto || g_jobs[i].numero > scelto->numero) scelto = &g_jobs[i];
    }
    return scelto;
}

/* Raccoglie i job finiti e li annuncia. Chiamata a ogni prompt: è così
 * che si scopre che un job è terminato senza doverlo chiedere, ed è anche
 * l'unico modo di liberare lo slot di processo — un figlio terminato
 * resta ZOMBIE finché il padre non lo raccoglie (il reaper di init si
 * occupa solo degli orfani). */
static void job_raccogli(void)
{
    int i;

    for (i = 0; i < JOBS_MAX; i++) {
        int32_t status = 0;
        int     r;

        if (!g_jobs[i].in_use) continue;

        r = sh_waitpid(g_jobs[i].pid, &status, WNOHANG);

        if (r == 0) continue;            /* ancora in esecuzione */

        if (r > 0) {
            print("[");
            print_uint((uint32_t)g_jobs[i].numero);
            print("] terminato: ");
            print(g_jobs[i].cmd);
            print(" (codice ");
            print_int(status);
            print(")\n");
        } else {
            /* -ECHILD: qualcun altro l'ha gia' raccolto, o non e' mai
             * esistito. Lo slot va liberato comunque, o resterebbe a
             * mentire in 'jobs' per sempre. */
            print("[");
            print_uint((uint32_t)g_jobs[i].numero);
            print("] sparito: ");
            print(g_jobs[i].cmd);
            print("\n");
        }
        g_jobs[i].in_use = 0;
    }
}

static void cmd_jobs(void)
{
    int i, trovati = 0;

    job_raccogli();

    for (i = 0; i < JOBS_MAX; i++) {
        if (!g_jobs[i].in_use) continue;
        trovati++;
        print("[");
        print_uint((uint32_t)g_jobs[i].numero);
        print("] PID ");
        print_uint((uint32_t)g_jobs[i].pid);
        print("  ");
        print(g_jobs[i].cmd);
        print("\n");
    }

    if (trovati == 0) print("Nessun job in esecuzione.\n");
}

static void cmd_fg(int argc, char *argv[])
{
    int     numero = 0;
    Job    *j;
    int32_t status = 0;
    int     r;

    job_raccogli();

    if (argc >= 2) {
        const char *p = argv[1];
        if (*p == '%') p++;              /* si accetta anche "fg %2" */
        while (*p >= '0' && *p <= '9') numero = numero * 10 + (*p++ - '0');
        if (numero == 0) { printerr("fg: uso: fg [numero]"); return; }
    }

    j = job_trova(numero);
    if (!j) {
        printerr(argc >= 2 ? "fg: nessun job con quel numero"
                           : "fg: nessun job in esecuzione");
        return;
    }

    print(j->cmd);
    print("\n");

    /* La tastiera passa al job: da qui in poi e' lui a poter leggere da
     * stdin, e la shell — che comunque sta per bloccarsi in waitpid —
     * smette di essere il lettore legittimo. */
    sh_setfg(j->pid);
    r = sh_waitpid(j->pid, &status, 0);
    sh_setfg(sh_getpid());

    if (r < 0) printerr("fg: quel processo non esiste piu'");
    j->in_use = 0;
}

/* Lancia il figlio e ne aspetta la fine, oppure lo mette fra i job.
 *
 * In primo piano la tastiera passa al figlio per tutta la durata: e'
 * quello che permette a un programma interattivo di leggere da stdin
 * mentre la shell e' ferma in waitpid. Al ritorno la si riprende. */
static void avvia_figlio(int pid, int background, const char *cmdline)
{
    int32_t status;

    if (background) {
        job_aggiungi(pid, cmdline);
        return;
    }

    sh_setfg(pid);
    if (sh_waitpid(pid, &status, 0) >= 0) {
        /* ! `status` E' GIA' IL CODICE DI USCITA, non l'intero impacchettato
         * di Unix: EX-OS non consegna segnali, quindi il modo di finire e'
         * uno solo e il kernel ci scrive il numero e basta. Vedi il
         * commento su waitpid in lib/include/libc.h. */
        g_ultimo_stato = (int)status;
    }
    sh_setfg(sh_getpid());
}

/* Vero se `path` esiste ed e' un file che si puo' aprire. Una directory
 * non passa: il VFS la rifiuta con EISDIR (vedi kernel/fs/vfs.c), quindi
 * una cartella di nome `ls` dentro una voce del PATH non viene scambiata
 * per il comando. */
static int file_esiste(const char *path)
{
    int fd = syscall3(SYS_OPEN, (uintptr_t)path, 0, 0);
    if (fd < 0) return 0;
    syscall1(SYS_CLOSE, (uint32_t)fd);
    return 1;
}

/* Vero se `nome` contiene almeno una barra.
 *
 * ! E' QUESTA la condizione che decide se cercare nel PATH — non «inizia
 * con /», che e' cio' che si guardava fino ad agosto 2026. E' la regola di
 * execvp, ed e' la stessa che applica spawn_ex() in lib/libc.c: un nome
 * NUDO si cerca nel PATH, mentre qualunque cosa contenga una barra e' gia'
 * un percorso e si usa com'e', relativo alla directory corrente — a
 * risolverlo ci pensa resolve_path() nel kernel.
 *
 * Guardare solo il primo carattere faceva finire `./mioprog` nella
 * ricerca, e li' succedeva una delle due:
 *
 *   - nessuna voce del PATH aveva un omonimo, e il programma che stava
 *     nella directory corrente veniva dichiarato inesistente;
 *   - una ce l'aveva, e allora era peggio: `/bin/./mioprog` si riduce a
 *     `/bin/mioprog`, quindi partiva UN ALTRO PROGRAMMA con lo stesso
 *     nome, senza che niente lo segnalasse.
 *
 * Vale per `sotto/prog` esattamente come per `./prog`. */
static int ha_barra(const char *nome)
{
    while (*nome) if (*nome++ == '/') return 1;
    return 0;
}

/* ! GLI ALIAS CHE SUL FLOPPY NON CI SONO (@FLOPPY-PIENO, 28 settembre 2026).
 * whoami e' id, chown e' chmod: lo stesso binario, che guarda argv[0]. Sul CD
 * ci sono le copie; sul floppy no, perche' con loro non ci starebbe /bin/sh
 * (tools/mkfloppy.sh, ALIAS_SOLO_CD). Se il nome battuto non si trova, si
 * lancia l'originale e argv[0] resta quello battuto: il programma fa la cosa
 * giusta senza saperne niente. poweroff, reboot e halt non servono qui: per
 * la shell sono comandi interni. */
static const char *alias_di(const char *prog)
{
    if (sh_strcmp(prog, "whoami") == 0) return "id";
    if (sh_strcmp(prog, "chown")  == 0) return "chmod";
    return 0;
}

/* Compone in `dst` la prima voce del PATH sotto cui `prog` esiste
 * davvero. Ritorna 0 se l'ha trovato, -1 se nessuna voce combacia.
 *
 * ! SI CHIEDE «C'E'?», NON SI PROVA A LANCIARLO. Fino ad agosto 2026 il
 * ciclo chiamava spawn() su ogni voce e usava il fallimento come
 * risposta. Costava caro due volte: per ogni voce sbagliata il kernel
 * creava un processo, ci caricava sopra un ELF inesistente, lo uccideva e
 * lo raccoglieva; e siccome «file non trovato» era un LOG_ERROR — che
 * kernel.cfg stampa SEMPRE, qualunque sia loglevel — un comando battuto
 * male riempiva lo schermo di due righe rosse per voce del PATH, sei in
 * tutto, prima dell'unica riga che l'utente doveva leggere.
 *
 * E' lo stesso controllo che fa spawn_cerca_path() in lib/libc.c, dove la
 * ricerca e' sempre stata silenziosa. */
static int cerca_nel_path(const char *prog, char *dst, uint32_t dim)
{
    const char *p = env_get("PATH");

    if (!p || !*p) p = "/bin";

    while (*p) {
        uint32_t i = 0;

        while (*p && *p != ':' && i < dim - 64) dst[i++] = *p++;
        /* Voce piu' lunga del buffer: si scarta INTERA. Fermarsi a meta'
         * lascerebbe la coda a fare da voce successiva, e si cercherebbe
         * il comando in una cartella che nessuno ha scritto nel PATH. */
        while (*p && *p != ':') p++;
        if (*p == ':') p++;
        if (i == 0) continue;

        if (dst[i - 1] != '/') dst[i++] = '/';
        sh_strcpy(dst + i, prog, dim - i);

        if (file_esiste(dst)) return 0;
    }

    /* Un alias che qui non c'e': si cerca il programma di cui e' copia. */
    {
        const char *orig = alias_di(prog);
        if (orig) return cerca_nel_path(orig, dst, dim);
    }
    return -1;
}

/* Riferisce perche' `sh_spawn`/`sh_exec` ha detto di no su un percorso
 * che era stato trovato, e imposta lo stato d'uscita di conseguenza.
 *
 * I due codici sono la convenzione di ogni shell, e contano davvero da
 * quando esiste `sh -c`: chi chiama system() distingue cosi' un comando
 * che non c'e' (127) da un comando che c'e' e non parte (126) da un
 * comando partito e finito male (il suo codice). */
/* The ELF class of a file: 1 = 32 bit, 2 = 64 bit, 0 = not an ELF or not
 * readable. */
static int classe_elf(const char *path)
{
    unsigned char m[5];
    int fd = sh_open(path, 0), n;

    if (fd < 0) return 0;
    n = sh_read(fd, m, 5);
    sh_close(fd);
    if (n != 5 || m[0] != 0x7F || m[1] != 'E' || m[2] != 'L' || m[3] != 'F') return 0;
    return m[4];
}

static void spiega_avvio_fallito(const char *path, int err)
{
    if (err == -SH_ENOENT || err == -SH_ENOTDIR) {
        print("exec: comando non trovato: ");
        printerr(path);
        g_ultimo_stato = 127;
        return;
    }
    print("exec: ");
    print(path);
    if (err == -SH_EACCES) {
        /* ! IL RIMEDIO SI DICE, E DEV'ESSERE UN COMANDO CHE ESISTE. La prima
         * versione suggeriva `ls -l` per guardare i permessi: `ls` di EX-OS
         * l'opzione -l non ce l'ha, e un consiglio che non si puo' seguire e'
         * peggio di nessun consiglio. */
        printerr(": non hai il permesso di eseguirlo");
        print("      Se il file e' tuo:  chmod 755 ");
        printerr(path);
    } else if (err == -SH_ENOEXEC && classe_elf(path) == 1 && sizeof(void *) == 8) {
        printerr(": e' un programma a 32 bit, questo sistema e' a 64");
    } else if (err == -SH_ENOEXEC && classe_elf(path) == 2 && sizeof(void *) == 4) {
        printerr(": e' un programma a 64 bit, questo sistema e' a 32");
    } else {
        printerr(err == -SH_ENOEXEC ? ": non e' un programma eseguibile"
                                    : ": impossibile avviarlo");
    }
    g_ultimo_stato = 126;
}

/* =============================================================================
 * run_program — trova il programma, lo lancia, e decide chi lo aspetta.
 *
 * `extra` puo' essere NULL: allora il figlio riceve solo l'ambiente. Se c'e',
 * porta anche le redirezioni — un file aperto dalla shell, o un'estremita' di
 * pipe — e questa funzione non ne sa niente: le ha gia' preparate chi chiama.
 *
 * `pid_out` distingue i due modi di lanciare:
 *
 *   NULL      si aspetta la fine qui dentro (o si mette fra i job): e' il
 *             comportamento di un comando semplice.
 *   non NULL  ci si scrive il PID e si torna SUBITO. E' cio' che serve a una
 *             pipe, dove tutti gli anelli devono girare INSIEME: aspettare il
 *             primo prima di lanciare il secondo sarebbe uno stallo garantito
 *             appena il primo scrive piu' di quanto la pipe tiene in pancia.
 *
 * ! NON C'E' PIU' NESSUNA COPIA DI argv. Fino ad agosto 2026 qui c'era un
 * `char *spawn_argv[32]` con dentro un `spawn_argc < 31`: gli argomenti oltre
 * il trentunesimo sparivano in silenzio, un livello sopra il kernel che
 * proprio quel troncamento aveva smesso di fare. argv[] arriva gia'
 * NULL-terminato da parse_line e si passa com'e'.
 *
 * ! argv[0] E' IL PERCORSO TROVATO, NON IL NOME SCRITTO, e va lasciato cosi'.
 * Una shell Unix ci mette il nome com'e' stato battuto; qui ci va il percorso
 * intero perche' GCC e FreeBASIC CALCOLANO IL PROPRIO PREFISSO da argv[0] —
 * «la directory dell'eseguibile meno bin» — ed e' da li' che ritrovano cc1,
 * libexec, i propri header e le proprie librerie. Con il nome nudo dovrebbero
 * ricercarsi nel PATH per sapere dove sono, e il giorno che quella ricerca
 * trovasse un omonimo prima di loro, il compilatore userebbe i pezzi di un
 * altro. Vedi il commento sull'albero /exos nella regola del CD, nel Makefile.
 * ============================================================================= */
/* =============================================================================
 * LE ASSOCIAZIONI ALLA SHELL (29 settembre 2026, @ASSOCIAZIONI)
 *
 * Un file che esiste ma non e' un programma (ENOEXEC) si apre col programma
 * che /exwin/lib/tipi.txt associa alla sua estensione — la stessa regola del
 * file manager e della scrivania (ex_open_file nel toolkit). Ma la shell sta
 * in modo testo: un programma di ExWin da qui non parte. Allora:
 *   - se tipi.txt ha un programma, lo si DICE («si apre con ... dentro
 *     ExWin») invece di lanciarlo nel vuoto;
 *   - altrimenti — un testo, come per ExWin — si apre con l'editor di testo
 *     della console, gfedit, cercato nel PATH.
 * ! Letto qui a mano: la shell non ha la libc, e la regola e' dieci righe.
 * ============================================================================= */
static void run_program(const char *prog, int argc, char *argv[],
                        int background, const char *cmdline,
                        SpawnExtra *extra, int *pid_out);

static int tipi_programma_sh(const char *e, char *out, uint32_t max)
{
    static char buf[4096];
    static const char *const dove[2] = { "/exwin/lib/tipi.txt", "/cdrom/exwin/lib/tipi.txt" };
    int  fd = -1, n, i;
    char *riga, *fine;
    uint32_t le = sh_strlen(e);

    if (!e[0]) return 0;
    for (i = 0; i < 2 && fd < 0; i++) fd = syscall3(SYS_OPEN, (uintptr_t)dove[i], 0, 0);
    if (fd < 0) return 0;
    n = sh_read(fd, buf, sizeof(buf) - 1);
    syscall1(SYS_CLOSE, (uint32_t)fd);
    if (n <= 0) return 0;
    buf[n] = '\0';

    for (riga = buf; riga && *riga; riga = fine) {
        char *barra = 0, *p;

        for (fine = riga; *fine && *fine != '\n'; fine++) if (*fine == '|' && !barra) barra = fine;
        if (*fine) *fine++ = '\0'; else fine = 0;
        if (riga[0] == '#' || !barra) continue;
        *barra = '\0';
        for (p = riga; *p; ) {
            uint32_t k = 0;
            while (*p == ' ' || *p == '\t') p++;
            while (k < le && p[k] == e[k]) k++;
            if (k == le && (p[le] == ' ' || p[le] == '\t' || p[le] == '\0')) {
                char *q = barra + 1;
                uint32_t l;
                while (*q == ' ' || *q == '\t') q++;
                sh_strcpy(out, q, max);
                l = sh_strlen(out);
                while (l > 0 && (out[l - 1] == ' ' || out[l - 1] == '\r' || out[l - 1] == '\t')) out[--l] = '\0';
                return out[0] != '\0';
            }
            while (*p && *p != ' ' && *p != '\t') p++;
        }
    }
    return 0;
}

/* 1 when the file can be read and does not start with \177ELF. */
static int non_e_elf(const char *path)
{
    char m[4];
    int  fd = sh_open(path, 0), n;

    if (fd < 0) return 0;
    n = sh_read(fd, m, 4);
    sh_close(fd);
    return n >= 0 && !(n == 4 && m[0] == 0x7F && m[1] == 'E' && m[2] == 'L' && m[3] == 'F');
}

static int apri_associato(const char *path, int background, const char *cmdline,
                          SpawnExtra *extra, int *pid_out)
{
    const char *nome = path, *punto = 0, *p;
    char        e[12], prog[200];
    uint32_t    k = 0;
    char       *av[3];
    char        percorso[PATH_MAX_SH];

    for (p = path; *p; p++) if (*p == '/') nome = p + 1;
    for (p = nome; *p; p++) if (*p == '.') punto = p;
    e[0] = '\0';
    if (punto && punto != nome) {
        for (p = punto + 1; *p && k + 1 < sizeof(e); p++, k++)
            e[k] = (*p >= 'A' && *p <= 'Z') ? (char)(*p + 32) : *p;
        e[k] = '\0';
    }
    if (tipi_programma_sh(e, prog, sizeof(prog))) {
        print("exec: ");
        print(path);
        print(": si apre con ");
        print(prog);
        printerr(", dentro ExWin (exwin)");
        g_ultimo_stato = 126;
        if (pid_out) *pid_out = -1;
        return 1;
    }
    if (cerca_nel_path("gfedit", percorso, PATH_MAX_SH) != 0) return 0;
    sh_strcpy(percorso, path, sizeof(percorso));      /* l'argomento, non il programma */
    av[0] = (char *)"gfedit";
    av[1] = percorso;
    av[2] = 0;
    run_program("gfedit", 2, av, background, cmdline, extra, pid_out);
    return 1;
}

static void run_program(const char *prog, int argc, char *argv[],
                        int background, const char *cmdline,
                        SpawnExtra *extra, int *pid_out)
{
    char        path[PATH_MAX_SH];
    char        nome_alias[PATH_MAX_SH];
    const char *da_lanciare = prog;
    const char *argv0 = 0;
    SpawnExtra  solo_ambiente;
    int         pid;

    (void)argc;

    if (!ha_barra(prog)) {
        if (cerca_nel_path(prog, path, PATH_MAX_SH) != 0) {
            print("exec: comando non trovato: ");
            printerr(prog);
            g_ultimo_stato = 127;
            if (pid_out) *pid_out = -1;
            return;
        }
        da_lanciare = path;

        /* ! UN ALIAS SI PRESENTA COL SUO NOME: trovato /bin/id per `whoami`,
         * argv[0] e' "/bin/whoami" — un percorso che non esiste, ma id guarda
         * solo la parte finale, ed e' quella che decide cosa fa. Con
         * "/bin/id" whoami si comportava da id (visto in QEMU). */
        if (alias_di(prog)) {
            uint32_t i = sh_strlen(path);
            while (i > 0 && path[i - 1] != '/') i--;
            sh_strcpy(nome_alias, path, i + 1);
            sh_strcpy(nome_alias + i, prog, PATH_MAX_SH - i);
            argv0 = nome_alias;
        }
    }

    /* Senza redirezioni resta comunque una cosa da passare: l'ambiente.
     * Vedi env_eredita — un anello della catena che lo azzera fa girare il
     * comando in fondo con il PATH di kernel.cfg invece che con quello che
     * il padre aveva preparato. */
    if (extra == NULL) {
        solo_ambiente.magia    = SPAWN_EXTRA_MAGIA;
        solo_ambiente.envp     = env_vettore();
        solo_ambiente.n_azioni = 0;
        solo_ambiente.flag     = 0;
        extra = &solo_ambiente;
    }
    /* (@EXTASKBAR) a job started with '&' is a background one: while
     * extaskbar runs, what it prints goes there instead of the screen */
    if (background) extra->flag |= SPAWN_F_SOTTOFONDO;
    else            extra->flag &= ~SPAWN_F_SOTTOFONDO;
    extra->flag &= ~(SPAWN_F_GRUPPO | SPAWN_F_GRUPPO_STESSO);
    if (g_gruppi) extra->flag |= SPAWN_F_GRUPPO | (g_anello > 0 ? SPAWN_F_GRUPPO_STESSO : 0u);

    /* ! THE CONTENT IS LOOKED AT BEFORE THE SPAWN, not only after it fails:
     * the kernel's loader logs every non-ELF file it is handed as an error
     * ("ELF: magic non valido", twice), and opening a text file is not an
     * error. A file that cannot be read goes on to the spawn, which says why. */
    if (non_e_elf(da_lanciare) &&
        apri_associato(da_lanciare, background, cmdline, extra, pid_out))
        return;

    /* argv[0] diventa il percorso per la durata della spawn e torna com'era
     * subito dopo: chi ci ha passato l'array lo riusa per l'elenco dei job e
     * per i messaggi d'errore, e se lo ritroverebbe cambiato sotto. */
    {
        char *argv0_scritto = argv[0];

        argv[0] = (char *)(argv0 ? argv0 : da_lanciare);
        pid = sh_spawn_ex(da_lanciare, argc, argv, extra);
        argv[0] = argv0_scritto;
    }

    if (pid > 0) {
        if (pid_out) { *pid_out = pid; return; }
        avvia_figlio(pid, background, cmdline);
        return;
    }

    /* ! UN FILE CHE NON E' UN PROGRAMMA SI APRE COL SUO (29 settembre 2026,
     * @ASSOCIAZIONI): `nota.txt` battuto alla shell apre l'editor.
     * ! BUT NOT AN ELF THE KERNEL REFUSED (25 October 2026): a 32-bit program
     * on the 64-bit kernel is ENOEXEC too, and it went to gfedit. In a telnet
     * session gfedit reads the machine's own keyboard, never the pty: the
     * session stayed stuck in it and kept a pty when the client left. A
     * non-ELF was already sent to its program before the spawn. */
    if (pid == -SH_ENOEXEC && classe_elf(da_lanciare) == 0 &&
        apri_associato(da_lanciare, background, cmdline, extra, pid_out))
        return;

    /* Il file c'era e lo spawn e' fallito lo stesso: il motivo e' un
     * altro e va detto com'e'. Prima si passava alla voce successiva del
     * PATH e si finiva per dire «comando non trovato» di un binario che
     * esiste — mandando a cercare il guasto dove non era. */
    spiega_avvio_fallito(da_lanciare, pid);
    if (pid_out) *pid_out = -1;
}

static void run_program_replace(const char *prog, int argc, char *argv[])
{
    char        path[PATH_MAX_SH];
    const char *da_lanciare = prog;
    int         ret;

    (void)argc; (void)argv;

    if (!ha_barra(prog)) {
        if (cerca_nel_path(prog, path, PATH_MAX_SH) != 0) {
            print("exec: comando non trovato: ");
            printerr(prog);
            g_ultimo_stato = 127;
            return;
        }
        da_lanciare = path;
    }

    /* Se ha successo non torna: l'immagine di questo processo e' stata
     * sostituita. Qui ci si arriva solo avendo fallito. */
    ret = sh_exec(da_lanciare);
    spiega_avvio_fallito(da_lanciare, ret);
}

static void cmd_exec(int argc, char *argv[])
{
    if (argc < 2) { printerr("exec: uso: exec [programma]"); return; }
    run_program_replace(argv[1], argc - 1, argv + 1);
}

/* -----------------------------------------------------------------------------
 * cat
 *
 * ! SENZA NOME DI FILE LEGGE DA stdin, ed e' cio' che lo rende utilizzabile in
 * una pipe. Prima chiedeva per forza un nome, quindi `hello | cat` rispondeva
 * «uso: cat [file]» — e sembrava un difetto della pipe, mentre la pipe era
 * costruita bene: la shell mette un builtin in fondo a una pipeline dentro un
 * `/bin/sh -c` figlio, che il descrittore 0 ce l'ha giusto. Era cat a non
 * guardarlo.
 * --------------------------------------------------------------------------- */
static int stdin_e_console(void);       /* definita piu' sotto, vedi il ciclo del prompt */

static void cmd_cat(int argc, char *argv[])
{
    char buf[512];
    int  fd, n;

    if (argc < 2) {
        /* ! MA SOLO SE stdin NON E' LA CONSOLE. Battuto al prompt, un `cat`
         * senza argomenti si metterebbe a leggere la tastiera per sempre, e
         * senza Ctrl+C non se ne uscirebbe piu': la console resterebbe muta e
         * sembrerebbe bloccata. Dietro una pipe quella domanda non esiste,
         * perche' la pipe finisce. E' la stessa prova che fa riga_modifica(),
         * e per la stessa ragione. */
        if (stdin_e_console()) { printerr("cat: uso: cat [file]"); return; }

        while ((n = sh_read(STDIN, buf, sizeof(buf))) > 0)
            sh_write(STDOUT, buf, (uint32_t)n);
        return;
    }

    /* (0.019) every file, as POSIX: until 0.018 `cat a b` printed a alone */
    for (int k = 1; k < argc; k++) {
    fd = syscall3(SYS_OPEN, (uintptr_t)argv[k], 0, 0);
    if (fd < 0) {
        /* (0.015) the real reason and status 1: until 0.014 a /boot/ombra
         * refused to a user said "file non trovato" and $? was 0 */
        print("cat: ");
        print(argv[k]);
        printerr(fd == -SH_EACCES ? ": permesso negato" :
                 fd == -SH_ENOENT ? ": file non trovato" : ": non si apre");
        g_ultimo_stato = 1;
        continue;
    }

    /* Leggi e stampa a blocchi */
    while ((n = sh_read(fd, buf, sizeof(buf))) > 0) {
        sh_write(STDOUT, buf, (uint32_t)n);
    }

    syscall1(SYS_CLOSE, (uint32_t)fd);
    }
}

static void cmd_reboot(void)
{
    syscall1(SYS_REBOOT, EXOS_RB_RESTART);
    printerr("reboot: non da qui. Vedi `poweroff`: da una sessione remota non "
             "si riavvia la macchina di qualcun altro.");
}

/* =============================================================================
 * cmd_halt / cmd_poweroff / cmd_reboot
 *
 * BUG CORRETTO (luglio 2026): queste funzioni eseguivano direttamente
 * `cli; hlt` (halt) e `inb`/`outb` sulla porta 0x64 (reboot). Sono
 * istruzioni PRIVILEGIATE e la shell gira in ring3: sollevavano #GP, che
 * il kernel — non avendo un handler per quel vettore — trasformava in
 * KERNEL PANIC. Da cui "halt mostra un kernel panic". Anche `reboot` era
 * rotto nello stesso modo, solo che il panic arrivava dopo.
 *
 * Ora la sequenza sta nel kernel (SYS_REBOOT -> kernel/arch/x86/power.c),
 * che oltre a poter eseguire quelle istruzioni sincronizza il filesystem
 * — cosa che dalla shell non era comunque possibile fare.
 * ============================================================================= */
static void cmd_poweroff(void)
{
    /* Non stampa nulla: da qui in poi parla il kernel, che ha il conto
     * alla rovescia e l'esito della sincronizzazione. */
    syscall1(SYS_REBOOT, EXOS_RB_POWEROFF);

    /* ! IL RIFIUTO SI SPIEGA, ALTRIMENTI SEMBRA UN GUASTO. Il kernel ne dice
     * di no per un motivo solo: una sessione remota non spegne la macchina di
     * chi ci sta lavorando davanti. Detto cosi' e' una regola; detto «ha
     * rifiutato» e' un difetto da segnalare. */
    printerr("poweroff: non da qui. Lo spegnimento lo puo' chiedere root, "
             "oppure chi e' a una console di questa macchina - non una "
             "sessione remota.");
}

static void cmd_halt(void)
{
    syscall1(SYS_REBOOT, EXOS_RB_HALT);
    printerr("halt: non da qui. Vedi `poweroff`: da una sessione remota non "
             "si ferma la macchina di qualcun altro.");
}

/* =============================================================================
 * terminale_sano — the modes of the terminal back to normal before the prompt
 *
 * ! A PROGRAM THAT DIES IN RAW MODE LEAVES THE TERMINAL MUTE (kernel 0.279,
 * termios): no echo, no lines, and the next command typed blind. Every Unix
 * shell puts the modes back when it takes the terminal again; this one does
 * it here, on the console and on a pty, and only if something is off — the
 * kernel's copy of «stty sane». Same layout as PtyTermios (kernel/include/
 * pty.h) and struct termios; the shell calls the syscalls directly.
 * ============================================================================= */
typedef struct {
    uint32_t c_iflag, c_oflag, c_cflag, c_lflag;
    uint8_t  c_cc[20];
} ShTermios;

static void terminale_sano(void)
{
    ShTermios t;
    const uint32_t L = 0x0001 | 0x0002 | 0x0008 | 0x0010 | 0x0020;  /* ISIG ICANON ECHO ECHOE ECHOK */

    if (syscall3(SYS_IOCTL, (uint32_t)STDIN, 0x5401 /* TCGETS */, (uintptr_t)&t) != 0) return;
    if ((t.c_lflag & L) == L && (t.c_iflag & 0x0100) && (t.c_oflag & 0x0005) == 0x0005) return;
    t.c_iflag = (t.c_iflag & ~(uint32_t)(0x0040 | 0x0080)) | 0x0100;        /* ICRNL */
    t.c_oflag |= 0x0005;                                                   /* OPOST ONLCR */
    t.c_lflag |= L;
    t.c_cc[6] = 1;  t.c_cc[5] = 0;                                         /* VMIN VTIME */
    if (!t.c_cc[0]) t.c_cc[0] = 3;
    if (!t.c_cc[4]) t.c_cc[4] = 4;
    syscall3(SYS_IOCTL, (uint32_t)STDIN, 0x5402 /* TCSETS */, (uintptr_t)&t);
}

/* =============================================================================
 * Prompt
 * ============================================================================= */
static void print_prompt(void)
{
    char cwd[128];
    sh_getcwd(cwd, sizeof(cwd));

    print(CLR_GREEN);
    print("ex-os");
    print(CLR_WHITE);
    print(":");
    print(CLR_CYAN);
    print(cwd);
    print(CLR_WHITE);
    print("> ");
}

/* =============================================================================
 * Banner di avvio shell
 * ============================================================================= */
/* Nome/versione/autore vengono dall'ambiente, che env_init() ha appena
 * popolato da /boot/kernel.cfg: modificare OSNAME nel file cambia davvero
 * quello che si legge qui. env_get() non ritorna mai NULL per queste
 * chiavi (env_init garantisce sempre un fallback), ma il controllo resta
 * perché print() su NULL sarebbe un fault in ring3. */
static void print_banner(void)
{
    const char *osname = env_get("OSNAME");
    const char *osver  = env_get("OSVER");
    const char *author = env_get("AUTHOR");

    if (!osname) osname = "EX-OS";
    if (!osver)  osver  = "?";
    if (!author) author = "Graziano Falcone";

    print(CLR_CYAN);
    println("  ============================================");
    print("   "); print(osname);
    print(" - Extensible Operating System v"); print(osver); print("\n");
    print("   Copyright (C) 2025 "); print(author); print("\n");
    println("   <exagonx@hotmail.com>");
    println("   Licenza: GNU GPL v2");
    println("  ============================================");
    print(CLR_WHITE);
    println("  Digita 'help' per l'elenco dei comandi.\n");
}

/* Vero se `nome` finisce in «.sh»: e' un file di comandi, non un programma.
 *
 * ! STA IN UNA FUNZIONE PERCHE' I POSTI CHE LO CHIEDONO SONO DUE, e finche'
 * erano due copie del confronto ne e' esistita una sola: esegui_builtin
 * sapeva eseguire uno script, e_builtin non sapeva che fosse roba sua, e
 * siccome e' e_builtin a decidere chi entra in esegui_builtin, quel ramo non
 * si e' mai raggiunto. Battere `prova.sh` rispondeva «comando non trovato»
 * mentre `source prova.sh` funzionava — cioe' il motore c'era e la porta
 * era murata. Adesso la domanda e' una sola e la rispondono nello stesso
 * modo per costruzione. */
static int e_script(const char *nome)
{
    int l = 0;

    while (nome[l]) l++;
    return (l > 3 && nome[l-3] == '.' && nome[l-2] == 's' && nome[l-1] == 'h');
}

/* Esegue uno script NOMINATO SULLA RIGA DI COMANDO — `prova.sh` battuto, o
 * `source prova.sh`.
 *
 * ! SI CERCA DOVE SI E' E POI NEL PATH, in quest'ordine. Un file di comandi
 * lo si scrive quasi sempre nella cartella in cui si sta lavorando, e li'
 * lo cerca chi lo batte; ma /bin puo' contenerne (l'installazione ne mette),
 * e un nome nudo che sta nel PATH deve poter partire come qualunque altro
 * comando. L'ordine e' l'opposto di quello dei programmi apposta: per un
 * ELF la cartella corrente non si guarda affatto — e' la regola di execvp,
 * vedi ha_barra — mentre per uno script la si guarda per prima, perche' li'
 * il rischio di lanciare un omonimo al posto giusto non esiste: chi scrive
 * `prova.sh` nella propria cartella intende quel file.
 *
 * Un nome con una barra dentro e' gia' un percorso e si usa com'e'. */
static int esegui_script_nominato(const char *nome)
{
    char percorso[PATH_MAX_SH];

    if (!ha_barra(nome) && !file_esiste(nome) &&
        cerca_nel_path(nome, percorso, PATH_MAX_SH) == 0)
        return esegui_script(percorso, nome, 1);

    return esegui_script(nome, nome, 1);
}

/* =============================================================================
 * Esegue UN comando semplice: i built-in, oppure un programma.
 *
 * ! ESTRATTA DAL CICLO PRINCIPALE, e non per eleganza: serviva un secondo
 * chiamante. L'autoexec deve eseguire i comandi ESATTAMENTE come li
 * esegue chi li digita — stessi built-in, stesse virgolette, stesso '&'
 * per il background. Riscrivere un secondo interprete accanto al primo
 * avrebbe significato due comportamenti che divergono al primo comando
 * che si aggiunge da una parte sola.
 *
 * ! RICEVE argv GIA' FATTO, non la riga. Sopra di lei ci sono adesso tre
 * strati — sequenze, pipe, redirezioni — e ognuno consuma un pezzo di
 * sintassi prima di passare oltre. Questa e' l'ultima fermata: qui non ci
 * sono piu' operatori, solo un comando e i suoi argomenti.
 *
 * Ritorna 0 normalmente, -1 se il comando era `exit`.
 * ============================================================================= */
/* =============================================================================
 * test and [ (sh 0.010): 0 true, 1 false, 2 a mistake (said on stderr)
 *
 *   -e F  exists          -f F  a file         -d F  a directory
 *   -s F  more than 0 B   -x F  executable (a file with an x bit, or on a
 *                               volume without permissions any file)
 *   -n S  not empty       -z S  empty          S     not empty
 *   S1 = S2   S1 != S2    N1 -eq -ne -lt -le -gt -ge N2 (whole numbers)
 *   ! EXPR                the opposite
 * Not there: -a, -o, parentheses (POSIX marks them obsolescent), -r -w
 * (there are no users to ask about: root can do both).
 * ============================================================================= */
static int nome_var_car(char c, int primo);     /* with the variables, further down */
/* kernel/include/syscall.h Stat (0.339): 56 bytes on 32 and 64 bit */
typedef struct {
    unsigned long long dim;
    long long mtime, atime, ctime;
    uint32_t ident, nlink, modo, uid, gid;
    uint16_t attr, riserva;
} ShStat;
typedef struct { uint16_t modo, uid, gid; } ShStatPerm;
#define SYS_STATPERM_SH 253

static int test_numero(const char *s, int32_t *v)
{
    int32_t n = 0, segno = 1;

    if (*s == '-') { segno = -1; s++; }
    if (!*s) return 0;
    for (; *s; s++) {
        if (*s < '0' || *s > '9') return 0;
        n = n * 10 + (*s - '0');
    }
    *v = n * segno;
    return 1;
}

static int test_errore(const char *cosa, const char *chi)
{
    print("test: ");
    print(cosa);
    printerr(chi);
    return 2;
}

/* argv without the command name (and without the `]`) */
static int test_valuta(int n, char **a)
{
    if (n == 0) return 1;
    if (a[0][0] == '!' && a[0][1] == 0) {
        int r = test_valuta(n - 1, a + 1);
        return r == 2 ? 2 : !r;
    }
    if (n == 1) return a[0][0] ? 0 : 1;
    if (n == 2) {
        const char *op = a[0], *x = a[1];
        ShStat st;
        int r;

        if (sh_strcmp(op, "-n") == 0) return x[0] ? 0 : 1;
        if (sh_strcmp(op, "-z") == 0) return x[0] ? 1 : 0;
        r = syscall2(SYS_STAT, (uintptr_t)x, (uintptr_t)&st);
        if (sh_strcmp(op, "-e") == 0) return r == 0 ? 0 : 1;
        if (sh_strcmp(op, "-f") == 0) return (r == 0 && !(st.attr & 0x50)) ? 0 : 1;
        if (sh_strcmp(op, "-d") == 0) return (r == 0 && (st.attr & 0x10)) ? 0 : 1;
        if (sh_strcmp(op, "-s") == 0) return (r == 0 && st.dim > 0) ? 0 : 1;
        if (sh_strcmp(op, "-x") == 0) {
            ShStatPerm sp;

            if (r != 0 || (st.attr & 0x50)) return 1;
            if (syscall3(SYS_STATPERM_SH, (uintptr_t)x, (uintptr_t)&sp, sizeof(sp)) != 0) return 1;
            return (sp.modo == 0 || (sp.modo & 0111)) ? 0 : 1;
        }
        return test_errore("operatore sconosciuto: ", op);
    }
    if (n == 3) {
        const char *op = a[1];
        int32_t x, y;

        if (sh_strcmp(op, "=") == 0 || sh_strcmp(op, "==") == 0)
            return sh_strcmp(a[0], a[2]) == 0 ? 0 : 1;
        if (sh_strcmp(op, "!=") == 0) return sh_strcmp(a[0], a[2]) != 0 ? 0 : 1;
        if (op[0] == '-') {
            if (!test_numero(a[0], &x)) return test_errore("non e' un numero intero: ", a[0]);
            if (!test_numero(a[2], &y)) return test_errore("non e' un numero intero: ", a[2]);
            if (sh_strcmp(op, "-eq") == 0) return x == y ? 0 : 1;
            if (sh_strcmp(op, "-ne") == 0) return x != y ? 0 : 1;
            if (sh_strcmp(op, "-lt") == 0) return x <  y ? 0 : 1;
            if (sh_strcmp(op, "-le") == 0) return x <= y ? 0 : 1;
            if (sh_strcmp(op, "-gt") == 0) return x >  y ? 0 : 1;
            if (sh_strcmp(op, "-ge") == 0) return x >= y ? 0 : 1;
        }
        return test_errore("operatore sconosciuto: ", op);
    }
    return test_errore("troppi argomenti (-a, -o e le parentesi non ci sono): ", a[0]);
}

static int cmd_test(int argc, char **argv)
{
    if (argv[0][0] == '[') {
        if (argc < 2 || sh_strcmp(argv[argc - 1], "]") != 0)
            return test_errore("manca la ] di chiusura", "");
        argc--;
    }
    return test_valuta(argc - 1, argv + 1);
}

/* NOME=valore: a name of letters, digits and _, not starting with a digit */
static int e_assegnamento(const char *s)
{
    int i;

    if (!nome_var_car(s[0], 1)) return 0;
    for (i = 1; s[i] && s[i] != '='; i++) if (!nome_var_car(s[i], 0)) return 0;
    return s[i] == '=';
}

static int esegui_builtin(int argc, char **argv, int background,
                          const char *cmdline)
{
    if (argc <= 0) return 0;

    /* Dispatch comandi built-in */
    const char *cmd = argv[0];

    /* ! UNO SCRIPT SI ESEGUE, NON SI LANCIA. `source` non e' un
     * eseguibile: i comandi devono girare in QUESTA shell, altrimenti un
     * `cd` o un `export` dentro lo script sparirebbero insieme al
     * processo figlio — che e' il motivo per cui `source` esiste anche
     * sulle shell vere. */
    if (sh_strcmp(cmd, "source") == 0) {
        if (argc < 2) { printerr("uso: source <file.sh>"); return 0; }
        return esegui_script_nominato(argv[1]);
    }

    /* ! UN NOME CHE FINISCE IN .sh E' UNO SCRIPT, e si decide QUI e non
     * dopo che la spawn e' fallita. Il ripiego sull'errore sembra piu'
     * tollerante ed e' peggio: la spawn fallisce per molti motivi — file
     * assente, ELF corrotto, memoria finita — e trattarli tutti come
     * "sara' uno script" trasforma un errore preciso in un secondo errore
     * che parla d'altro.
     *
     * Il prezzo dichiarato: un eseguibile ELF chiamato `qualcosa.sh` non
     * si lancia piu' per nome. E' un nome che nessuno da' a un binario. */
    if (e_script(cmd)) return esegui_script_nominato(cmd);

    /* `help helpconfig` e `helpconfig` da solo fanno la stessa cosa: chi
     * ha letto la riga nell'aiuto prova l'una, chi se l'e' sentita dire
     * prova l'altra, e far fallire la seconda sarebbe gratuito. */
    if (sh_strcmp(cmd, "helpconfig") == 0) { cmd_helpconfig(); return 0; }
    if (sh_strcmp(cmd, "help")  == 0) {
        if (argc >= 2 && sh_strcmp(argv[1], "helpconfig") == 0) {
            cmd_helpconfig();
            return 0;
        }

        /* ! L'AIUTO NON E' PIU' QUI DENTRO. Il testo sta in
         * /boot/help.txt e lo sfoglia /bin/help — che sa impaginare,
         * scorrere e mostrare un blocco solo (`help ls`), cose che una
         * sequenza di println() non puo' fare. Vedi bin/help/help.c.
         *
         * Resta un built-in perche' `help` deve funzionare comunque:
         * se il programma non c'e', invece di «comando non trovato» si
         * stampa l'essenziale qui sotto. E' il comando che il banner
         * suggerisce a ogni avvio — non puo' essere il primo a rompersi
         * su un'immagine incompleta. */
        {
            char percorso[PATH_MAX_SH];

            /* Si cerca PRIMA di lanciare. Passando da run_program, un
             * /bin/help assente stamperebbe «comando non trovato: help»
             * e solo dopo il ripiego: due messaggi, di cui il primo
             * manda a cercare un comando che l'utente non ha scritto. */
            if (cerca_nel_path("help", percorso, PATH_MAX_SH) == 0)
                run_program("help", argc, argv, background, cmdline,
                            NULL, NULL);
            else
                cmd_help();
        }
        return 0;
    }
    if (sh_strcmp(cmd, "echo")  == 0) { cmd_echo(argc,argv);  return 0; }
    if (sh_strcmp(cmd, "cls")   == 0 ||
        sh_strcmp(cmd, "clear") == 0) { cmd_cls();            return 0; }
    if (sh_strcmp(cmd, "pwd")   == 0) { cmd_pwd();            return 0; }
    if (sh_strcmp(cmd, "cd")    == 0) { cmd_cd(argc, argv);   return 0; }
    if (sh_strcmp(cmd, "env")   == 0) { cmd_env();            return 0; }
    if (sh_strcmp(cmd, "export")== 0) { cmd_export(argc,argv);return 0; }
    if (sh_strcmp(cmd, "ver")   == 0) { cmd_version();        return 0; }
    if (sh_strcmp(cmd, "version") == 0) { cmd_version();      return 0; }
    if (sh_strcmp(cmd, "pid")   == 0) { cmd_pid();            return 0; }
    if (sh_strcmp(cmd, "jobs")  == 0) { cmd_jobs();           return 0; }
    if (sh_strcmp(cmd, "fg")    == 0) { cmd_fg(argc, argv);   return 0; }
    if (sh_strcmp(cmd, "sleep") == 0) { cmd_sleep(argc,argv); return 0; }
    if (sh_strcmp(cmd, "cat")   == 0) { cmd_cat(argc, argv);  return 0; }
    if (sh_strcmp(cmd, "exec")  == 0) { cmd_exec(argc, argv); return 0; }
    /* (voce 169) /bin/shutdown asks for 3 seconds at a terminal: when /bin
     * is there it runs; the builtins are for the recovery shell, whose /bin
     * may not be readable at all */
    if (sh_strcmp(cmd, "reboot") == 0 || sh_strcmp(cmd, "halt") == 0 ||
        sh_strcmp(cmd, "poweroff") == 0 || sh_strcmp(cmd, "shutdown") == 0) {
        char dove[PATH_MAX_SH];

        if (cerca_nel_path(cmd, dove, PATH_MAX_SH) == 0) {
            run_program(cmd, argc, argv, background, cmdline, NULL, NULL);
            return 0;
        }
    }
    if (sh_strcmp(cmd, "reboot")== 0) { cmd_reboot();         return 0; }
    if (sh_strcmp(cmd, "halt")  == 0) { cmd_halt();           return 0; }
    if (sh_strcmp(cmd, "poweroff") == 0) { cmd_poweroff();    return 0; }
    if (sh_strcmp(cmd, "shutdown") == 0) {
        /* (0.012) -r/-h/-p like /bin/shutdown: `shutdown -r` used to
         * power the box off, and a reboot that halts is pure bullshit */
        int i, cosa = 0;

        for (i = 1; i < argc; i++) {
            if (sh_strcmp(argv[i], "-r") == 0)      cosa = 1;
            else if (sh_strcmp(argv[i], "-h") == 0) cosa = 2;
            else if (sh_strcmp(argv[i], "-p") == 0) cosa = 0;
            else {
                printerr("uso: shutdown [-r riavvia | -h arresta | -p spegne]");
                g_ultimo_stato = 1;
                return 0;
            }
        }
        if (cosa == 1)      cmd_reboot();
        else if (cosa == 2) cmd_halt();
        else                cmd_poweroff();
        return 0;
    }

    if (sh_strcmp(cmd, "exit")  == 0) {
        /* (0.010) the whole number, not its first digit: `exit 12` was 1 */
        int code = 0;
        const char *c = (argc >= 2) ? argv[1] : "0";

        while (*c >= '0' && *c <= '9') code = code * 10 + (*c++ - '0');
        sh_exit(code & 0xFF);
    }
    if (sh_strcmp(cmd, "true")  == 0) { g_ultimo_stato = 0; return 0; }
    if (sh_strcmp(cmd, "false") == 0) { g_ultimo_stato = 1; return 0; }
    if (sh_strcmp(cmd, "test")  == 0 || sh_strcmp(cmd, "[") == 0) {
        g_ultimo_stato = cmd_test(argc, argv);
        return 0;
    }

    /* Ci si arriva solo se e_builtin() ha detto di si' su un nome che il
     * dispatch qui sopra non conosce: i due elenchi sono usciti allineati.
     * Vedi il ! su e_builtin — e' il difetto che quel commento descrive,
     * detto nel momento in cui succede invece che come un anello di pipe
     * silenziosamente vuoto. */
    (void)background; (void)cmdline;
    print(CLR_YELLOW);
    print("sh: built-in dichiarato e non implementato: ");
    println(cmd);
    print(CLR_RESET);
    g_ultimo_stato = 127;
    return 0;
}

/* Vero se `cmd` lo esegue la shell stessa invece di lanciare un programma.
 *
 * ! QUESTO ELENCO DEVE RESTARE ALLINEATO al dispatch di esegui_comando qui
 * sopra. Serve a una cosa sola, ma importante: dentro una pipe un built-in non
 * puo' girare nella shell (scriverebbe sulla console invece che nella pipe), e
 * chi costruisce la pipe deve saperlo PRIMA di aver creato i descrittori.
 * Un nome che manca qui e c'e' la' e' un anello di pipe che non produce
 * niente e non lo dice. */
static int e_builtin(const char *cmd)
{
    static const char *const nomi[] = {
        "source", "helpconfig", "help", "echo", "cls", "clear", "pwd", "cd",
        "env", "export", "ver", "version", "pid", "jobs", "fg",
        "sleep", "cat", "exec", "reboot", "halt", "poweroff", "shutdown",
        "exit", "true", "false", "test", "[", NULL
    };
    int i;

    for (i = 0; nomi[i]; i++) if (sh_strcmp(cmd, nomi[i]) == 0) return 1;

    /* ! UNO SCRIPT E' ROBA DELLA SHELL come lo e' `cd`, e va detto QUI. Non
     * e' un programma da lanciare: e' un file che questa shell legge riga per
     * riga, e chi smista i comandi decide guardando questo elenco. Dentro una
     * pipe la regola che ne segue e' quella giusta senza aggiungere niente —
     * `prova.sh | grep x` si rilancia come `/bin/sh -c prova.sh`, che e'
     * l'unico modo di far finire nella pipe l'uscita di un built-in. */
    return e_script(cmd);
}

/* =============================================================================
 * LE REDIREZIONI
 *
 * ! LI APRE LA SHELL, NON IL FIGLIO, anche se il kernel saprebbe fare
 * l'altra cosa (SPAWN_AZ_FILE, «apri questo percorso e mettilo su questo
 * fd»). Aprirli qui costa una syscall in piu' e ne guadagna tre cose:
 *
 *   1. `2>&1` diventa esprimibile. Quel costrutto vuol dire «lo stesso posto
 *      dove va stdout», e se stdout e' un file appena aperto, il figlio non
 *      ha nessun modo di nominarlo — il percorso l'ha gia' consumato l'altra
 *      redirezione. Con il file aperto qui sono due azioni che puntano allo
 *      STESSO descrittore, ed e' esattamente cio' che `2>&1` significa.
 *   2. L'errore lo vede la shell. `> /disco/pieno/f` fallisce prima che il
 *      programma parta, e a dirlo e' chi ha letto la riga di comando.
 *   3. Le pipe e i file diventano la stessa cosa: entrambe finiscono nel
 *      figlio come «prendi questo mio descrittore», SPAWN_AZ_FD. Un modo solo
 *      invece di due.
 *
 * `fd[i]` e' quale descrittore DELLA SHELL diventera' il descrittore `i` del
 * figlio. Fuori dalle redirezioni vale i stesso, cioe' «lascialo com'e'».
 * ============================================================================= */
typedef struct {
    int fd[3];
    int chiudere[SPAWN_MAX_AZIONI];   /* quelli aperti da noi */
    int n_chiudere;
} Redir;

static void redir_init(Redir *r)
{
    r->fd[0] = 0; r->fd[1] = 1; r->fd[2] = 2;
    r->n_chiudere = 0;
}

/* ! VA CHIAMATA ANCHE QUANDO TUTTO E' ANDATO BENE. Un fd lasciato aperto
 * nella shell non e' solo una perdita: su una pipe e' un guasto, perche' la
 * pipe conta ancora uno scrittore vivo — noi — e chi legge non vedra' mai la
 * fine dei dati. E' l'errore descritto in testa a pipe() in libc.h, e qui si
 * presenterebbe come un `make` che si ferma per sempre a meta' di una
 * ricetta con la pipe dentro. */
static void redir_chiudi(Redir *r)
{
    while (r->n_chiudere > 0) sh_close(r->chiudere[--r->n_chiudere]);
}

/* Toglie da argv gli operatori e i loro argomenti, e annota in `r` dove
 * vanno a finire i tre descrittori. Ritorna 0, oppure -1 se un file non si
 * e' potuto aprire (l'ha gia' detto). */
static int redir_estrai(int *argc, char **argv, int *oper, Redir *r)
{
    int i, out = 0;

    for (i = 0; i < *argc; i++) {
        uint32_t    flags;
        int         quale;      /* 0=stdin 1=stdout 2=stderr */
        int         fd;

        if (oper[i] == OP_NESSUNO) { argv[out] = argv[i]; out++; continue; }

        /* `2>&1` non ha un nome di file dopo: dice soltanto «dove va
         * l'altro». Si legge la destinazione ATTUALE di stdout, che e'
         * corretta anche se il `> f` viene prima — ed e' sbagliata se viene
         * dopo, esattamente come su una shell vera. L'ordine conta, ed e'
         * l'unica cosa da ricordare di questo costrutto. */
        if (oper[i] == OP_ERR2OUT) { r->fd[2] = r->fd[1]; continue; }

        if (i + 1 >= *argc || oper[i + 1] != OP_NESSUNO) {
            print(CLR_YELLOW);
            println("sh: manca il nome del file dopo la redirezione");
            print(CLR_RESET);
            g_ultimo_stato = 2;
            return -1;
        }

        switch (oper[i]) {
        case OP_OUT:    quale = 1; flags = O_WRONLY|O_CREAT|O_TRUNC;  break;
        case OP_APP:    quale = 1; flags = O_WRONLY|O_CREAT|O_APPEND; break;
        case OP_ERR:    quale = 2; flags = O_WRONLY|O_CREAT|O_TRUNC;  break;
        case OP_ERRAPP: quale = 2; flags = O_WRONLY|O_CREAT|O_APPEND; break;
        default:        quale = 0; flags = O_RDONLY;                  break;
        }

        fd = sh_open(argv[i + 1], flags);
        if (fd < 0) {
            print(CLR_YELLOW);
            print("sh: non riesco ad aprire ");
            println(argv[i + 1]);
            print(CLR_RESET);
            g_ultimo_stato = 1;
            return -1;
        }

        /* Non puo' traboccare: gli slot sono SPAWN_MAX_AZIONI e le
         * destinazioni possibili sono tre. Una quarta redirezione
         * sovrascrive la destinazione di una delle tre, non ne aggiunge. */
        if (r->n_chiudere < SPAWN_MAX_AZIONI)
            r->chiudere[r->n_chiudere++] = fd;

        r->fd[quale] = fd;
        i++;                    /* il nome del file e' gia' stato consumato */
    }

    *argc = out;
    argv[out] = NULL;
    return 0;
}

/* Traduce le destinazioni di `r` nelle azioni che sys_spawn capisce, e ci
 * aggiunge l'ambiente. Un descrittore che punta a se stesso non produce
 * nessuna azione: il figlio lo eredita gia' cosi'. */
static void redir_in_extra(const Redir *r, SpawnExtra *extra)
{
    int i;

    extra->magia    = SPAWN_EXTRA_MAGIA;
    extra->envp     = env_vettore();
    extra->n_azioni = 0;
    /* ! `flag` WAS NEVER WRITTEN until 16 October 2026: the stack's leftovers
     * went to the kernel, which only ignores the bits the form does not
     * know. SPAWN_F_SOTTOFONDO is set in run_program, for '&'. */
    extra->flag     = 0;

    for (i = 0; i < 3; i++) {
        SpawnAzione *az;

        if (r->fd[i] == i) continue;

        az = &extra->azioni[extra->n_azioni++];
        az->tipo        = SPAWN_AZ_FD;
        az->fd          = (uint32_t)i;
        az->flags       = 0;
        az->fd_padre    = r->fd[i];
        az->percorso[0] = '\0';
    }
}

/* =============================================================================
 * I CARATTERI JOLLY
 *
 * ! FINO AD AGOSTO 2026 LI ESPANDEVANO I COMANDI, NON LA SHELL, ed era una
 * scelta dichiarata: `delete *.tmp` se li espande da solo, come su MS-DOS, e
 * puo' dire quanti file ha selezionato prima di toccarli. Funziona finche' a
 * scrivere la riga c'e' una persona che sa quale comando sta usando.
 *
 * Smette di funzionare con `make`. Il bersaglio `clean` di qualunque
 * progetto — FreeBASIC compreso — e'
 *
 *     rm -f *.o libfb.a
 *
 * e `rm` non espande niente: e' il comando POSIX, e su POSIX l'espansione la
 * fa la shell. Senza, quella riga cercava un file chiamato davvero `*.o`, non
 * lo trovava, e `-f` la faceva TACERE. Cioe' `make clean` non puliva niente e
 * non lo diceva — e la compilazione successiva riusava oggetti vecchi.
 *
 * ! SI DISTINGUE MAIUSCOLO E MINUSCOLO, come ogni shell Unix. Su FAT i nomi
 * tornano in maiuscolo, quindi li' `*.o` non trova `MAIN.O`: e' scomodo ed e'
 * meno pericoloso dell'alternativa, perche' un confronto insensibile al caso
 * farebbe selezionare a `rm *` file che chi ha scritto il modello non aveva
 * in mente. `delete` resta insensibile al caso — quello lo lancia una
 * persona, che vede l'elenco prima della cancellazione.
 *
 * ! SE NON CORRISPONDE NIENTE, IL MODELLO RESTA COM'E'. E' cio' che fa una
 * shell POSIX, ed e' cio' su cui i makefile contano: `rm -f *.o` in una
 * directory gia' pulita deve essere silenzioso, non un errore.
 * ============================================================================= */

/* Confronto di `nome` con un modello che contiene ? e *.
 *
 * Il `*` puo' assorbire una sequenza di lunghezza qualsiasi, quindi serve
 * poter TORNARE INDIETRO: se il resto del modello non si aggancia, si
 * riprova facendo assorbire al `*` un carattere in piu'. Senza, `*.txt`
 * fallirebbe su `nota.txt` — il `*` si mangerebbe tutto. E' lo stesso
 * algoritmo di bin/delete/delete.c, senza la conversione di maiuscole. */
static int jolly_corrisponde(const char *mod, const char *nome)
{
    const char *stella = 0;
    const char *ripresa = 0;

    while (*nome) {
        if (*mod == '?' || *mod == *nome) { mod++; nome++; continue; }
        if (*mod == '*') { stella = mod++; ripresa = nome; continue; }
        if (stella) { mod = stella + 1; nome = ++ripresa; continue; }
        return 0;
    }
    while (*mod == '*') mod++;
    return *mod == '\0';
}

static int ha_jolly(const char *s)
{
    for (; *s; s++) if (*s == '*' || *s == '?') return 1;
    return 0;
}

/* =============================================================================
 * espandi_jolly — sostituisce i token con modello con i nomi che combaciano.
 *
 * I nomi trovati si copiano IN CODA allo stesso `scratch` in cui parse_line
 * ha messo i token: e' gia' dimensionato sulla riga di comando intera, e i
 * nomi che escono da un'espansione stanno nello stesso ordine di grandezza.
 *
 * Ritorna 0, oppure -1 se non c'e' piu' posto (e lo dice).
 * ============================================================================= */
static int espandi_jolly(int *argc, char **argv, int *oper, const char *quotato,
                         char *scratch, uint32_t uso, uint32_t dim)
{
    char *nuovo[MAX_ARGS + 1];
    int   nuovo_op[MAX_ARGS + 1];
    int   n = 0;
    int   i;

    for (i = 0; i < *argc; i++) {
        char        dir[PATH_MAX_SH];
        const char *modello;
        const char *t = argv[i];
        ShDir      *d;
        int         trovati = 0;
        int         primo   = n;
        uint32_t    k, barra;

        if (oper[i] != OP_NESSUNO || quotato[i] || !ha_jolly(t)) {
            if (n >= MAX_ARGS) goto troppi;
            nuovo[n] = argv[i]; nuovo_op[n] = oper[i]; n++;
            continue;
        }

        /* Si separa la parte di percorso dal modello: il jolly vale solo
         * nell'ULTIMO pezzo. Un modello in coda — "sotto" barra "asterisco
         * punto c" — guarda dentro `sotto`; un modello in MEZZO al percorso
         * non si espande e resta com'e' scritto. Espandere anche quello
         * vorrebbe dire percorrere l'albero, cioe' un'altra cosa con un
         * altro costo. */
        barra = 0;
        for (k = 0; t[k]; k++) if (t[k] == '/') barra = k + 1;

        if (barra == 0) {
            dir[0] = '.'; dir[1] = '\0';
        } else {
            uint32_t j;

            if (barra >= sizeof(dir)) { /* percorso assurdo: lascialo com'e' */
                if (n >= MAX_ARGS) goto troppi;
                nuovo[n] = argv[i]; nuovo_op[n] = oper[i]; n++;
                continue;
            }
            for (j = 0; j + 1 < barra; j++) dir[j] = t[j];
            /* `/x*` ha la barra in posizione 0: la directory e' la radice,
             * e togliendola resterebbe una stringa vuota. */
            if (j == 0) dir[j++] = '/';
            dir[j] = '\0';
        }
        modello = t + barra;

        d = sh_opendir(dir);
        if (d == 0) {
            if (n >= MAX_ARGS) goto troppi;
            nuovo[n] = argv[i]; nuovo_op[n] = oper[i]; n++;
            continue;
        }

        for (;;) {
            const char *nome = sh_readdir(d);
            uint32_t    l;

            if (nome == 0) break;

            /* I nomi che cominciano per punto si nascondono a un modello
             * che non comincia per punto: e' la regola di ogni shell, e
             * serve a non far mangiare `.` e `..` a un `rm *`. */
            if (nome[0] == '.' && modello[0] != '.') continue;
            if (!jolly_corrisponde(modello, nome)) continue;

            for (l = 0; nome[l]; l++) ;
            if (uso + barra + l + 1 > dim) { sh_closedir(d); goto pieno; }
            if (n >= MAX_ARGS)             { sh_closedir(d); goto troppi; }

            /* Il nome trovato si riattacca alla parte di percorso: chi ha
             * scritto un modello dentro `sotto` si aspetta `sotto/a.c`, non
             * `a.c` — che indicherebbe un altro file, nella directory
             * corrente. */
            {
                char    *dst = scratch + uso;
                uint32_t j;

                for (j = 0; j < barra; j++) dst[j] = t[j];
                for (l = 0; nome[l]; l++)   dst[barra + l] = nome[l];
                dst[barra + l] = '\0';
                uso += barra + l + 1;

                nuovo[n] = dst; nuovo_op[n] = OP_NESSUNO; n++;
                trovati++;
            }
        }
        sh_closedir(d);

        if (!trovati) {
            /* Nessuna corrispondenza: il modello passa com'e'. Vedi il !
             * in testa — e' cio' che rende innocuo `rm -f *.o` su una
             * directory gia' pulita. */
            if (n >= MAX_ARGS) goto troppi;
            nuovo[n] = argv[i]; nuovo_op[n] = oper[i]; n++;
            continue;
        }

        /* In ordine alfabetico, come ogni shell: l'ordine di readdir e'
         * quello del filesystem, cioe' arbitrario, e una riga di comando che
         * cambia ordine fra due esecuzioni rende diversi due `ar` che
         * dovrebbero produrre lo stesso archivio. */
        {
            int a, b;

            for (a = primo + 1; a < n; a++) {
                char *v = nuovo[a];

                for (b = a; b > primo && sh_strcmp(nuovo[b - 1], v) > 0; b--)
                    nuovo[b] = nuovo[b - 1];
                nuovo[b] = v;
            }
        }
    }

    for (i = 0; i < n; i++) { argv[i] = nuovo[i]; oper[i] = nuovo_op[i]; }
    argv[n] = NULL;
    *argc = n;
    return 0;

troppi:
    print(CLR_YELLOW);
    println("sh: i caratteri jolly danno troppi nomi per un comando solo");
    print(CLR_RESET);
    g_ultimo_stato = 2;
    return -1;

pieno:
    print(CLR_YELLOW);
    println("sh: i caratteri jolly danno una riga di comando troppo lunga");
    print(CLR_RESET);
    g_ultimo_stato = 2;
    return -1;
}

/* =============================================================================
 * esegui_comando — l'ultimo gradino: un built-in oppure un programma.
 *
 * ! LE DUE META' RIDIRIGONO IN DUE MODI DIVERSI, e non e' una duplicazione.
 * Un programma e' un altro processo: le sue redirezioni gliele monta il
 * kernel mentre nasce, e la shell non tocca i propri descrittori. Un
 * built-in gira DENTRO la shell: l'unico modo di ridirigerlo e' ridirigere
 * la shell stessa, e quindi rimetterla com'era subito dopo — perche' il
 * comando successivo, e il prompt, si aspettano di trovare la console.
 * ============================================================================= */
static int esegui_comando(int argc, char **argv, int background,
                          const char *cmdline, Redir *r, SpawnExtra *extra)
{
    int salvato[3];
    int i, ret;

    if (argc <= 0) return 0;

    /* (0.010) NOME=valore alone: the variable, not a program */
    if (argc == 1 && e_assegnamento(argv[0])) {
        char *eq = argv[0];

        while (*eq != '=') eq++;
        *eq = '\0';
        env_set(argv[0], eq + 1);
        *eq = '=';
        g_ultimo_stato = 0;
        return 0;
    }

    if (!e_builtin(argv[0])) {
        run_program(argv[0], argc, argv, background, cmdline, extra, NULL);
        return 0;
    }

    /* (0.010) a built-in that says nothing went well: until 0.009 `echo`
     * left the status of the command before it, and `false; echo x && y`
     * did not run y */
    g_ultimo_stato = 0;

    for (i = 0; i < 3; i++) {
        salvato[i] = -1;
        if (r->fd[i] == i) continue;

        /* ! SI SALVA PRIMA DI SOVRASCRIVERE, e se il salvataggio non riesce
         * NON si ridirige. Una shell che ridirige il proprio stdout e poi non
         * sa piu' tornare alla console e' muta da li' in avanti: la perdita
         * dell'output di un comando e' meno grave della perdita del prompt. */
        salvato[i] = sh_dup(i);
        if (salvato[i] < 0) continue;
        sh_dup2(r->fd[i], i);
    }

    ret = esegui_builtin(argc, argv, background, cmdline);

    for (i = 0; i < 3; i++) {
        if (salvato[i] < 0) continue;
        sh_dup2(salvato[i], i);
        sh_close(salvato[i]);
    }

    return ret;
}

/* =============================================================================
 * LE PIPE
 *
 * ! UN BUILT-IN DENTRO UNA PIPE SI RILANCIA COME `/bin/sh -c`, e non e' un
 * ripiego pigro. Un built-in gira DENTRO la shell: la sua uscita va dove va
 * quella della shell, cioe' sulla console, non nella pipe. Le alternative
 * erano due, ed erano peggio entrambe:
 *
 *   - redirigere i descrittori della shell stessa con dup2 e rimetterli a
 *     posto dopo. Funziona per un comando semplice (ed e' cio' che si fa la',
 *     vedi esegui_comando), ma dentro una pipe no: gli anelli devono girare
 *     INSIEME, e un anello che gira dentro la shell blocca gli altri. Con
 *     `cat file | grep x` la shell riempirebbe la pipe e si fermerebbe ad
 *     aspettare un lettore che non ha ancora lanciato. Stallo perfetto, e
 *     visibile solo con file piu' grandi del buffer della pipe.
 *   - vietarli. Ma `echo` e `cat` sono built-in qui, e sono i due comandi che
 *     compaiono a sinistra di una pipe piu' spesso di ogni altro.
 *
 * Costa un processo in piu' per anello. E' il prezzo giusto: quella shell
 * figlia il built-in ce l'ha, e i suoi descrittori sono i suoi.
 * ============================================================================= */
#define MAX_ANELLI  8

static void esegui_pipeline(char *testo, int background)
{
    char *anello[MAX_ANELLI];
    int   n = 0;
    int   pid[MAX_ANELLI];
    int   i;
    int   fd_prec = -1;         /* estremita' di lettura dell'anello prima */

    /* --- Spezza su '|' (uno solo: '||' l'ha gia' preso esegui_lista) --- */
    {
        char *p    = testo;
        char  virg = 0;

        anello[n++] = p;
        for (; *p; p++) {
            if (virg) { if (*p == virg) virg = 0; continue; }
            if (*p == '"' || *p == '\'') { virg = *p; continue; }
            if (*p == '\\' && p[1]) { p++; continue; }
            if (*p != '|') continue;

            if (n >= MAX_ANELLI) {
                print(CLR_YELLOW);
                println("sh: troppi anelli in una pipe");
                print(CLR_RESET);
                g_ultimo_stato = 2;
                return;
            }
            *p = '\0';
            anello[n++] = p + 1;
        }
    }

    /* --- Un anello solo: nessuna pipe da creare ------------------------ */
    if (n == 1) {
        static char  scratch[MAX_CMDLINE];
        char        *argv[MAX_ARGS + 1];
        int          oper[MAX_ARGS + 1];
        char         quotato[MAX_ARGS + 1];
        uint32_t     uso = 0;
        int          argc;
        Redir        r;
        SpawnExtra   extra;

        argc = parse_line(testo, scratch, sizeof(scratch), argv, oper,
                          quotato, &uso, MAX_ARGS);
        if (argc <= 0) return;      /* vuota, o malformata: l'ha gia' detto */

        if (espandi_jolly(&argc, argv, oper, quotato,
                          scratch, uso, sizeof(scratch)) != 0) return;

        redir_init(&r);
        if (redir_estrai(&argc, argv, oper, &r) != 0) { redir_chiudi(&r); return; }
        if (argc <= 0) { redir_chiudi(&r); return; }

        redir_in_extra(&r, &extra);
        esegui_comando(argc, argv, background, testo, &r, &extra);
        redir_chiudi(&r);
        return;
    }

    /* --- Piu' anelli: una pipe fra ognuno e il successivo -------------- */
    for (i = 0; i < n; i++) pid[i] = -1;

    for (i = 0; i < n; i++) {
        static char  scratch[MAX_CMDLINE];
        char        *argv[MAX_ARGS + 1];
        int          oper[MAX_ARGS + 1];
        char         quotato[MAX_ARGS + 1];
        uint32_t     uso = 0;
        char        *sh_argv[4];
        int          argc;
        int          p[2];
        Redir        r;
        SpawnExtra   extra;

        /* ! `scratch` E' RIUSATO A OGNI GIRO, e puo' esserlo per la stessa
         * ragione per cui lo e' g_envv: sys_spawn COPIA argv nell'arena del
         * kernel prima di tornare. Quando il giro dopo ci riscrive sopra,
         * del contenuto precedente non ha piu' bisogno nessuno. */
        argc = parse_line(anello[i], scratch, sizeof(scratch),
                          argv, oper, quotato, &uso, MAX_ARGS);
        if (argc <= 0) break;

        if (espandi_jolly(&argc, argv, oper, quotato,
                          scratch, uso, sizeof(scratch)) != 0) break;

        redir_init(&r);
        if (redir_estrai(&argc, argv, oper, &r) != 0) { redir_chiudi(&r); break; }
        if (argc <= 0) { redir_chiudi(&r); break; }

        /* L'uscita dell'anello precedente e' il nostro ingresso, a meno che
         * una `<` esplicita non dica altro: cio' che e' scritto nella riga
         * vince su cio' che la pipe implica. */
        if (fd_prec >= 0) {
            if (r.fd[0] == 0) r.fd[0] = fd_prec;
        }

        /* Tranne l'ultimo, ognuno scrive nella pipe verso quello dopo. */
        if (i + 1 < n) {
            if (sh_pipe(p) != 0) {
                print(CLR_YELLOW);
                println("sh: non riesco a creare la pipe");
                print(CLR_RESET);
                g_ultimo_stato = 1;
                redir_chiudi(&r);
                break;
            }
            if (r.fd[1] == 1) r.fd[1] = p[1];
        } else {
            p[0] = p[1] = -1;
        }

        redir_in_extra(&r, &extra);
        g_anello = i;                   /* its rings share the first one's group */

        if (e_builtin(argv[0])) {
            sh_argv[0] = (char *)"/bin/sh";
            sh_argv[1] = (char *)"-c";
            sh_argv[2] = anello[i];
            sh_argv[3] = NULL;
            run_program("/bin/sh", 3, sh_argv, 0, anello[i], &extra, &pid[i]);
        } else {
            run_program(argv[0], argc, argv, 0, anello[i], &extra, &pid[i]);
        }

        /* ! LE ESTREMITA' SI CHIUDONO SUBITO, sia se lo spawn e' riuscito
         * sia se no. Il figlio ha gia' la sua copia (sys_spawn ha preso un
         * riferimento in piu' quando ha applicato l'azione); quella che
         * resta qui e' solo uno scrittore in piu' che la pipe conta, e
         * finche' c'e', chi legge non vede mai la fine dei dati. */
        redir_chiudi(&r);
        if (fd_prec >= 0) { sh_close(fd_prec); fd_prec = -1; }
        if (p[1] >= 0)    { sh_close(p[1]); }
        fd_prec = p[0];

        if (pid[i] < 0) break;
    }

    if (fd_prec >= 0) sh_close(fd_prec);
    g_anello = 0;
    if (pid[0] > 0) sh_setfg(pid[0]);   /* the whole pipeline, from its start */

    /* ! SI ASPETTANO TUTTI, e lo stato e' quello dell'ULTIMO. Aspettarne uno
     * solo lascerebbe gli altri zombie; prendere lo stato del primo direbbe
     * che `prog-che-fallisce | grep x` e' fallito, mentre ogni shell — e ogni
     * makefile che ci conta sopra — legge l'esito dell'ultimo anello. */
    for (i = 0; i < n; i++) {
        int32_t stato;

        if (pid[i] < 0) continue;
        if (i == n - 1) sh_setfg(pid[i]);
        if (sh_waitpid(pid[i], &stato, 0) >= 0 && i == n - 1)
            g_ultimo_stato = (int)stato;
    }
    sh_setfg(sh_getpid());
}

/* =============================================================================
 * LE SEQUENZE — `;`, `&&`, `||`
 *
 * E' il livello piu' esterno, e quello per cui tutto il resto e' stato
 * scritto: la prima ricetta che GNU make consegna a `sh -c` costruendo la
 * runtime di FreeBASIC e'
 *
 *     rm -f lib/exos-x86/libfb.a; ar rcs lib/exos-x86/libfb.a <200 oggetti>
 *
 * ! IL `&` FINALE SI GUARDA QUI, per segmento e non per riga. Prima stava
 * nel gradino piu' esterno, che era la riga intera; adesso la riga puo'
 * contenerne piu' di uno, e `a; b &` deve mettere in background `b` e non
 * anche `a`.
 * ============================================================================= */
#define SEP_FINE   0
#define SEP_SEQ    1    /* ;  */
#define SEP_E      2    /* && */
#define SEP_O      3    /* || */

static char *trova_separatore(char *s, int *tipo, int *salto)
{
    char virg = 0;

    for (; *s; s++) {
        if (virg) { if (*s == virg) virg = 0; continue; }
        if (*s == '"' || *s == '\'') { virg = *s; continue; }
        if (*s == '\\' && s[1]) { s++; continue; }

        /* ! SI GUARDA IL CARATTERE DOPO. `&&` e `&` sono due cose diverse
         * (la seconda e' il background) e cosi' `||` e `|` (la seconda e' la
         * pipe): confonderli qui vorrebbe dire mangiare un operatore che
         * spetta a un altro strato. */
        if (*s == ';')                { *tipo = SEP_SEQ; *salto = 1; return s; }
        if (*s == '&' && s[1] == '&') { *tipo = SEP_E;   *salto = 2; return s; }
        if (*s == '|' && s[1] == '|') { *tipo = SEP_O;   *salto = 2; return s; }
    }

    *tipo = SEP_FINE;
    *salto = 0;
    return NULL;
}

/* =============================================================================
 * THE VARIABLES, `if` AND `!` (sh 0.010, 5 November 2026)
 *
 * ! WHY NOW: netupdate's check scripts (bin/netupdate, "le verifiche") must
 * look at the machine and decide what to say, and until 0.009 a script was
 * a list of commands run one after the other: `$` was never read, and there
 * was no `if`. The user chose to teach it to this shell rather than to bring
 * in a second one.
 *
 * WHAT IS THERE:
 *   $NOME ${NOME} ${NOME:-altro} $? $$   expanded in every segment, also
 *                                        inside "..."; never inside '...';
 *                                        \$ is a dollar
 *   NOME=valore                          alone on a line: sets the variable
 *                                        (in the environment, so programs
 *                                        started later see it too)
 *   if / then / elif / else / fi         on separate lines or with `;`,
 *                                        nested; in scripts, at the prompt,
 *                                        in sh -c
 *   ! comando                            inverts the status
 *   test, [ ... ], true, false, exit N   (cmd_test, further down)
 * NOT THERE (yet): while/for/case, functions, $(...), $1..$9.
 *
 * ! THE EXPANSION COMES AFTER `;` `&&` `||` HAVE SPLIT THE LINE, and before
 * the pipe and the words: a value with a `;` inside does not become a second
 * command. The characters that would still be operators (| < > & ; and the
 * quotes and the backslash) enter with a backslash in front, so they stay
 * characters; spaces do split, as in every Unix shell (quote "$X" to keep
 * one word). Inside "..." a `"` of the value closes, enters escaped and
 * reopens: the word stays one.
 * ============================================================================= */
static char g_espanso[MAX_CMDLINE];

static int nome_var_car(char c, int primo)
{
    if (c == '_' || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) return 1;
    return !primo && c >= '0' && c <= '9';
}

/* Puts `v` at out[*w], escaped as said above; 0, or -1 if it does not fit. */
static int metti_valore(char *out, uint32_t dim, uint32_t *w, const char *v,
                        char virg)
{
    for (; *v; v++) {
        char c = *v;

        if (virg == '"') {
            if (c == '"') {                         /* "  ->  "\""  */
                if (*w + 4 >= dim) return -1;
                out[(*w)++] = '"'; out[(*w)++] = '\\';
                out[(*w)++] = '"'; out[(*w)++] = '"';
                continue;
            }
        } else if (c == '"' || c == '\'' || c == '\\' || c == '|' || c == '<' ||
                   c == '>' || c == '&' || c == ';') {
            if (*w + 2 >= dim) return -1;
            out[(*w)++] = '\\';
        }
        if (*w + 1 >= dim) return -1;
        out[(*w)++] = c;
    }
    return 0;
}

static int espandi_variabili(const char *in, char *out, uint32_t dim)
{
    uint32_t w = 0;
    char     virg = 0;
    char     num[16];

    while (*in) {
        char c = *in;

        if (virg == '\'') {                       /* '...': as it is */
            if (c == '\'') virg = 0;
        } else if (c == '\\' && in[1] && virg == '"') {
            /* ! INSIDE "..." THE BACKSLASH PROTECTS ONLY $ " \ (POSIX), and
             * parse_line copies a quoted backslash as it is: so it is
             * resolved here. "\$X" is $X, "\"" a quote (closed, escaped,
             * reopened), "\n" stays \n. */
            char d = in[1];

            if (d == '$' || d == '\\') {
                if (w + 1 >= dim) goto lunga;
                out[w++] = d;
            } else if (d == '"') {
                if (w + 4 >= dim) goto lunga;
                out[w++] = '"'; out[w++] = '\\'; out[w++] = '"'; out[w++] = '"';
            } else {
                if (w + 2 >= dim) goto lunga;
                out[w++] = c; out[w++] = d;
            }
            in += 2;
            continue;
        } else if (c == '\\' && in[1]) {         /* \x stays for parse_line */
            if (w + 2 >= dim) goto lunga;
            out[w++] = c; out[w++] = in[1]; in += 2;
            continue;
        } else if (c == '\'' && !virg) {
            virg = '\'';
        } else if (c == '"') {
            virg = virg ? 0 : '"';
        } else if (c == '$') {
            const char *v = 0, *altro = 0;
            char nome[64];
            uint32_t n = 0, na = 0;

            if (in[1] == '?') {
                if (g_ultimo_stato < 0) { num[0] = '-'; sh_itoa((uint32_t)(-g_ultimo_stato), num + 1, 10); }
                else sh_itoa((uint32_t)g_ultimo_stato, num, 10);
                v = num; in += 2;
            } else if (in[1] == '$') {
                sh_itoa((uint32_t)sh_getpid(), num, 10);
                v = num; in += 2;
            } else if (in[1] == '{') {
                const char *p = in + 2;

                while (nome_var_car(*p, n == 0) && n < sizeof(nome) - 1) nome[n++] = *p++;
                nome[n] = 0;
                if (n > 0 && p[0] == ':' && p[1] == '-') {
                    altro = p + 2;
                    while (altro[na] && altro[na] != '}') na++;
                    p = altro + na;
                }
                if (n == 0 || *p != '}') {
                    printerr("sh: ${...} non chiusa o senza un nome");
                    return -1;
                }
                v = env_get(nome);
                in = p + 1;
            } else if (nome_var_car(in[1], 1)) {
                const char *p = in + 1;

                while (nome_var_car(*p, n == 0) && n < sizeof(nome) - 1) nome[n++] = *p++;
                nome[n] = 0;
                v = env_get(nome);
                in = p;
            } else {                                /* a dollar alone */
                if (w + 1 >= dim) goto lunga;
                out[w++] = c; in++;
                continue;
            }
            if ((v == 0 || *v == 0) && altro) {     /* ${NOME:-altro} */
                uint32_t k;
                for (k = 0; k < na; k++) {
                    if (w + 1 >= dim) goto lunga;
                    out[w++] = altro[k];
                }
            } else if (v && metti_valore(out, dim, &w, v, virg) != 0) {
                goto lunga;
            }
            continue;
        }
        if (w + 1 >= dim) goto lunga;
        out[w++] = c; in++;
    }
    out[w] = 0;
    return 0;

lunga:
    printerr("sh: riga troppo lunga dopo l'espansione delle variabili");
    return -1;
}

/* The `if` stack. One frame per open `if`, nested to any depth the memory
 * allows... and that is a fixed number here, like the script nesting: a
 * shell with no libc has no heap. 64 nested ifs are more than any script. */
#define SE_MAX  64
#define SE_COND 0       /* between if/elif and then: the condition runs */
#define SE_RAMO 1       /* inside a branch */
typedef struct {
    char sopra;         /* the frame below runs commands */
    char preso;         /* a branch was already taken */
    char fase;
    char corre;         /* commands run now */
} SeQuadro;
static SeQuadro g_se[SE_MAX];
static int      g_se_n = 0;

static int se_corre(void)
{
    return g_se_n == 0 || g_se[g_se_n - 1].corre;
}

/* The first word of `s`, if it is exactly `k` (followed by a space, a tab
 * or the end): the rest, or NULL. */
static char *parola_chiave(char *s, const char *k)
{
    uint32_t i;

    for (i = 0; k[i]; i++) if (s[i] != k[i]) return 0;
    if (s[i] != 0 && s[i] != ' ' && s[i] != '\t') return 0;
    while (s[i] == ' ' || s[i] == '\t') i++;
    return s + i;
}

/* A segment: the keywords of `if`, then the command. `consenti` says
 * whether && / || allow it. */
static void esegui_segmento(char *p, int background, int consenti)
{
    char *resto;
    int   nega = 0;

    while (*p == ' ' || *p == '\t') p++;
    if (!*p) return;

    if ((resto = parola_chiave(p, "if")) != 0) {
        SeQuadro q;

        if (g_se_n >= SE_MAX) { printerr("sh: troppi if annidati"); g_ultimo_stato = 2; return; }
        q.sopra = (char)(se_corre() && consenti);
        q.preso = 0;
        q.fase  = SE_COND;
        q.corre = q.sopra;
        g_se[g_se_n++] = q;
        p = resto;
        if (!*p) return;
        consenti = 1;
    } else if ((resto = parola_chiave(p, "then")) != 0) {
        SeQuadro *q;

        if (g_se_n == 0 || g_se[g_se_n - 1].fase != SE_COND) {
            printerr("sh: then senza if"); g_ultimo_stato = 2; return;
        }
        q = &g_se[g_se_n - 1];
        q->fase  = SE_RAMO;
        q->corre = (char)(q->sopra && !q->preso && q->corre && g_ultimo_stato == 0);
        if (q->corre) q->preso = 1;
        p = resto;
        if (!*p) return;
        consenti = 1;
    } else if ((resto = parola_chiave(p, "elif")) != 0) {
        SeQuadro *q;

        if (g_se_n == 0 || g_se[g_se_n - 1].fase != SE_RAMO) {
            printerr("sh: elif senza if"); g_ultimo_stato = 2; return;
        }
        q = &g_se[g_se_n - 1];
        q->fase  = SE_COND;
        q->corre = (char)(q->sopra && !q->preso);
        p = resto;
        if (!*p) return;
        consenti = 1;
    } else if ((resto = parola_chiave(p, "else")) != 0) {
        SeQuadro *q;

        if (g_se_n == 0 || g_se[g_se_n - 1].fase != SE_RAMO) {
            printerr("sh: else senza if"); g_ultimo_stato = 2; return;
        }
        q = &g_se[g_se_n - 1];
        q->corre = (char)(q->sopra && !q->preso);
        q->preso = 1;
        p = resto;
        if (!*p) return;
        consenti = 1;
    } else if ((resto = parola_chiave(p, "fi")) != 0) {
        if (g_se_n == 0) { printerr("sh: fi senza if"); g_ultimo_stato = 2; return; }
        /* POSIX: no branch taken = status 0 */
        if (g_se[g_se_n - 1].sopra && !g_se[g_se_n - 1].preso) g_ultimo_stato = 0;
        g_se_n--;
        if (*resto) printerr("sh: dopo fi ci vuole ; o un a capo");
        return;
    }

    if (!se_corre() || !consenti) return;

    if ((resto = parola_chiave(p, "!")) != 0) { nega = 1; p = resto; if (!*p) return; }

    if (espandi_variabili(p, g_espanso, sizeof(g_espanso)) != 0) {
        g_ultimo_stato = 2;
        return;
    }
    esegui_pipeline(g_espanso, background);
    if (nega) g_ultimo_stato = (g_ultimo_stato == 0) ? 1 : 0;
}

static void esegui_lista(char *line)
{
    char *p        = line;
    int   prec_tipo = SEP_SEQ;      /* il primo segmento si esegue sempre */

    while (*p) {
        char *sep, *fine;
        int   tipo, salto;
        int   background = 0;
        int   esegui;

        sep = trova_separatore(p, &tipo, &salto);
        if (sep) { *sep = '\0'; fine = sep + salto; } else { fine = NULL; }

        /* `&` in coda al segmento: background. Si accetta sia «comando &»
         * sia «comando&», come prima. */
        {
            char *e = p;

            while (*e) e++;
            while (e > p && (e[-1] == ' ' || e[-1] == '\t')) e--;
            if (e > p && e[-1] == '&') {
                background = 1;
                e--;
                while (e > p && (e[-1] == ' ' || e[-1] == '\t')) e--;
            }
            *e = '\0';
        }

        /* Il segmento si esegue in base a com'era il separatore PRIMA di lui
         * e a com'e' andato il comando precedente. */
        esegui = (prec_tipo == SEP_SEQ) ||
                 (prec_tipo == SEP_E && g_ultimo_stato == 0) ||
                 (prec_tipo == SEP_O && g_ultimo_stato != 0);

        /* (0.010) the keywords of `if` are seen even where && / || would
         * skip the command: `a && if ...` must still open its frame, or the
         * `fi` after it would close somebody else's. Hence `esegui` goes in
         * as an argument. A segment of spaces only - `a ; ; b`, the tail of
         * a line ending with `;` - is nothing to do, not an error. */
        esegui_segmento(p, background, esegui);

        if (!sep) break;
        prec_tipo = tipo;
        p = fine;
    }
}

/* Esegue UNA riga com'e' stata digitata (o com'e' arrivata da `sh -c`).
 * Ritorna 0 normalmente, -1 se il comando era `exit` — che pero' non torna
 * mai da qui: sh_exit() termina il processo. */
/* ! A COMMENT AT THE END OF A LINE (0.021): POSIX's '#' starts one at the
 * beginning of a word, outside quotes, wherever the word is. Before, only a
 * whole-line comment existed, and `grep x f  # why` handed "#" and "why" to
 * grep as file names (netupdate's sistema.sh check of exwin.so did just
 * that and lied about the version). $#, ${#v}, ${v#p}, a#b and "#" are not
 * at a word start and stay. Inside $( ) it is left alone (no command
 * substitution yet, but the day it comes a cut there would eat the closing
 * paren). Returns the new length. */
static int togli_commento(char *s)
{
    char *p = s, virg = 0;
    int   inizio = 1, prof = 0;

    for (; *p; p++) {
        char c = *p;

        if (virg) {
            if (c == virg) virg = 0;
            else if (c == '\\' && virg == '"' && p[1]) p++;
            inizio = 0;
            continue;
        }
        if (c == '\\' && p[1]) { p++; inizio = 0; continue; }
        if (c == '\'' || c == '"') { virg = c; inizio = 0; continue; }
        if (c == '$' && p[1] == '(') { prof++; p++; inizio = 1; continue; }
        if (c == ')' && prof > 0) { prof--; inizio = 1; continue; }
        if (c == '#' && inizio && prof == 0) {
            while (p > s && (p[-1] == ' ' || p[-1] == '\t')) p--;
            *p = '\0';
            break;
        }
        inizio = (c == ' ' || c == '\t' || c == ';' || c == '&' || c == '|' ||
                  c == '(' || c == ')' || c == '<' || c == '>');
    }
    while (*p) p++;
    return (int)(p - s);
}

static int esegui_riga(char *line, int n)
{
    if (n <= 0) return 0;
    n = togli_commento(line);
    if (n <= 0) return 0;
    esegui_lista(line);
    return 0;
}


/* =============================================================================
 * CRONOLOGIA E MODIFICA DELLA RIGA
 *
 * Le frecce non arrivano in modalita' cooked: li' il driver di tastiera
 * assembla la riga e la consegna su Invio, e i tasti di movimento non
 * hanno modo di attraversare un flusso di testo. Per averli bisogna
 * passare in RAW e prendersi la disciplina di riga — eco, backspace,
 * cursore — che prima faceva il driver.
 *
 * ! SE LA MODALITA' RAW NON E' DISPONIBILE SI TORNA A LEGGERE RIGHE.
 * Il servizio 'kbd' potrebbe non essere avviato (kernel.cfg senza la voce
 * [modules], o driver morto). Una shell che in quel caso non accetta piu'
 * comandi sarebbe un sistema inutilizzabile per una funzione di comodo:
 * si ripiega su sh_read() e si perde solo la cronologia.
 *
 * ! IL DRIVER TORNA IN COOKED DA SOLO quando qualcuno chiede una riga
 * (vedi drivers/kbd/kbd_proto.h): succede ogni volta che un programma
 * lanciato da qui legge da stdin. Percio' la modalita' si riafferma a
 * OGNI prompt invece di impostarla una volta all'avvio — ed e' anche cio'
 * che rende la cosa autoriparante se un job in background la cambia.
 *
 * ! IL RIDISEGNO USA SOLO BACKSPACE, non '\r' e nessuna sequenza di
 * controllo. Il TTY di EX-OS non ha un linguaggio di posizionamento del
 * cursore: l'unica cosa su cui si puo' contare e' che un backspace
 * indietreggi di uno. Conseguenza dichiarata: se la riga supera la
 * larghezza dello schermo e va a capo, il ridisegno non torna indietro
 * oltre il capo e la modifica si vede male. La riga resta corretta —
 * quello che si legge e' cio' che si eseguira'.
 * ============================================================================= */
#include "kbd_proto.h"

#define CRONOLOGIA_N   24

/* ! EACH LINE AS LONG AS IT IS (sh 0.014). 24 slots of MAX_LINE would be
 * 768 KB for every shell; the lines sit one after the other in an arena
 * that grows with sbrk, oldest first, and the oldest goes by moving the
 * rest down. */
static char    *g_storia_testo = 0;
static uint32_t g_storia_posti = 0;     /* bytes of the arena */
static uint32_t g_storia_usati = 0;
static uint32_t g_storia_da[CRONOLOGIA_N];  /* where each line starts */
static int      g_storia_n = 0;         /* quante righe valide */

static int  g_kbd_pid = -1;     /* -1 = non ancora cercato, 0 = assente */

/* ! CHI HA MESSO LA CONSOLE IN RAW LA RIMETTE COME L'HA TROVATA, e questo dice
 * se siamo stati noi. Serve perche' kbd_modo() manda comunque il messaggio, e
 * su un pty — una sessione telnet — sh_console_info() non risponde e la
 * richiesta finirebbe addosso alla console 0, che e' di qualcun altro. */
static int  g_console_raw = 0;

/* Aggiunge una riga alla cronologia.
 *
 * ! NON SI REGISTRANO LE RIGHE VUOTE NE' I DOPPIONI CONSECUTIVI: chi
 * ripete lo stesso comando dieci volte non vuole dieci voci da
 * riattraversare con la freccia. */
static int storia_posto(uint32_t serve)
{
    uint32_t nuovi, tutti, i;
    int32_t  r;
    char    *dove;

    if (g_storia_usati + serve <= g_storia_posti) return 1;
    nuovi = (g_storia_usati + serve - g_storia_posti + 4095u) & ~4095u;
    r = syscall1(SYS_SBRK, nuovi);
    if (r == 0 || (uint32_t)r >= 0xFFFFF001u) return 0;
    dove = (char *)(uintptr_t)(uint32_t)r;
    if (g_storia_testo != 0 && dove == g_storia_testo + g_storia_posti) {
        g_storia_posti += nuovi;            /* the arena just got longer */
        return 1;
    }
    /* the first time, or somebody else moved the break: the arena starts
     * again up there, whole, and the old one is left behind */
    tutti = (g_storia_usati + serve + 4095u) & ~4095u;
    if (tutti > nuovi) {
        r = syscall1(SYS_SBRK, tutti - nuovi);
        if (r == 0 || (uint32_t)r >= 0xFFFFF001u ||
            (char *)(uintptr_t)(uint32_t)r != dove + nuovi) return 0;
    } else {
        tutti = nuovi;
    }
    for (i = 0; i < g_storia_usati; i++) dove[i] = g_storia_testo[i];
    g_storia_testo = dove;
    g_storia_posti = tutti;
    return 1;
}

static void storia_aggiungi(const char *riga)
{
    uint32_t l = sh_strlen(riga) + 1, via, i;

    if (riga[0] == '\0') return;
    if (g_storia_n > 0 &&
        sh_strcmp(g_storia_testo + g_storia_da[g_storia_n - 1], riga) == 0) return;

    if (g_storia_n == CRONOLOGIA_N) {       /* the oldest goes */
        via = g_storia_da[1];
        for (i = via; i < g_storia_usati; i++) g_storia_testo[i - via] = g_storia_testo[i];
        g_storia_usati -= via;
        for (i = 1; i < CRONOLOGIA_N; i++) g_storia_da[i - 1] = g_storia_da[i] - via;
        g_storia_n--;
    }
    if (!storia_posto(l)) return;           /* no memory: no history, the line still runs */
    g_storia_da[g_storia_n++] = g_storia_usati;
    for (i = 0; i < l; i++) g_storia_testo[g_storia_usati + i] = riga[i];
    g_storia_usati += l;
}

/* La riga a `indietro` passi dal fondo (1 = l'ultima). NULL se non c'e'. */
static const char *storia_leggi(int indietro)
{
    if (indietro < 1 || indietro > g_storia_n) return 0;
    return g_storia_testo + g_storia_da[g_storia_n - indietro];
}

static int kbd_trova(void)
{
    if (g_kbd_pid < 0) {
        int p = sh_ipc_lookup(KBD_SERVICE_NAME);
        g_kbd_pid = (p > 0) ? p : 0;
    }
    return g_kbd_pid;
}

static void kbd_modo(unsigned int modo)
{
    KbdSetMode  m;
    ConsoleInfo ci;

    if (kbd_trova() <= 0) return;

    m.modo    = modo;
    m.console = (sh_console_info(&ci) == 0) ? ci.mia : 0;
    sh_ipc_send(g_kbd_pid, KBD_MSG_SETMODE, &m, sizeof(m));
}

/* Il prossimo tasto, o 0 se non arriva (driver tornato in cooked, o
 * servizio sparito). */
static unsigned int kbd_tasto(void)
{
    ShIpcMsg     meta;
    unsigned int payload = 0;
    unsigned int console = 0;
    ConsoleInfo  ci;
    int          i;

    if (kbd_trova() <= 0) return 0;
    if (sh_console_info(&ci) == 0) console = ci.mia;

    /* =====================================================================
     * ! SI RIPROVA ALL'INFINITO, RIAFFERMANDO OGNI VOLTA LA MODALITA'.
     *
     * La prima stesura aspettava due secondi e poi rinunciava. Sembrava
     * prudente ed era sbagliato per il motivo piu' semplice: una persona
     * che si ferma tre secondi a pensare perdeva la modalita' raw, e la
     * riga successiva tornava senza cronologia e con le frecce che
     * arrivavano come sequenze di escape stampate alla lettera.
     *
     * La scadenza serve, ma non per rinunciare: serve per RIAFFERMARE la
     * modalita'. In cooked il driver ignora le READKEY in silenzio, e
     * senza questo giro la shell resterebbe ferma per sempre. Cosi'
     * invece si ripara da sola ogni due secondi — che e' esattamente
     * quello che occorre quando un programma appena terminato ha
     * riportato il driver in cooked.
     *
     * Si rinuncia solo se il servizio non accetta piu' messaggi, cioe' se
     * e' morto davvero.
     * ===================================================================== */
    for (;;) {
        if (sh_ipc_send(g_kbd_pid, KBD_MSG_READKEY, &console, sizeof(console)) < 0)
            return 0;

        for (i = 0; i < 4; i++) {
            if (sh_ipc_recv(&meta, &payload, sizeof(payload), 2000) < 0) break;
            if ((int)meta.sender_pid != g_kbd_pid) continue;
            if (meta.tipo != KBD_MSG_KEY) continue;
            return payload;
        }

        kbd_modo(KBD_MODE_RAW);
    }
}

/* =============================================================================
 * THE SAME EDITOR ON A PSEUDO-TERMINAL (26/11/2026, the user: "la shell manca
 * la possibilita' di scorrere la cronologia dei comandi e di editarli")
 *
 * In ExWin's terminal and in a telnet session stdin is a pty, not the
 * console: the keys come as bytes, the arrows as the sequences an xterm
 * sends (ESC [ A ...). While the line is typed the pty goes to raw (no
 * ICANON, no ECHO, no ISIG: Ctrl+C drops the line, as on the console), and
 * the bytes become the same KBD_K_* the console's driver gives - so the
 * loop below is one for both. The modes come back before the command runs.
 * ! Characters are bytes here: a UTF-8 letter in the middle of a line moves
 * and erases one byte at a time. Commands are ASCII almost always.
 * ============================================================================= */
static int       g_pty_crudo = 0;
static ShTermios g_pty_prima;

static int pty_crudo(void)
{
    ShTermios t;

    if (syscall3(SYS_IOCTL, (uint32_t)STDIN, 0x5401 /* TCGETS */, (uintptr_t)&t) != 0) return 0;
    g_pty_prima = t;
    t.c_lflag &= ~(uint32_t)(0x0001 | 0x0002 | 0x0008 | 0x0010 | 0x0020);  /* ISIG ICANON ECHO ECHOE ECHOK */
    t.c_iflag |= 0x0100;                                                   /* ICRNL: Enter is \n */
    t.c_cc[6] = 1; t.c_cc[5] = 0;                                          /* VMIN 1, VTIME 0 */
    if (syscall3(SYS_IOCTL, (uint32_t)STDIN, 0x5402 /* TCSETS */, (uintptr_t)&t) != 0) return 0;
    g_pty_crudo = 1;
    return 1;
}

static void pty_cotto(void)
{
    if (!g_pty_crudo) return;
    syscall3(SYS_IOCTL, (uint32_t)STDIN, 0x5402 /* TCSETS */, (uintptr_t)&g_pty_prima);
    g_pty_crudo = 0;
}

static int pty_byte(void)
{
    char c;

    return sh_read(STDIN, &c, 1) == 1 ? (unsigned char)c : -1;
}

/* The next key from the pty as a KBD code, 0 at the end of the input. */
static unsigned int pty_tasto(void)
{
    for (;;) {
        int c = pty_byte(), d, e;

        if (c < 0) return 0;
        if (c == 3) return KBD_MOD_CTRL | 'c';
        if (c == 1) return KBD_K_HOME;              /* Ctrl+A, Ctrl+E as in bash */
        if (c == 5) return KBD_K_END;
        if (c == 0) continue;                       /* telnet's CR NUL */
        if (c != 0x1B) return (unsigned int)c;
        if ((d = pty_byte()) < 0) return 0;
        if (d != '[' && d != 'O') continue;         /* ESC alone, or Alt+key: dropped */
        if ((e = pty_byte()) < 0) return 0;
        switch (e) {
        case 'A': return KBD_K_UP;
        case 'B': return KBD_K_DOWN;
        case 'C': return KBD_K_RIGHT;
        case 'D': return KBD_K_LEFT;
        case 'H': return KBD_K_HOME;
        case 'F': return KBD_K_END;
        default: break;
        }
        if (e >= '0' && e <= '9') {                 /* ESC [ n ~ */
            int n = e - '0', f;

            while ((f = pty_byte()) >= '0' && f <= '9') n = n * 10 + (f - '0');
            if (f < 0) return 0;
            if (f != '~') continue;
            if (n == 1 || n == 7) return KBD_K_HOME;
            if (n == 4 || n == 8) return KBD_K_END;
            if (n == 3)           return KBD_K_DEL;
        }
        /* anything else (F keys, PgUp, PgDn): not for a line, dropped */
    }
}

/* Ridisegna la riga: torna all'inizio con dei backspace, riscrive, e
 * cancella la coda di quella vecchia se si e' accorciata. */
static void riga_ridisegna(const char *buf, int len, int cur,
                           int vecchia_len, int vecchia_cur)
{
    int i;

    for (i = 0; i < vecchia_cur; i++) sh_write(STDOUT, "\b", 1);
    if (len > 0) sh_write(STDOUT, buf, (uint32_t)len);
    for (i = len; i < vecchia_len; i++) sh_write(STDOUT, " ", 1);
    for (i = (len > vecchia_len ? len : vecchia_len); i > cur; i--)
        sh_write(STDOUT, "\b", 1);
}

/* Legge una riga con cronologia e modifica. Ritorna la lunghezza, o -1
 * se la modalita' raw non e' utilizzabile (il chiamante ripiega). */
/* Il nostro stdin e' la console, o qualcos'altro?
 *
 * ! LA DOMANDA E' ioctl, NON UNA SYSCALL NUOVA: TTY_IOCTL_GETSIZE (0x01), the
 * console's own command, answers on the text console only and ENOTTY on
 * everything else — pipes and pseudo-terminals.
 * ! UNTIL 0.008 THIS ASKED TIOCGWINSZ, and from kernel 0.279 a pty answers
 * that too (termios: isatty is true in a telnet session). The shell of a
 * telnet session then took itself for the console and read its keys from
 * the machine's keyboard (prova_telnet.sh: one line out of 490). «Is it a
 * terminal» and «is it the console» are two questions. */
static int stdin_e_console(void)
{
    unsigned short ws[4];

    return syscall3(SYS_IOCTL, (uint32_t)STDIN, 0x01 /* TTY_IOCTL_GETSIZE */,
                    (uintptr_t)ws) == 0;
}

static int riga_modifica_raw(char *buf, int max)
{
    int len = 0, cur = 0, sfoglia = 0;
    char salvata[MAX_LINE];

    salvata[0] = '\0';
    buf[0] = '\0';

    /* ! SE stdin NON E' LA CONSOLE, QUESTA STRADA E' SBAGLIATA — e per un
     * anno non c'e' stato modo di accorgersene, perche' finora lo era sempre.
     *
     * Qui i tasti si prendono dal servizio 'kbd' via IPC, per avere editing di
     * riga e cronologia: il descrittore 0 non viene guardato mai. Giusto su
     * una console; sbagliato appena qualcuno ci mette una PIPE — una shell in
     * una finestra di terminale — perche' allora l'uscita va dove le si dice
     * (il prompt arriva) e l'ingresso continua ad arrivare dalla tastiera. Il
     * comando scritto nella pipe non lo legge nessuno, e la shell sembra
     * bloccata mentre e' viva e sta aspettando altrove.
     *
     * Rendendo -1 si ripiega su sh_read(STDIN), qui sotto: si perdono
     * cronologia e frecce — che dietro una pipe non esistono comunque — e non
     * si perde la shell. */
    if (!stdin_e_console()) {
        /* a pty (ExWin's terminal, telnet): the same editor, keys from stdin;
         * a pipe or a file says no to TCGETS and gets plain lines */
        if (!pty_crudo()) return -1;
        goto modifica;
    }

    /* ! SOLO LA CONSOLE IN PRIMO PIANO PRENDE I TASTI. Senza questo
     * controllo tutte e quattro le shell chiedevano la modalita' raw e si
     * contendevano la tastiera: le tre non visibili scadevano, ripiegavano
     * su una lettura di riga, e quella riportava il driver in cooked —
     * togliendola proprio a chi stava scrivendo. Il registro si riempiva
     * di "READLINE su console N in raw, ripristino cooked" a ogni tasto.
     *
     * Chi non e' visibile si mette semplicemente in attesa di una riga,
     * come ha sempre fatto: nessuno gli sta scrivendo. */
    {
        ConsoleInfo ci;

        if (sh_console_info(&ci) != 0 || ci.mia != ci.visibile) return -1;
    }

    kbd_modo(KBD_MODE_RAW);
    if (g_kbd_pid <= 0) return -1;
    g_console_raw = 1;

modifica:
    for (;;) {
        unsigned int ev = g_pty_crudo ? pty_tasto() : kbd_tasto();
        unsigned int k  = ev & KBD_KEY_MASK;
        int vl = len, vc = cur;

        if (ev == 0) return -1;         /* il driver non risponde: si ripiega */

        /* Ctrl+D on an empty line of a pty is the end, as it was in cooked
         * mode: the shell of a telnet session leaves (-2, see the caller) */
        if (g_pty_crudo && k == 4u && len == 0) { sh_write(STDOUT, "\n", 1); return -2; }

        if (k == '\n' || k == '\r') {
            sh_write(STDOUT, "\n", 1);
            buf[len] = '\0';
            return len;
        }

        if (k == '\b' || k == 127u) {
            if (cur > 0) {
                int i;
                for (i = cur - 1; i < len - 1; i++) buf[i] = buf[i+1];
                len--; cur--;
                riga_ridisegna(buf, len, cur, vl, vc);
            }
            continue;
        }

        if (k == KBD_K_DEL) {
            if (cur < len) {
                int i;
                for (i = cur; i < len - 1; i++) buf[i] = buf[i+1];
                len--;
                riga_ridisegna(buf, len, cur, vl, vc);
            }
            continue;
        }

        if (k == KBD_K_LEFT)  { if (cur > 0)   { cur--; sh_write(STDOUT, "\b", 1); } continue; }
        if (k == KBD_K_RIGHT) { if (cur < len) { sh_write(STDOUT, buf + cur, 1); cur++; } continue; }
        if (k == KBD_K_HOME)  { riga_ridisegna(buf, len, 0, vl, vc);   cur = 0;   continue; }
        if (k == KBD_K_END)   { riga_ridisegna(buf, len, len, vl, vc); cur = len; continue; }

        if (k == KBD_K_UP || k == KBD_K_DOWN) {
            const char *s;
            int nuovo = (k == KBD_K_UP) ? sfoglia + 1 : sfoglia - 1;

            if (nuovo > g_storia_n) continue;   /* piu' indietro non si va */
            if (nuovo < 0) continue;

            /* ! LA RIGA IN CORSO SI SALVA alla prima freccia in su e si
             * rimette scendendo fino in fondo: chi ha scritto meta'
             * comando e va a cercarne uno vecchio non deve perderlo. */
            if (sfoglia == 0 && nuovo > 0) {
                buf[len] = '\0';
                sh_strcpy(salvata, buf, sizeof(salvata));
            }

            s = (nuovo == 0) ? salvata : storia_leggi(nuovo);
            if (s == 0) continue;

            sh_strcpy(buf, s, (uint32_t)max);
            len = 0; while (buf[len]) len++;
            cur = len;
            sfoglia = nuovo;
            riga_ridisegna(buf, len, cur, vl, vc);
            continue;
        }

        /* Ctrl+C: si abbandona la riga e se ne comincia una nuova. */
        if ((ev & KBD_MOD_CTRL) && (k == 'c' || k == 'C')) {
            sh_write(STDOUT, "^C\n", 3);
            buf[0] = '\0';
            return 0;
        }

        /* =================================================================
         * Carattere stampabile: si inserisce dove sta il cursore.
         *
         * ! ANCHE SOPRA 127, e senza questo le disposizioni non inglesi
         * non servono a niente. Questo filtro diceva `k < 127`, cioe'
         * «solo ASCII», ed era invisibile finche' la tastiera e' stata
         * americana. Con la disposizione italiana la `ò` (0x95 nella code
         * page 437) arrivava dal driver e la shell la buttava via: il
         * tasto sembrava rotto, e il difetto stava tre livelli piu' su di
         * dove lo si cercava.
         *
         * 0x7F resta fuori: e' DEL, e un glifo sensato non ce l'ha.
         * ================================================================= */
        if (k >= 32u && k != 127u && k < 256u && len < max - 1) {
            int i;
            int in_coda = (cur == len);

            for (i = len; i > cur; i--) buf[i] = buf[i-1];
            buf[cur] = (char)k;
            len++; cur++;

            /* ! IN CODA SI SCRIVE UN CARATTERE SOLO. Ridisegnare tutta la
             * riga a ogni tasto funziona ma fa lampeggiare lo schermo e
             * su una console lenta si vede: il caso normale — si scrive
             * in fondo — non ha niente da ridisegnare. */
            if (in_coda) sh_write(STDOUT, buf + cur - 1, 1);
            else         riga_ridisegna(buf, len, cur, vl, vc);
        }
    }
}

/* =============================================================================
 * ! LA CONSOLE TORNA IN COOKED PRIMA CHE PARTA IL COMANDO.
 *
 * Fino al 16 settembre 2026 la shell restava in RAW per tutta la sua vita: il
 * raw serve al suo editor di riga — frecce, cronologia, un tasto per volta —
 * e nessuno lo toglieva prima di lanciare il programma scritto sull'invito.
 * Cosi' il primo programma che chiedeva una RIGA la trovava in raw, e il
 * driver stampava
 *
 *     kbd: READLINE su console 0 in raw, ripristino cooked
 *
 * ! QUELL'AVVISO E' UNA RETE DI SICUREZZA, E SCATTAVA NEL CASO NORMALE. Esiste
 * per dire una cosa sola: un programma a schermo intero e' morto senza
 * rimettere a posto la console. Se lo stampa a ogni programma che legge una
 * riga, non dice piu' niente — ed e' esattamente la stessa trappola gia'
 * descritta in sh_exit(), qui sopra, risolta per l'uscita e non per il caso
 * ordinario.
 *
 * ! E NON ERA SOLO RUMORE: kbd_set_mode() butta via l'input accumulato in
 * tutt'e due le direzioni («consegnare gli uni con le regole degli altri
 * darebbe input inventato»), quindi quel che si era battuto in anticipo, prima
 * che il programma chiedesse la riga, si perdeva. Adesso il passaggio avviene
 * quando la riga e' appena finita e non c'e' niente da perdere, e il
 * type-ahead durante il comando lo raccoglie la disciplina cooked, che e' chi
 * lo consegnera'.
 *
 * Il raw lo rimette riga_modifica_raw() al giro dopo, quando la shell riprende
 * l'invito. Chi vuole lo schermo intero — gfedit, help, telnet — se lo chiede
 * per conto suo, e resta l'unico a poter far scattare l'avviso.
 * ========================================================================== */
static int riga_modifica(char *buf, int max)
{
    int n = riga_modifica_raw(buf, max);

    pty_cotto();                    /* the pty's modes back before the command */
    if (g_console_raw) {
        kbd_modo(KBD_MODE_COOKED);
        g_console_raw = 0;
    }
    return n;
}

/* =============================================================================
 * AUTOEXEC — comandi eseguiti all'avvio
 *
 * Il file predefinito e' /boot/autoexec.sh; il nome si cambia con la
 * chiave `autoexec` di /boot/kernel.cfg, e `autoexec=0` lo disattiva.
 *
 * Formato: una riga = un comando, come se fosse digitato. Le righe vuote
 * e quelle che cominciano con '#' si saltano. Una riga che comincia con
 * '@' viene eseguita SENZA essere stampata, come nell'autoexec del DOS.
 *
 * -----------------------------------------------------------------------------
 * !silenced — l'`echo off` di autoexec.bat
 *
 *     !silenced      da qui in poi i comandi non si vedono piu'
 *     !verbose       si tornano a vedere
 *
 * ! ZITTISCE IL COMANDO, NON IL SUO RISULTATO. E' la distinzione che
 * rende l'opzione utile: quello che un comando stampa e' il motivo per
 * cui lo si e' messo nello script, mentre la riga di comando la si e'
 * gia' scritta e riletterla non aggiunge niente. Uno script che accende
 * la rete deve far vedere l'indirizzo ottenuto, non "dhcp".
 *
 * ! VALE DA DOVE STA IN POI, non per tutto il file. Cosi' si puo'
 * zittire la parte rumorosa e lasciar vedere quella che interessa,
 * invece di dover scegliere una volta sola per l'intero script. La riga
 * della direttiva non si stampa mai, in nessuno dei due modi.
 *
 * ! E' DIVERSO DA '@', e i due convivono: '@' zittisce UNA riga,
 * `!silenced` cambia lo stato. Chi ha un solo comando da nascondere non
 * deve ricordarsi di riaccendere.
 *
 * -----------------------------------------------------------------------------
 * ! SOLO LA PRIMA CONSOLE
 *
 * EX-OS avvia una shell per ognuna delle quattro console virtuali. Senza
 * questo controllo l'autoexec girerebbe QUATTRO VOLTE — e per comandi
 * come `/dev/pci.drv &` significherebbe quattro processi che si
 * contendono lo stesso servizio, con tre che falliscono e un registro
 * pieno di errori a ogni avvio.
 *
 * -----------------------------------------------------------------------------
 * ! LA VIA D'USCITA DEVE ESISTERE PRIMA DI SERVIRE
 *
 * Un autoexec con dentro un comando che si blocca renderebbe il sistema
 * inutilizzabile, e il file per correggerlo sta sul disco che non si
 * riesce piu' a raggiungere. Percio':
 *
 *   - `autoexec=0` in kernel.cfg lo salta, e kernel.cfg si puo'
 *     modificare da un'altra macchina montando il supporto;
 *   - le altre tre console NON lo eseguono, quindi Alt+F2 da' sempre una
 *     shell pulita anche mentre la prima e' impegnata.
 *
 * Il secondo punto e' quello che conta davvero: non richiede di poter
 * modificare niente.
 *
 * ! NON C'E' RICORSIONE. Un autoexec che lancia `sh` non rilancia
 * l'autoexec, perche' la seconda shell non e' sulla console 0 — ma se
 * qualcuno cambiasse quel controllo, un autoexec che lancia sh sarebbe un
 * ciclo infinito di processi. E' il motivo per cui la condizione e' "la
 * console" e non "sono la prima shell".
 * ============================================================================= */
#define AUTOEXEC_PREDEFINITO  "/boot/autoexec.sh"

/* ! UNO SCRIPT PUO' LANCIARNE UN ALTRO, MA NON ALL'INFINITO. Due file
 * che si chiamano a vicenda sono un ciclo che riempie lo stack e ferma la
 * shell senza dire perche'. Quattro livelli bastano a qualunque uso
 * ragionevole e rendono il ciclo un messaggio invece di un blocco. */
#define SCRIPT_ANNIDAMENTO_MAX  4

static int g_script_livello = 0;

/* Esegue un file di comandi. `etichetta` e' il prefisso mostrato davanti
 * a ogni riga eseguita; NULL usa il nome del file.
 * Ritorna 0, oppure -1 se lo script ha chiesto `exit`. */
static int esegui_script(const char *nome, const char *etichetta,
                         int obbligatorio)
{
    /* ! IL BUFFER E' UNA FINESTRA SUL FILE, NON IL FILE. Fino al 24 agosto
     * 2026 lo script si leggeva TUTTO IN UNA VOLTA in questi 2 KB, e il resto
     * veniva troncato: c'era scritto qui che leggerlo a pezzi sarebbe stata
     * «complicazione per un caso che non si presenta».
     *
     * Il caso si e' presentato. /boot/avvio.sh, con i commenti che spiegano
     * perche' la rete si accende li' e non altrove, passa i 2 KB: il taglio
     * cadeva in mezzo all'ultima riga e la macchina stampava «Ret» invece di
     * «Rete pronta». Su un file di comandi un troncamento non e' una riga
     * persa — e' una riga ESEGUITA A META', e quella e' un comando diverso.
     *
     * Adesso il buffer si ricarica: si consumano le righe intere, la coda
     * incompleta si sposta in testa e si legge il pezzo dopo. Il file non ha
     * piu' un tetto; ce l'ha solo la singola riga, che e' MAX_LINE. La
     * memoria in gioco e' la stessa di prima. */
    char        buf[MAX_LINE];
    char        riga[MAX_LINE];
    /* ! L'ETICHETTA SI COPIA, non si tiene il puntatore. Quando lo script
     * l'ha nominato l'utente, `etichetta` punta dentro argv[0] — cioe'
     * dentro il buffer di riga della shell, che esegui_riga qui sotto
     * RISCRIVE alla prima riga eseguita. Senza copia il prefisso cambia da
     * solo a meta' script: `prova.sh> echo UNO` e poi `echo> pwd`, con il
     * nome del comando appena eseguito al posto di quello del file. */
    char        etic[64];
    int         fd, r = 0;
    int         zitto_sempre = 0;
    int         pieno = 0;          /* byte validi in buf */
    int         fine  = 0;          /* il file e' finito */
    int         scarta = 0;         /* riga piu' lunga del buffer: si butta */
    int         se_inizio;

    if (g_script_livello >= SCRIPT_ANNIDAMENTO_MAX) {
        printerr("sh: script annidati troppo in profondita'");
        return 0;
    }

    fd = syscall3(SYS_OPEN, (uintptr_t)nome, 0, 0);
    if (fd < 0) {
        /* Chi l'ha nominato deve sapere che non e' successo niente; per
         * l'autoexec e l'avvio, che si chiamano sempre, l'assenza e' il
         * caso normale e non si stampa nulla. Il 127 e' lo stesso stato
         * che si da' a un comando che non c'e', perche' e' la stessa
         * cosa: un nome che non si e' potuto eseguire. */
        if (obbligatorio) {
            print("sh: script non trovato: ");
            printerr(nome);
            g_ultimo_stato = 127;
        }
        return 0;
    }

    sh_strcpy(etic, (etichetta == 0) ? nome : etichetta, sizeof(etic));
    g_script_livello++;
    se_inizio = g_se_n;     /* (0.010) an `if` left open stays in this script */

    for (;;) {
        int n = 0, zitto = 0, i, consumati;

        /* Si ricarica solo se c'e' posto: la coda incompleta resta in testa. */
        if (!fine && pieno < (int)sizeof(buf) - 1) {
            int letti = (int)sh_read(fd, buf + pieno,
                                     (uint32_t)(sizeof(buf) - 1 - pieno));

            if (letti > 0) pieno += letti;
            else           fine = 1;
        }
        if (pieno == 0) break;

        for (i = 0; i < pieno && buf[i] != '\n'; i++) ;

        if (i == pieno && !fine) {
            /* Nessun newline in tutto il buffer: o serve leggere ancora, o
             * questa riga e' piu' lunga del buffer e va buttata fino al
             * prossimo a capo. */
            if (pieno >= (int)sizeof(buf) - 1) {
                printerr("sh: riga di script troppo lunga, saltata");
                pieno  = 0;
                scarta = 1;
            }
            continue;
        }

        consumati = (i < pieno) ? i + 1 : i;     /* il newline si mangia */

        if (!scarta) {
            n = (i < MAX_LINE - 1) ? i : MAX_LINE - 1;   /* la coda si scarta */
            { int k; for (k = 0; k < n; k++) riga[k] = buf[k]; }
        }

        { int k; for (k = consumati; k < pieno; k++) buf[k - consumati] = buf[k]; }
        pieno -= consumati;

        if (scarta) { scarta = 0; continue; }   /* era la coda di una riga lunga */

        while (n > 0 && (riga[n-1] == '\r' || riga[n-1] == ' ' ||
                         riga[n-1] == '\t')) n--;
        riga[n] = '\0';

        {
            int s = 0;
            while (s < n && (riga[s] == ' ' || riga[s] == '\t')) s++;
            if (s > 0) { int k; for (k = 0; k <= n - s; k++) riga[k] = riga[k+s]; n -= s; }
        }

        if (n == 0 || riga[0] == '#') continue;

        /* Direttive: cambiano lo stato e non sono comandi. Non si
         * stampano mai — stampare "!silenced" sarebbe l'unica riga
         * visibile di uno script che si e' appena zittito. */
        if (riga[0] == '!') {
            if (sh_strcmp(riga, "!silenced") == 0) { zitto_sempre = 1; continue; }
            if (sh_strcmp(riga, "!verbose")  == 0) { zitto_sempre = 0; continue; }
            printerr("sh: direttiva sconosciuta (valgono !silenced e !verbose)");
            continue;
        }

        if (riga[0] == '@') {
            zitto = 1;
            { int k; for (k = 0; k < n; k++) riga[k] = riga[k+1]; n--; }
            if (n == 0) continue;
        }

        if (!zitto && !zitto_sempre) {
            const char *p[6] = { CLR_CYAN, etic, "> ", CLR_RESET, riga, "\n" };

            scrivi_insieme(STDOUT, p, 6);   /* one write (voce 94) */
        }

        r = esegui_riga(riga, n);
        if (r < 0) break;           /* `exit` dentro lo script */
    }

    syscall1(SYS_CLOSE, (uint32_t)fd);
    g_script_livello--;
    if (g_se_n > se_inizio) {
        print("sh: ");
        print(etic);
        printerr(": manca fi alla fine dello script");
        g_se_n = se_inizio;
        g_ultimo_stato = 2;
    }
    return (r < 0) ? -1 : 0;
}

/* =============================================================================
 * /boot/avvio.sh — l'avvio DEL SISTEMA, quando non c'e' `login`
 *
 * ! CHI LO ESEGUE DIPENDE DA DOVE SI E' AVVIATI, e le due strade non si
 * incrociano mai. Su un sistema installato la radice e' ext2, il kernel lancia
 * `login`, e avvio.sh lo esegue lui: da root, prima dell'accesso, una volta
 * sola. Da CD o da floppy `login` non c'e' — non ci sono proprietari da far
 * rispettare — e il kernel lancia direttamente questa shell, che gira da root:
 * allora tocca a lei.
 *
 * ! LA VARIABILE EXOS_LOGIN E' IL CONFINE. La mette `login` nell'ambiente
 * della shell che avvia: trovarla significa «l'ha gia' fatto qualcuno». Senza
 * quel segno, ogni accesso riaccenderebbe i driver di rete gia' accesi — la
 * fila di ipc_register fallite con -17 che si e' gia' vista con l'autoexec.
 * ============================================================================= */
#define AVVIO_PREDEFINITO  "/boot/avvio.sh"

static void esegui_avvio(void)
{
    ConsoleInfo ci;
    const char *v;

    if (sh_console_info(&ci) != 0 || ci.mia != 0) return;
    if (syscall3(SYS_PTY_CTL, 0, PTY_CTL_LEGGI_MISURA, 0) >= 0) return;

    /* L'ha gia' eseguito `login`: qui non si tocca. */
    v = env_get("EXOS_LOGIN");
    if (v && v[0]) return;

    esegui_script(AVVIO_PREDEFINITO, "avvio", 0);

    /* ! FROM THE CD, WITH THE LOGO, THE DESKTOP (0.020, voce 150, the
     * user's choice D24a: "si cdlive logo e exwin da root"). Here there is
     * no login - the CD is not an ext2 root - so the shell of console 0
     * starts ExWin as root, as typing `exwin` would. Whatever happens, the
     * logo then goes: when the desktop took the screen it is gone already,
     * when it did not the text comes back instead of a logo for ever. */
    {
        int32_t st = syscall3(SYS_LOGO, 0 /* LOGO_STATO */, 0, 0);

        /* only while the logo is still up: Esc during the boot = the text */
        if (st > 0 && (st & 1) && (st & 2)) {
            if (st & 4) {
                char riga[] = "exwin";

                esegui_riga(riga, 5);
            }
            syscall3(SYS_LOGO, 2 /* LOGO_FINE */, 0, 0);
        }
    }
}

static void esegui_autoexec(void)
{
    char        nome[128];
    ConsoleInfo ci;

    /* Solo la console 0: vedi il commento qui sopra. */
    if (sh_console_info(&ci) != 0 || ci.mia != 0) return;

    /* ! E MAI DENTRO UNO PSEUDO-TERMINALE, che e' la console 0 di riflesso: una
     * shell in un terminale in finestra o in una sessione telnet eredita la
     * console di chi l'ha lanciata, e senza questo controllo rieseguirebbe
     * l'avvio del sistema — riaccendendo driver gia' accesi. Si e' visto in
     * tutt'e due i posti: nella finestra e via rete arrivava «Avvio
     * automatico: accendo la rete...» seguito da una fila di ipc_register
     * fallite con -17.
     *
     * ! IL CRITERIO E' «HO UN pty», NON «SONO REMOTA»: l'autoexec e' l'avvio
     * DEL SISTEMA, e il sistema si avvia su una console vera. Dentro un pty c'e'
     * sempre qualcun altro che ha gia' fatto quel lavoro. */
    if (syscall3(SYS_PTY_CTL, 0, PTY_CTL_LEGGI_MISURA, 0) >= 0) return;

    if (sh_getenv_kernel("autoexec", nome, sizeof(nome)) < 0) {
        sh_strcpy(nome, AUTOEXEC_PREDEFINITO, sizeof(nome));
    } else if (nome[0] == '0' && nome[1] == '\0') {
        return;                     /* disattivato di proposito */
    }

    esegui_script(nome, "autoexec", 0);
}

/* =============================================================================
 * esegui_autoexec_exwin — the shell's own settings in an ExWin terminal
 * (0.007, 16 October 2026)
 *
 * ! ONLY /exwin/shell/autoexec.sh, NEVER THE SYSTEM'S. The user: a shell in an
 * ExWin window must run the shell customisations and nothing else - the
 * system's autoexec loads drivers that are already running. esegui_autoexec
 * already refuses a pty; this one wants a pty AND the mark the ExWin terminal
 * puts in its child's environment (EXWIN_TERMINALE, lib/exwin/exwin.c), so a
 * telnet session does not run it. A missing file is the normal case.
 * ============================================================================= */
#define AUTOEXEC_EXWIN  "/exwin/shell/autoexec.sh"

static void esegui_autoexec_exwin(void)
{
    const char *v = env_get("EXWIN_TERMINALE");

    if (!v || !v[0]) return;
    if (syscall3(SYS_PTY_CTL, 0, PTY_CTL_LEGGI_MISURA, 0) < 0) return;
    esegui_script(AUTOEXEC_EXWIN, "autoexec", 0);
}

/* =============================================================================
 * shell_main — la shell, con i suoi argomenti
 *
 * La chiama _start in bin/sh/start.S, che è ciò che l'ELF loader salta.
 *
 * ! FINO AD AGOSTO 2026 QUESTA ERA `void _start(void)` E NON VEDEVA argv.
 * Sembrava una mancanza innocua — la shell la lancia il kernel, senza
 * argomenti — ed era invece il tappo di una fila intera: senza `sh -c`
 * non si possono scrivere system() e popen() nella libc, e senza QUELLE
 * non gira la runtime di FreeBASIC. Il perché del file assembly sta in
 * testa a start.S.
 *
 * Tre modi d'uso:
 *
 *     sh                    interattiva: banner, autoexec, prompt
 *     sh -c "comando"       esegue una riga ed esce con il SUO codice
 *     sh script.sh          esegue lo script ed esce
 *
 * ! `-c` NON stampa il banner e NON esegue l'autoexec, e non è un
 * dettaglio estetico: chi la chiama è un programma che legge l'output del
 * comando, e il banner glielo sporcherebbe.
 * ============================================================================= */
/* ! A LONG LINE COMES IN PIECES (sh 0.014): the pty hands over at most what
 * it holds per read (PTY_DIM), a pipe what has arrived. One read was one
 * line while lines were short; now the pieces are put together up to the
 * newline, the end of the data or the end of the buffer. */
static int leggi_riga(char *buf, int max)
{
    int n = 0;

    while (n < max) {
        int r = (int)sh_read(STDIN, buf + n, (uint32_t)(max - n));

        if (r <= 0) return n > 0 ? n : r;
        n += r;
        if (buf[n - 1] == '\n') break;
    }
    return n;
}

int shell_main(int argc, char **argv, char **envp)
{
    char line[MAX_LINE];
    int  n;

    /* ! LA VERSIONE SE LA STAMPA DA SE', e non per capriccio: la shell non usa
     * la libc — le syscall se le scrive — quindi l'avvio che risponde a `-v`
     * per tutti gli altri strumenti (EX_VERSIONE in libc.h) qui non c'e'.
     * Stessa forma di risposta, «nome versione», o sarebbe l'unico programma
     * che risponde diversamente. La regola resta la stessa: +0.001 a ogni
     * modifica di questo file. */
    if (argc == 2 && sh_strcmp(argv[1], "-version") == 0) {
        println("sh " SH_VERSIONE);
        /* ! SI ESCE CON sh_exit, NON CON `return`. Da shell_main non si torna
         * da nessuna parte: start.S mette uno zero come indirizzo di ritorno
         * finto, e tornare significa saltare la' — «eccezione 13 a
         * EIP=0x08000014», che e' esattamente cio' che si e' visto provando
         * questa riga. */
        sh_exit(0);
    }

    /* Inizializza variabili d'ambiente: prima i valori di sistema, poi
     * sopra quelli che il padre ci ha passato. Vedi env_eredita. */
    env_init();
    env_eredita(envp);
    casa_giusta();

    /* =====================================================================
     * ! `sh -f <file>` ESEGUE UNO SCRIPT E BASTA, e serve a chi deve far
     * girare una successione di comandi PRIMA che ci sia qualcuno davanti:
     * `login` lo usa per /boot/avvio.sh. Senza, l'unico modo di eseguire uno
     * script era essere la shell della prima console — cioe' dopo l'accesso, e
     * con l'identita' di chi entra.
     *
     * ! NIENTE BANNER, NIENTE PROMPT, NIENTE autoexec: e' un esecutore, non una
     * sessione. E si esce con il codice dell'ultimo comando.
     * ===================================================================== */
    if (argc >= 3 && sh_strcmp(argv[1], "-f") == 0) {
        env_init();
        env_eredita(envp);
        casa_giusta();
        g_gruppi = 1;
        esegui_script(argv[2], "avvio", 1);
        sh_exit(0);
    }

    if (argc >= 2 && sh_strcmp(argv[1], "-c") == 0) {
        /* ! NON E' `line`, ED E' TRENTADUE VOLTE PIU' GRANDE. La riga di
         * `-c` non la scrive una persona: la scrive `make`, e la ricetta che
         * collega il compilatore FreeBASIC — centoquarantacinque percorsi di
         * oggetti — sono seimila caratteri. In `line` (512) ci sarebbe
         * entrata TAGLIATA, e una riga di comando tagliata resta quasi sempre
         * un comando valido: si sarebbe collegato meta' programma, e a
         * lamentarsi sarebbe stato `ld` parlando di simboli. Statico e non
         * sullo stack perche' sono 32 KB e questa funzione non torna mai. */
        static char riga_c[MAX_CMDLINE];

        if (argc < 3) {
            printerr("sh: -c vuole un comando");
            sh_exit(2);
        }
        /* ! SI COPIA: esegui_riga() spezza la riga piantandoci dentro dei
         * terminatori, e argv[2] sta nello stack costruito da sys_spawn —
         * non è roba nostra da modificare. */
        sh_strcpy(riga_c, argv[2], MAX_CMDLINE);
        n = 0;
        while (riga_c[n] != '\0' && n < MAX_CMDLINE - 1) n++;

        /* ! SI CONTROLLA CHE CI SIA ENTRATA TUTTA. Un comando accorciato di
         * nascosto e' il difetto peggiore che questo punto possa produrre —
         * e' la stessa ragione per cui sys_spawn rende E2BIG invece di
         * troncare argv. */
        if (n >= MAX_CMDLINE - 1 && argv[2][n] != '\0') {
            printerr("sh: -c: comando piu' lungo del massimo, non eseguito");
            sh_exit(2);
        }

        /* La tastiera è già nostra: senza, un comando interattivo lanciato
         * da qui non riuscirebbe a leggere una riga. */
        sh_setfg(sh_getpid());
        esegui_riga(riga_c, n);
        sh_exit(g_ultimo_stato);
    }

    /* Un argomento che non è un'opzione è il nome di uno script. */
    if (argc >= 2 && argv[1][0] != '-') {
        sh_setfg(sh_getpid());
        esegui_script(argv[1], NULL, 1);
        sh_exit(g_ultimo_stato);
    }

    /* Da subito la tastiera e' della shell: finche' nessuno dichiara il
     * primo piano, sys_read lascia leggere chiunque — e il primo job
     * lanciato con '&' potrebbe rubarle l'input. */
    g_piano = g_gruppi = 1;
    sh_setfg(sh_getpid());

    /* Deve venire dopo env_init: entrambe passano da SYS_GETENV, ma
     * verboseboot non è una variabile d'ambiente e non finisce in g_env. */
    verbose_init();

    /* Banner, solo se richiesto dalla configurazione */
    if (g_verbose_boot) print_banner();

    /* I comandi di /boot/autoexec.sh, se c'e'. Dopo il banner, cosi' quel
     * che stampano si legge sotto e non in mezzo. */
    /* EXOS_AVVIO: the system start runs once per tree. Every child of this
     * shell inherits it, so a bare sh on a pipe (libctest, "echo x | sh")
     * no longer reloads the drivers: on the bench PC that killed the NIC
     * (sh 0.013). */
    {
        const char *gia = env_get("EXOS_AVVIO");
        int         primo = !(gia && gia[0]);

        env_set("EXOS_AVVIO", "1");
        if (primo) {
            esegui_avvio();
            esegui_autoexec();
        }
    }
    esegui_autoexec_exwin();

    /* Loop principale della shell */
    for (;;) {
        /* Job finiti nel frattempo: annunciati qui, prima del prompt,
         * come fa qualunque shell. E' anche il momento in cui il loro
         * slot di processo viene liberato. */
        job_raccogli();

        terminale_sano();

        /* Prompt */
        print_prompt();

        /* ! PRIMA LA MODIFICA CON CRONOLOGIA, POI IL RIPIEGO. Se il
         * servizio 'kbd' non risponde riga_modifica() ritorna -1 e si
         * legge come si e' sempre fatto: si perde la cronologia, non la
         * shell. */
        n = riga_modifica(line, MAX_LINE);
        if (n == -2) break;             /* Ctrl+D on an empty line of a pty */
        if (n < 0) {
            n = leggi_riga(line, MAX_LINE - 1);
            /* ! ZERO E' LA FINE DEI DATI, NON UNA RIGA VUOTA (8 ottobre 2026):
             * una riga vuota arriva col suo a capo, cioe' lunga uno. Dietro
             * una pipe o uno pseudo-terminale vuol dire che dall'altra parte
             * non c'e' piu' nessuno, e la shell deve uscire. Prima girava
             * qui per sempre: ogni sessione telnet chiusa lasciava una shell
             * viva col suo pty, e alla quinta telnetd non ne aveva piu'. */
            if (n == 0 && !stdin_e_console()) break;
            if (n <= 0) {
                sh_yield();
                continue;
            }
        }
        line[n] = '\0';

        /* Rimuovi newline finale */
        if (n > 0 && (line[n-1] == '\n' || line[n-1] == '\r')) {
            line[n-1] = '\0';
            n--;
        }

        if (n == 0) continue;   /* Riga vuota */

        /* Nella cronologia va la riga COME DIGITATA, prima che
         * esegui_riga() la spezzi piantandoci dentro i terminatori. */
        storia_aggiungi(line);

        if (esegui_riga(line, n) < 0) break;
    }

    sh_exit(0);
    return 0;   /* non raggiunto: sh_exit non ritorna */
}
