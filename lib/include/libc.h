/* =============================================================================
 * lib/include/libc.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * ============================================================================= */

#ifndef LIBC_H
#define LIBC_H

/* =============================================================================
 * Tipi fondamentali — li dichiara il COMPILATORE, non noi
 *
 * <stddef.h> non appartiene alla libreria: lo fornisce il compilatore, ed
 * e' disponibile anche in modalita' freestanding — cioe' anche qui, dove
 * sotto non c'e' nessun sistema. Da li' vengono size_t, ptrdiff_t e NULL.
 *
 * Scriverli a mano ha funzionato finche' l'unico compilatore era il gcc
 * di sistema con -m32, dove size_t e' davvero `unsigned int`. Il
 * bersaglio i386-exos usa `long unsigned int`: stessa larghezza, tipo
 * diverso, e qualunque sorgente che includa <stddef.h> accanto a questo
 * header smette di compilare —
 *
 *     error: conflicting types for 'size_t'; have 'long unsigned int'
 *     note:  previous declaration of 'size_t' with type 'unsigned int'
 *
 * cioe' quasi tutto il codice di terzi, a cominciare da quello di un
 * compilatore da portare dentro EX-OS. Chiedere il tipo al compilatore
 * toglie di mezzo la possibilita' stessa del disaccordo, qualunque sia il
 * compilatore.
 * ============================================================================= */
#include <stddef.h>

/* Questi tre in <stddef.h> non ci sono, ma valgono le stesse ragioni:
 * ricavarli dalle macro predefinite li fa COINCIDERE con quelli di
 * <stdint.h> invece di contraddirli. */
typedef __PTRDIFF_TYPE__    ssize_t;
typedef __INTPTR_TYPE__     intptr_t;
typedef __UINTPTR_TYPE__    uintptr_t;

/* =============================================================================
 * I nomi POSIX dei tipi — <sys/types.h>
 *
 * Non aggiungono niente: sono gli stessi interi che le funzioni qui sotto
 * usano gia' in chiaro (lseek() prende un `long`, waitpid() ritorna un
 * `int`). Ci sono perche' il codice di terzi li SCRIVE — `off_t pos;`,
 * `pid_t figlio;` — e senza non compila la prima riga, non perche' EX-OS
 * distingua qualcosa in piu'.
 *
 * ! Le larghezze sono quelle che il kernel usa davvero, non quelle che
 * userebbe un sistema piu' grande: off_t e' `long`, cioe' 32 bit con
 * segno, quindi 2 GB per file — lo stesso limite che ha lseek(), che e'
 * la syscall sotto. Dichiararlo a 64 bit non renderebbe piu' grandi i
 * file: renderebbe solo silenziosa la troncatura al confine col kernel.
 * ============================================================================= */
typedef int                 pid_t;
/* ! _FILE_OFFSET_BITS=64 ON THE 32-BIT SYSTEM (25 October 2026, MariaDB):
 * as with glibc, a program compiled with it gets a 64-bit off_t, and
 * lseek, pread, pwrite, ftruncate, truncate, fseeko, ftello, mmap, stat,
 * lstat and fstat become their *64 versions (EXOS_LFS: the same name in
 * the source, another symbol in libc.a). Programs compiled without it keep
 * the long they always had, and the libc.so of /bin does not change.
 * The kernel holds files past 2 and 4 GB since 0.408 (ext2/3/4: 2 TB, or 16 GB
 * without extents and with 1 KB blocks; FAT 4 GB); an older one refuses
 * beyond 2 GB (EFBIG writing, EOVERFLOW seeking, end of file reading). At 64 bit off_t is a long anyway:
 * the *64 names exist there too, as the same functions. */
#if defined(_FILE_OFFSET_BITS) && _FILE_OFFSET_BITS == 64 && !defined(__x86_64__)
#define EXOS_OFF64          1
#define EXOS_LFS(nome)      __asm__(#nome "64")
typedef long long           off_t;
#else
#define EXOS_LFS(nome)
typedef long                off_t;
#endif
/* ! stat, lstat, fstat AND THEIR *64 HAVE THREE SYMBOLS: struct stat grew
 * st_rdev at the end on 7 November 2026, st_atim, st_mtim, st_ctim on 18
 * November (exos_stat.h), and code compiled before passes the shorter struct
 * to the old names (stat, then __exos_stat2), which keep filling only that.
 * New code is sent here to __exos_stat3, __exos_stat64_3 & c. (with
 * _FILE_OFFSET_BITS=64 at 32 bit, to the *64 ones). See the end of
 * lib/libc.c. */
#if defined(EXOS_OFF64)
#define EXOS_STAT2(nome)    __asm__("__exos_" #nome "64_3")
#else
#define EXOS_STAT2(nome)    __asm__("__exos_" #nome "3")
#endif
/* the type of int64_t, as glibc: long at 64 bit, long long at 32 (libgit2
 * says typedef int64_t off64_t, and two names of one size are not one type) */
typedef __INT64_TYPE__      off64_t;
typedef unsigned int        mode_t;
typedef unsigned int        dev_t;
typedef unsigned int        ino_t;
typedef unsigned int        nlink_t;
typedef unsigned int        blksize_t;
typedef unsigned int        blkcnt_t;
typedef unsigned int        useconds_t;
typedef long                suseconds_t;  /* struct timeval's tv_usec (MariaDB) */
/* EX-OS non ha utenti ne' gruppi: questi due esistono perche' struct stat
 * ha i campi (a zero) e chi li stampa deve poterli dichiarare. */
typedef unsigned int        uid_t;
typedef unsigned int        gid_t;
typedef unsigned int        id_t;      /* waitid (18/11/2026) */

/* =============================================================================
 * ! DA QUI IN GIU' E' TUTTO extern "C" QUANDO CI PASSA UN COMPILATORE C++
 *
 * PERCHE' SERVE, ed e' meno ovvio di quanto sembri. Il C++ decora i nomi
 * delle funzioni con i tipi degli argomenti — `printf` diventa
 * `_Z6printfPKcz` — perche' gli serve per il sovraccarico. La nostra
 * libc.a e' compilata da un compilatore C e dentro ha `printf`, il nome
 * nudo. Senza questa guardia un programma C++ che include questo header
 * chiama un simbolo che nell'archivio NON C'E':
 *
 *     undefined reference to `printf(char const*, ...)'
 *
 * ! E NON E' SOLO UN PROBLEMA DI COLLEGAMENTO. La libstdc++ dichiara per
 * conto suo alcune funzioni della libc con `extern "C"` esplicito —
 * libsupc++/new_opa.cc lo fa con memalign — e allora l'errore arriva
 * prima, in compilazione, e dice una cosa che sembra assurda:
 *
 *     error: conflicting declaration of 'void* memalign(size_t, size_t)'
 *            with 'C' linkage
 *
 * cioe' «questa dichiarazione e' in conflitto con se stessa». La causa e'
 * che la NOSTRA era in C++ e la loro in C: due funzioni diverse con lo
 * stesso nome. E' stato il primo sintomo, ed e' un sintomo fuorviante.
 *
 * La guardia si chiude in fondo al file. Non racchiude i `typedef` e le
 * macro qui sopra perche' non ne hanno bisogno — i tipi non hanno
 * collegamento — ma tenerli fuori non costa niente e rende evidente che
 * la regola riguarda le FUNZIONI.
 * ============================================================================= */
#ifdef __cplusplus
extern "C" {
#endif

/* Stringa */
size_t  strlen(const char *s);
char   *strcpy(char *dst, const char *src);
char   *strncpy(char *dst, const char *src, size_t n);
int     strcmp(const char *a, const char *b);
/* Confronto che ignora maiuscole e minuscole. Non e' del C standard —
 * <strings.h>, POSIX — ma lo chiama tutto il codice di terzi. */
int     strcasecmp(const char *a, const char *b);
/* the first bit set, from 1; 0 for 0 (POSIX <strings.h>, glibc's ffsl and
 * ffsll; D58: alsa-lib's masks) */
int ffs(int i);
int ffsl(long i);
int ffsll(long long i);
/* Nella locale "C" l'ordine di collazione e' quello dei byte: strcoll e'
 * strcmp. C'e' perche' chi ordina nomi per l'utente scrive strcoll. */
int     strcoll(const char *a, const char *b);
/* ! La trasformazione che rende strcmp equivalente a strcoll. Nella
 * locale "C" i due gia' coincidono, quindi qui e' una COPIA — e il valore
 * di ritorno e' la lunghezza della stringa d'origine, non quella copiata:
 * chi passa un buffer troppo corto lo scopre confrontando, come dice lo
 * standard, invece di ritrovarsi un risultato troncato che sembra buono. */
size_t  strxfrm(char *dst, const char *src, size_t n);
int     strncasecmp(const char *a, const char *b, size_t n);
int     strncmp(const char *a, const char *b, size_t n);
char   *strcat(char *dst, const char *src);
char   *strchr(const char *s, int c);
char   *strrchr(const char *s, int c);

/* Memoria */
void   *memset(void *dst, int c, size_t n);
void   *memcpy(void *dst, const void *src, size_t n);
void   *memmove(void *dst, const void *src, size_t n);
int     memcmp(const void *a, const void *b, size_t n);

char   *strncat(char *dst, const char *src, size_t n);
char   *strstr(const char *fieno, const char *ago);
char   *strcasestr(const char *fieno, const char *ago);   /* GNU, ASCII case */
char   *strpbrk(const char *s, const char *accetta);

/* =============================================================================
 * Multibyte and wide characters - <wchar.h> (1 December 2026: two codesets)
 *
 * LC_CTYPE "C" (a program that never calls setlocale): a byte IS the
 * character of the same number, MB_CUR_MAX 1, nothing fails. "C.UTF-8"
 * (setlocale(LC_ALL, "") with LANG=C.UTF-8, as the desktop sets it): real
 * UTF-8, MB_CUR_MAX 4, invalid sequences are EILSEQ. See lib/libc.c.
 * ! MB_CUR_MAX IS A CALL, glibc's: a buffer sized with it is sized at run
 * time. A library built with these headers needs a program whose libc has
 * __ctype_get_mb_cur_max (from 1/12/2026).
 *
 * wchar_t comes from the compiler's <stddef.h>, included above.
 * ============================================================================= */
typedef int wint_t;
#define WEOF        ((wint_t)-1)
size_t __ctype_get_mb_cur_max(void);
#define MB_CUR_MAX  (__ctype_get_mb_cur_max())

/* The state of a conversion: in UTF-8, a character cut between two calls.
 * Zero is the initial state. */
typedef struct {
    int __st;
} mbstate_t;

/* <uchar.h> (C11; 1 December 2026, ICU through LibreOffice): char32_t is a
 * Unicode code point as wchar_t, char16_t UTF-16 - a character above U+FFFF
 * comes as two calls of mbrtoc16 (the second returns (size_t)-3) and goes
 * as two of c16rtomb. In C++ the two types are keywords. */
#ifndef __cplusplus
typedef __CHAR16_TYPE__ char16_t;
typedef __CHAR32_TYPE__ char32_t;
#endif
size_t  mbrtoc16(__CHAR16_TYPE__ *dst, const char *src, size_t n, mbstate_t *stato);
size_t  c16rtomb(char *dst, __CHAR16_TYPE__ c, mbstate_t *stato);
size_t  mbrtoc32(__CHAR32_TYPE__ *dst, const char *src, size_t n, mbstate_t *stato);
size_t  c32rtomb(char *dst, __CHAR32_TYPE__ c, mbstate_t *stato);

size_t  mbstowcs(wchar_t *dst, const char *src, size_t n);
size_t  mbrtowc(wchar_t *dst, const char *src, size_t n, mbstate_t *stato);
size_t  wcstombs(char *dst, const wchar_t *src, size_t n);

/* Le tre versioni a carattere singolo. Le chiede <cstdlib> della libstdc++,
 * che fa `using ::mblen;` e `using ::mbtowc;` senza guardare se servono a
 * qualcuno: se il nome non esiste, la libreria non compila. */
int     mblen(const char *s, size_t n);
int     mbtowc(wchar_t *dst, const char *src, size_t n);
int     wctomb(char *dst, wchar_t c);
char   *strdup(const char *s);
/* strndup, bzero (5 November 2026): ported software, static libc only. */
char   *strndup(const char *s, size_t n);
void    bzero(void *p, size_t n);
void    explicit_bzero(void *p, size_t n);  /* a clear never optimised away */
/* stpcpy, stpncpy (7 November 2026, Mesa): POSIX 2008, static libc only. */
char   *stpcpy(char *d, const char *s);
char   *stpncpy(char *d, const char *s, size_t n);
char   *strtok(char *s, const char *sep);
char   *strtok_r(char *s, const char *sep, char **stato);
size_t  strspn(const char *s, const char *accetta);
size_t  strcspn(const char *s, const char *rifiuta);
void   *memchr(const void *s, int c, size_t n);

/* =============================================================================
 * errno — impostato IN PIU', non al posto del valore di ritorno
 *
 * Le funzioni di EX-OS continuano a ritornare l'errore negativo (-2 =
 * ENOENT, -30 = EROFS...): `< 0` resta il test giusto e il codice preciso
 * resta in mano al chiamante. errno serve a chi vuole un messaggio senza
 * portarsi dietro il numero — perror() e strerror(errno).
 * ============================================================================= */
#define errno   (*__errno_dove())
int *__errno_dove(void);
char *strerror(int err);
/* <err.h>: "program: message: strerror(errno)" on stderr; err and errx
 * then exit(code). BSD and glibc have them.
 * ! ONLY <err.h> FOR THIRD-PARTY CODE: glibc's <stdlib.h> never shows them,
 * and ncurses' tset.c has its own static err() - a clash with ours. */
#ifndef EXOS_SOLO_POSIX
#define EXOS_ERR_DICHIARATI
void    warn(const char *fmt, ...);
void    warnx(const char *fmt, ...);
void    err(int code, const char *fmt, ...) __attribute__((noreturn));
void    errx(int code, const char *fmt, ...) __attribute__((noreturn));
void    vwarn(const char *fmt, __builtin_va_list ap);
void    vwarnx(const char *fmt, __builtin_va_list ap);
void    verr(int code, const char *fmt, __builtin_va_list ap) __attribute__((noreturn));
void    verrx(int code, const char *fmt, __builtin_va_list ap) __attribute__((noreturn));
#endif
int     strerror_r(int err, char *buf, size_t n);   /* XSI: 0 o ERANGE */
void        perror(const char *msg);

/* =============================================================================
 * Stdio — flussi bufferizzati
 *
 * La struttura FILE e' opaca di proposito: i programmi ne tengono solo il
 * puntatore, e cambiarne i campi non deve costringere a ricompilare chi
 * non li guarda. Vedi lib/libc.c per la politica di buffering, che NON e'
 * quella di Unix e ha una ragione precisa (il prompt della shell e gfedit).
 * ============================================================================= */
typedef struct _FILE FILE;

/* ! EOF NON C'ERA, e il valore c'era da sempre: fgetc() e compagne
 * ritornano -1 dal principio, ma il NOME mancava, quindi lo scriveva solo
 * chi aveva letto questo header. Il codice di terzi scrive `!= EOF` e
 * basta: senza la macro non compila, e — peggio — un `#if EOF != -1`, che
 * e' come safe-ctype.h di libiberty verifica di poter lavorare, vede uno
 * zero al posto di un nome sconosciuto e conclude che la libc e' sbagliata.
 *
 * Deve restare -1 anche il giorno che si cambiasse qualcos'altro: mezza
 * libc di terzi presume EOF == -1 per poterlo mescolare con i codici di
 * errore negativi. */
#define EOF (-1)

/* Le costanti che <stdio.h> deve avere, con i valori VERI di questa libc:
 * BUFSIZ e' la dimensione del buffer di un flusso aperto con fopen,
 * FOPEN_MAX il numero di flussi che exit() sa svuotare, L_tmpnam la
 * lunghezza del nome che compone tmpnam(). Un valore inventato qui sarebbe
 * peggio dell'assenza: chi dimensiona un proprio buffer su BUFSIZ si
 * aspetta che sia quello che serve, non un numero decorativo. */
#define BUFSIZ          4096
#define FOPEN_MAX       16
#define FILENAME_MAX    256
#define L_tmpnam        64
#define TMP_MAX         32      /* tentativi di mkstemp prima di arrendersi */
#define P_tmpdir        "/tmp"  /* where tmpnam and the like put files (MariaDB) */

/* =============================================================================
 * ! LE CINQUE VARIABILI GLOBALI SI RAGGIUNGONO CON UN INDIRIZZO, non con un
 * nome, dal 17 agosto 2026 — cioe' da quando la libc puo' essere una libreria
 * CONDIVISA.
 *
 * Le 313 funzioni della libc si raggiungono con un salto indiretto, che non ha
 * bisogno di conoscerne la firma. Una variabile no: un programma che scrive
 * `errno = 0` scriverebbe nella PROPRIA copia mentre la libc legge la sua —
 * due variabili con lo stesso nome, e nessun errore da nessuna parte.
 *
 * E' la soluzione di ogni libc vera. Il sorgente di chi le usa non cambia:
 * `errno = 0`, `if (errno == ENOENT)`, `fprintf(stderr, ...)` e `environ` si
 * continuano a scrivere esattamente cosi'.
 *
 * ! VALGONO ANCHE COLLEGANDO STATICAMENTE, e apposta: un comportamento solo
 * invece di due che divergono in silenzio.
 * ============================================================================= */
int    *__errno_dove(void);
FILE  **__stdin_dove(void);
FILE  **__stdout_dove(void);
FILE  **__stderr_dove(void);
char ***__environ_dove(void);

/* Il programma registra i propri distruttori globali: exit(), che sta nella
 * libreria, non puo' trovarli da se'. Vedi lib/libc.c. */
void    __libc_distruttori_registra(void (*f)(void));

#define stdin   (*__stdin_dove())
#define stdout  (*__stdout_dove())
#define stderr  (*__stderr_dove())

FILE   *fopen(const char *path, const char *modo);
FILE   *fdopen(int fd, const char *modo);
/* Riapre un flusso esistente su un altro file tenendo lo stesso FILE*.
 * ! Il NUMERO del descrittore cambia — vedi lib/libc.c. */
FILE   *freopen(const char *path, const char *modo, FILE *f);
int     fclose(FILE *f);
int     fflush(FILE *f);            /* NULL = tutti i flussi */
size_t  fread(void *ptr, size_t dim, size_t n, FILE *f);
size_t  fwrite(const void *ptr, size_t dim, size_t n, FILE *f);
int     fgetc(FILE *f);
int     getc(FILE *f);
int     fputc(int c, FILE *f);
int     putc(int c, FILE *f);
int     ungetc(int c, FILE *f);
char   *fgets(char *buf, int max, FILE *f);
int     fputs(const char *s, FILE *f);
long    ftell(FILE *f);
int     fseek(FILE *f, long off, int whence);
void    rewind(FILE *f);
int     feof(FILE *f);
int     ferror(FILE *f);
void    clearerr(FILE *f);
int     fileno(FILE *f);

/* The stream lock (kernel 0.277): every function above takes it by itself;
 * flockfile keeps it across several calls, so a line printed by one thread
 * does not get mixed with another's. Recursive. The _unlocked forms are for
 * whoever already holds it. */
void    flockfile(FILE *f);
int     ftrylockfile(FILE *f);      /* 0 = taken, else busy */
void    funlockfile(FILE *f);
int     fgetc_unlocked(FILE *f);
int     getc_unlocked(FILE *f);
int     getchar_unlocked(void);
int     fputc_unlocked(int c, FILE *f);
int     putc_unlocked(int c, FILE *f);
int     putchar_unlocked(int c);

/* =============================================================================
 * fpos_t, fgetpos, fsetpos — la posizione come oggetto opaco
 *
 * Sono ftell/fseek con un'altra faccia, e su EX-OS non aggiungono niente:
 * esistono perche' esistono in <cstdio> della libstdc++, e perche' su un
 * sistema con codifiche a stato variabile la posizione non e' un numero.
 * Qui lo e', e fpos_t e' un long — ma resta OPACO per contratto: chi ci
 * fa aritmetica sopra scrive codice che altrove non compila.
 * ============================================================================= */
typedef long fpos_t;
int     fgetpos(FILE *f, fpos_t *pos);
int     fsetpos(FILE *f, const fpos_t *pos);

/* ftello, fseeko: ftell e fseek con off_t (a long, or 64 bits with
 * _FILE_OFFSET_BITS=64 on the 32-bit system: see off_t). Solo in libc.a. */
off_t   ftello(FILE *f) EXOS_LFS(ftello);
int     fseeko(FILE *f, off_t off, int da) EXOS_LFS(fseeko);
off64_t ftello64(FILE *f);
int     fseeko64(FILE *f, off64_t off, int da);

/* =============================================================================
 * setbuf, setvbuf — ! CI SONO MA NON CAMBIANO NIENTE
 *
 * La politica di bufferizzazione di EX-OS e' decisa e documentata (4 KB
 * sui file, svuotamento a fine chiamata su stdout/stderr — vedi
 * lib/libc.c), e non e' regolabile a runtime: i buffer sono dentro la
 * struttura FILE, non allocati a parte, quindi non c'e' niente da
 * sostituire.
 *
 * ! setvbuf RITORNA DIVERSO DA ZERO, cioe' «non l'ho fatto», invece di
 * fingere. Un programma che chiede di non bufferizzare e riceve 0 andrebbe
 * avanti convinto che ogni putc sia arrivato a destinazione. setbuf non
 * ritorna niente per definizione, e quindi non puo' dirlo: e' il motivo
 * per cui lo standard stesso raccomanda setvbuf.
 * ============================================================================= */
#define _IOFBF 0
#define _IOLBF 1
#define _IONBF 2
void    setbuf(FILE *f, char *buf);
int     setvbuf(FILE *f, char *buf, int modo, size_t dim);

int     vscanf(const char *fmt, __builtin_va_list args);

int     putchar(int c);
int     puts(const char *s);
int     getchar(void);
/* NON e' la gets() del C: prende la dimensione del buffer e toglie il
 * fine riga. Ritorna NULL sulla riga vuota. */
char   *gets(char *buf, int max);

/* Lettura formattata. Ritorna il numero di conversioni riuscite, 0 se la
 * prima non e' andata, -1 se l'ingresso era gia' finito — tre casi da
 * distinguere tutti. */
int     sscanf(const char *s, const char *fmt, ...);
/* fscanf legge una FINESTRA di 1024 byte dal flusso, ci passa sopra lo
 * stesso scanner di sscanf e riporta indietro il flusso di quanto non ha
 * consumato. ! Una conversione che avrebbe bisogno di piu' di 1024 byte
 * si ferma li'; su un flusso non posizionabile (la console) si legge una
 * riga e il resto si perde. Vedi lib/libc.c. */
int     fscanf(FILE *f, const char *fmt, ...);
int     scanf(const char *fmt, ...);
int     vfscanf(FILE *f, const char *fmt, __builtin_va_list args);
int     vsscanf(const char *s, const char *fmt, __builtin_va_list args);

/* Corpo di assert(): la macro sta in <assert.h>, che deve espanderla li'
 * per catturare file, riga e testo della condizione. */
void    _assert_fallita(const char *cond, const char *file, int riga)
    __attribute__((noreturn));

int     printf(const char *fmt, ...);
int     fprintf(FILE *f, const char *fmt, ...);
int     sprintf(char *buf, const char *fmt, ...);
int     snprintf(char *buf, size_t dim, const char *fmt, ...);
int     vprintf(const char *fmt, __builtin_va_list args);
int     vfprintf(FILE *f, const char *fmt, __builtin_va_list args);
int     vsprintf(char *buf, const char *fmt, __builtin_va_list args);
int     vsnprintf(char *buf, size_t dim, const char *fmt, __builtin_va_list args);
/* asprintf, vasprintf (5 November 2026): the text in a buffer from malloc,
 * -1 without memory. Ported software, static libc only. */
int     asprintf(char **out, const char *fmt, ...);
int     vasprintf(char **out, const char *fmt, __builtin_va_list ap);
/* dprintf, vdprintf (2/12/2026): printf to a descriptor, POSIX 2008 */
int     dprintf(int fd, const char *fmt, ...);
int     vdprintf(int fd, const char *fmt, __builtin_va_list ap);
/* open_memstream, getline, getdelim (7 November 2026, Mesa): POSIX 2008,
 * static libc only. See lib/libc_gnu.c. */
FILE   *open_memstream(char **dove, size_t *quanti);
ssize_t getline(char **riga, size_t *dim, FILE *f);
ssize_t getdelim(char **riga, size_t *dim, int delim, FILE *f);
/* qsort_r (GNU order: the context last), reallocarray, secure_getenv */
void    qsort_r(void *base, size_t n, size_t dim,
                int (*cmp)(const void *, const void *, void *), void *ctx);
void   *reallocarray(void *p, size_t n, size_t dim);
char   *secure_getenv(const char *nome);

/* Stdlib */
int     atoi(const char *s);
long    atol(const char *s);
long    strtol(const char *s, char **fine, int base);
unsigned long strtoul(const char *s, char **fine, int base);
long long strtoll(const char *s, char **fine, int base);
unsigned long long strtoull(const char *s, char **fine, int base);
int     abs(int v);
long    labs(long v);

/* Quoziente e resto in un colpo solo. Il tipo lo pretende <cstdlib> della
 * libstdc++, che ne dichiara le funzioni inline sopra: senza `ldiv_t` non
 * compila l'header, prima ancora che qualcuno chiami qualcosa. */
typedef struct { int  quot; int  rem; } div_t;
typedef struct { long quot; long rem; } ldiv_t;
typedef struct { long long quot; long long rem; } lldiv_t;
div_t   div(int num, int den);
ldiv_t  ldiv(long num, long den);
lldiv_t lldiv(long long num, long long den);
long long llabs(long long v);
long long atoll(const char *s);

/* =============================================================================
 * Numeri pseudocasuali
 *
 * ! NON SONO CASUALI E NON VANNO USATI DOVE CONTA. E' un generatore
 * congruenziale lineare, quello dell'esempio del K&R: si ripete, e da un
 * seme noto da' sempre la stessa sequenza. Va bene per mescolare, per
 * scegliere un ripiego, per una prova; non va bene per una chiave, per un
 * identificativo che deve essere imprevedibile, per niente che qualcuno
 * possa avere interesse a indovinare. Il giorno che servisse quello,
 * servira' una sorgente di entropia vera, che il kernel non ha.
 * ============================================================================= */
#define RAND_MAX 32767
int     rand(void);
void    srand(unsigned int seme);
int     rand_r(unsigned int *seme);

/* Esegue `comando` con `/bin/sh -c` e ritorna il SUO codice di uscita;
 * 127 vuol dire «comando non trovato», come in ogni shell. system(NULL)
 * risponde se un interprete c'e'.
 *
 * ! FINO AD AGOSTO 2026 RITORNAVA -1 CON ENOSYS, perche' /bin/sh aveva un
 * `_start(void)` e non vedeva i propri argomenti. Adesso li vede (vedi
 * bin/sh/start.S) e il comando lo interpreta la shell — non una seconda
 * mezza implementazione qui dentro, che divergerebbe dalla prima il giorno
 * stesso. */
int     system(const char *comando) __asm__("__exos_system_u");      /* D44: see waitpid */

/* Un comando come flusso: "r" per leggere cio' che stampa, "w" per
 * scrivergli sullo stdin. pclose() aspetta il figlio e ne ritorna il
 * codice di uscita.
 *
 * ! UNA DIREZIONE PER VOLTA: "r+" non c'e'. Servirebbero due pipe, e
 * con due pipe si finisce nello stallo classico dei coprocessi — uno
 * fermo a riempire una mentre l'altro aspetta sull'altra. Chi ne ha
 * bisogno usi pipe() e spawn_ex() e decida lui l'ordine delle letture. */
FILE   *popen(const char *comando, const char *modo);
int     pclose(FILE *f) __asm__("__exos_pclose_u");                 /* D44: see waitpid */

/* =============================================================================
 * Virgola mobile
 *
 * Un compilatore ospitato su EX-OS deve leggere i letterali numerici dei
 * sorgenti che compila, e una strtod mancante non darebbe un errore ma una
 * costante sbagliata. Da qui anche la FPU inizializzata nel kernel (vedi
 * kernel/include/fpu.h): senza salvataggio dello stato x87 nel cambio di
 * contesto, due processi che fanno conti si calpestano i registri.
 *
 * Precisione dichiarata: fino a 15-16 cifre significative il risultato
 * coincide con quello di una libc seria, oltre l'ultimo bit puo'
 * differire. NON e' correttamente arrotondata a mezzo ULP, e strtold non
 * e' piu' precisa di strtod — passa comunque per un double. Niente
 * esadecimali del C99 (0x1p3) ne' "inf"/"nan". Il perche' sta in
 * lib/libc.c.
 * ============================================================================= */
double  strtod(const char *s, char **fine);
float   strtof(const char *s, char **fine);
long double strtold(const char *s, char **fine);
double  ldexp(double x, int e);
double  fabs(double v);
/* ! L'unica funzione di libm che c'e': e' `fsqrt` dell'x87, quindi
 * correttamente arrotondata. Vedi <math.h>. */
double  sqrt(double x);
double  atof(const char *s);
double  frexp(double x, int *e);   /* l'inversa: mantissa in [0.5,1) ed esponente */

/* Le "variabili d'ambiente" di EX-OS sono la sezione [env] di
 * /boot/kernel.cfg: getenv() e' la facciata POSIX su getconf() (vedi piu'
 * avanti), e il puntatore che ritorna vale FINO ALLA CHIAMATA SUCCESSIVA.
 * Nel codice nuovo si preferisca getconf(). */
char   *getenv(const char *nome);
void    exit(int code);
/* ! _exit NON svuota i buffer e NON chiama gli handler di atexit: e'
 * l'uscita di chi ha perso fiducia nel proprio stato. Un file aperto in
 * scrittura resta monco — vedi lib/libc.c. */
void    _exit(int code);
/* Lo stesso di _exit con il nome che gli da' il C99. Un nome in piu' per
 * la stessa cosa, e c'e' perche' <cstdlib> lo dichiara. */
void    _Exit(int code);

/* =============================================================================
 * quick_exit, at_quick_exit
 *
 * Una seconda lista di funzioni di uscita, separata da quella di atexit().
 * ! LA DIFFERENZA CHE CONTA: quick_exit NON svuota i flussi e NON chiama
 * gli handler di atexit — chiama solo i propri, poi _Exit. Serve a chi
 * vuole terminare in fretta senza rinunciare del tutto a ripulire, e
 * confonderla con exit() significa perdere l'ultima scrittura di ogni file
 * aperto.
 * ============================================================================= */
int     at_quick_exit(void (*fn)(void));
void    quick_exit(int code);

/* I due nomi che <stdlib.h> da' allo stato di uscita. Valgono quello che
 * gia' vale: la shell di EX-OS legge 0 come riuscita e diverso da zero
 * come errore, come tutti. */
#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1
/* ! IL NOME TRA PARENTESI (30 settembre 2026): la libgcc, costruita coi fili,
 * include <pthread.h> (quindi questo file) DOPO che tsystem.h di GCC ha
 * definito la macro abort(). Tra parentesi il nome non si espande. */
void    (abort)(void);
void   *malloc(size_t size);

/* ! alloca() NON E' UNA FUNZIONE E NON PUO' ESSERLO: prende spazio sullo
 * STACK DI CHI LA CHIAMA, quindi deve essere il compilatore a emetterla
 * dentro quel frame. Una vera funzione libererebbe il proprio frame
 * uscendo, restituendo un puntatore a memoria appena riciclata — e il
 * guasto si vedrebbe altrove, molto dopo.
 *
 * ! NON SI LIBERA e sparisce da sola al `return`. Dentro un ciclo lo
 * stack cresce a ogni giro senza tornare indietro, ed EX-OS lo fa
 * crescere a richiesta fino a un tetto: un alloca() in un ciclo lungo si
 * manifesta come un page fault, non come un malloc che ritorna NULL.
 *
 * C'e' perche' la runtime di FreeBASIC la usa in una trentina di file per
 * i descrittori temporanei di stringa. */
#ifndef alloca
#define alloca(n) __builtin_alloca(n)
#endif
void    free(void *ptr);

/* ! QUANTI BYTE SI POSSONO DAVVERO USARE dietro un puntatore di malloc: e'
 * `dim` dell'intestazione, cioe' la taglia vera dopo l'allineamento, non
 * quella chiesta. Serve a chi conta la memoria viva — il primo a chiederla e'
 * stato il raccoglitore di QuickJS. NULL rende 0. */
size_t  malloc_usable_size(void *ptr);
void   *calloc(size_t nmemb, size_t size);
void   *realloc(void *ptr, size_t size);

/* -----------------------------------------------------------------------
 * Allocazione ALLINEATA.
 *
 * malloc() garantisce otto byte, che bastano per un double e per qualunque
 * tipo scalare del bersaglio. Non bastano per `alignas(16)` e simili, e
 * dal C++17 il compilatore per quei tipi non chiama piu' `operator new`
 * ma la sua variante allineata — che nella libstdc++ e' costruita sopra
 * memalign(). Senza queste tre funzioni la libreria standard del C++ si
 * costruisce lo stesso, ma con una versione che ARROTONDA e restituisce
 * memoria non allineata: sbaglia in silenzio, che e' il caso che questo
 * progetto rifiuta.
 *
 * ! IL PUNTATORE RESTITUITO SI LIBERA CON free(), non con una free
 * speciale: l'allineamento si ottiene spezzando un blocco dell'heap e
 * mettendo una vera intestazione davanti al risultato, quindi per free()
 * e' un blocco come tutti gli altri. Vedi lib/libc.c.
 * ----------------------------------------------------------------------- */
void   *memalign(size_t allineamento, size_t size);
void   *aligned_alloc(size_t allineamento, size_t size);
int     posix_memalign(void **risultato, size_t allineamento, size_t size);

void    qsort(void *base, size_t n, size_t dim,
              int (*cmp)(const void *, const void *));
void   *bsearch(const void *chiave, const void *base, size_t n, size_t dim,
                int (*cmp)(const void *, const void *));

/* Ctype */
int     isdigit(int c);
int     isxdigit(int c);
int     islower(int c);
int     isupper(int c);
int     isalpha(int c);
int     isalnum(int c);
int     isspace(int c);
int     isprint(int c);
int     isgraph(int c);
int     ispunct(int c);
int     iscntrl(int c);
int     tolower(int c);
/* POSIX, non C standard (isblank e' C99): le chiama il codice di terzi —
 * isascii la printf di GMP. Nella locale "C" ASCII e' tutto cio' che sta
 * sotto il 128, quindi non e' un'approssimazione. */
int     isascii(int c);
int     toascii(int c);
int     isblank(int c);
int     toupper(int c);

/* =============================================================================
 * setjmp / longjmp
 *
 * jmp_buf tiene ebx, esi, edi, ebp, esp e l'indirizzo di ritorno: sei
 * parole, e vanno dichiarate con QUESTO tipo — un array di interi scelto a
 * occhio che risultasse piu' corto verrebbe scritto oltre la fine.
 *
 * Non salvano lo stato della FPU ne' una maschera di segnali: EX-OS non ha
 * segnali, e la FPU non e' conservata nel cambio di contesto.
 * ============================================================================= */
#if defined(__x86_64__)
/* @EXOS-64: otto parole di otto byte - RBX, RBP, R12..R15, RSP, RIP: i
 * registri che una funzione deve ritrovare, la pila e dove si torna. */
typedef unsigned long jmp_buf[8];
#else
typedef unsigned int jmp_buf[6];
#endif

int     setjmp(jmp_buf env);
void    longjmp(jmp_buf env, int val) __attribute__((noreturn));

/* sigsetjmp / siglongjmp: a jmp_buf, then "was the mask saved" and the mask.
 * The way out of a signal handler that does not return (libc.a only: see
 * the signals section). */
#if defined(__x86_64__)
typedef unsigned long sigjmp_buf[10];
#else
typedef unsigned int sigjmp_buf[8];
#endif
int     sigsetjmp(sigjmp_buf env, int salva_maschera);
void    siglongjmp(sigjmp_buf env, int val) __attribute__((noreturn));

/* Syscall wrapper */
/* Variadica come su POSIX: il terzo argomento sono i permessi di
 * creazione, che EX-OS IGNORA (non ha proprietari ne' permessi sui file).
 * Sta nella firma perche' senza di lui non compila una riga come
 * open(path, O_CREAT|O_WRONLY, 0644), che e' come la scrivono tutti. */
#ifndef EXOS_SOLO_POSIX    /* third-party code: from <fcntl.h>, see the end */
int     open(const char *path, int flags, ...);
/* open(path, O_WRONLY | O_CREAT | O_TRUNC, mode), the oldest name for it. */
int     creat(const char *path, mode_t mode);
#endif
int     close(int fd);
ssize_t read(int fd, void *buf, size_t n);
ssize_t readlink(const char *percorso, char *buf, size_t n);
/* (kernel 0.382) links on ext2/ext4: symlink makes a symbolic one, link a
 * second name (same volume); EPERM on FAT and on the CD */
int     symlink(const char *bersaglio, const char *percorso);
int     link(const char *esistente, const char *nuovo);
ssize_t write(int fd, const void *buf, size_t n);
int     getpid(void);
int     chdir(const char *path);

/* Sostituiscono il programma in esecuzione: se vanno a buon fine NON
 * ritornano, quindi ogni ritorno e' un errore. execvp cerca un nome senza
 * barre in /bin e poi /usr/bin. L'ambiente non si eredita: si legge con
 * getconf(). */
int     execv (const char *path, char *const argv[]);
int     execvp(const char *file, char *const argv[]);
/* The list forms, terminated by a null pointer: at most 64 arguments
 * (E2BIG beyond); the environment goes along as with execv. */
int     execl (const char *path, const char *arg, ...);
int     execlp(const char *file, const char *arg, ...);
int     execle(const char *path, const char *arg, ...);  /* ..., NULL, envp */

/* =============================================================================
 * Controllo del terminale
 *
 * Costanti DUPLICATE A MANO da drivers/tty/tty.h (stessa convenzione di
 * DirEntry e MemInfo): quell'header include kernel.h e non è
 * compilabile in ring3.
 *
 * TTY_IOCTL_SETRAW riguarda l'USCITA, non l'ingresso: spegne lo
 * specchio seriale, che a 38400 baud costa un'attesa per carattere e
 * rende impraticabile ridisegnare lo schermo. Per ricevere i tasti uno
 * per uno invece che una riga alla volta si parla direttamente al
 * servizio "kbd" via IPC (KBD_MSG_SETMODE, vedi
 * drivers/kbd/kbd_proto.h): la line discipline vive lì, non qui.
 *
 * Chi accende SETRAW deve rimettere SETCOOKED prima di uscire.
 * ============================================================================= */
#define TTY_IOCTL_GETSIZE    0x01
#define TTY_IOCTL_SETRAW     0x02
#define TTY_IOCTL_SETCOOKED  0x03
#define TTY_IOCTL_CLEAR      0x04
#define TTY_IOCTL_SETCOLOR   0x05

typedef struct {
    unsigned short rows;
    unsigned short cols;
    unsigned short xpixel;
    unsigned short ypixel;
} TtyWinSize;

/* ! VARIADIC AS POSIX (1 December 2026, CPython's fcntl.ioctl passes an int):
 * the third argument is read as a pointer-sized value. Binary-compatible with
 * the old fixed form: same stack slots on i386, same registers on x86_64. */
int     ioctl(int fd, unsigned long request, ...);
int     tty_getsize(TtyWinSize *ws);
int     tty_raw(int on);       /* 1 = raw, 0 = cooked */
int     tty_clear(void);

/* Crea una directory. Nessun parametro 'mode': FAT12 non ha permessi.
 * Ritorna 0, o un errno negativo — in particolare -17 (EEXIST) se il nome
 * e' gia' occupato e -38 (ENOSYS) se il percorso richiederebbe piu' di un
 * livello di annidamento, che questo FAT12 non risolve. */
/* ! Il secondo argomento si IGNORA: EX-OS non ha permessi. C'e' per la
 * firma di POSIX, che ogni programma portato da un Unix scrive. */
int     mkdir(const char *path, mode_t modo);

/* Cancella una directory VUOTA. Ritorna 0, o un errno negativo:
 * -2 non trovata, -20 non e' una directory, -39 non vuota. */
int     rmdir(const char *path);

/* Cancella un file. Ritorna 0, -2 se non esiste, -21 se e' una directory
 * (per quelle serve rmdir). Non espande caratteri jolly: accetta un nome
 * preciso. */
int     unlink(const char *path);
int     remove(const char *path);   /* unlink() col nome del C standard */
char   *getcwd(char *buf, size_t size);
/* Il percorso in forma canonica: assoluto, senza "." ne' ".." ne' doppi
 * '/', e il file deve ESISTERE. ! Non segue collegamenti simbolici
 * perche' EX-OS non ne ha. Con `resolved` NULL alloca con malloc. */
char   *realpath(const char *path, char *resolved);
/* <stdlib.h>, the pseudo-terminals by name (kernel 0.318): the master from
 * /dev/ptmx, the slave /dev/pts/N once unlocked. See lib/libc.c. */
int     posix_openpt(int flag);
int     grantpt(int fd);
int     unlockpt(int fd);
char   *ptsname(int fd);
int     ptsname_r(int fd, char *buf, size_t dim);
int     getpt(void);

/* argv[0] del programma, come l'ha ricevuto main (lo mette l'avvio,
 * lib/libc_avvio.c). Il nome e' quello di glibc. */
extern char *program_invocation_name;
extern char *program_invocation_short_name;   /* without the directory */
int     sched_yield(void);

/* =============================================================================
 * I FILI — piu' flussi dentro lo stesso programma (4 settembre 2026)
 *
 * Un filo condivide con chi lo crea la memoria, i descrittori e la directory
 * corrente; ha soltanto il suo stack (64 KB) e i suoi registri. Il `tid` che
 * si ottiene E' un pid: lo si vede in `ps`, e chi vuole sapere se due tid sono
 * dello stesso programma guarda il gruppo.
 *
 * ! LA FUNZIONE DEL FILO NON DEVE TORNARE. Chi arriva in fondo salta a un
 * indirizzo di ritorno che vale ZERO, apposta: e' un fault che si vede subito,
 * invece di un salto in memoria a caso che si vede tre giorni dopo. Si esce
 * con thread_esci(), oppure — se si vuole tornare — lo si scrive cosi':
 *
 *     void filo(void *arg) { lavoro(arg); thread_esci(0); }
 *
 * ! `__thread` ED errno SONO PER FILO (corretto il 28 settembre 2026: qui
 * c'era scritto il contrario, rimasto da prima del 4 settembre). Ogni filo ha
 * il SUO blocco TLS, rifatto dall'immagine dell'eseguibile (proc_thread_crea),
 * e errno sta in una tabella indicizzata dal thread pointer (__errno_dove).
 * Resta vero che dentro una LIBRERIA CONDIVISA `__thread` non si puo' usare:
 * il TLS dinamico non c'e' (kernel/include/sched.h).
 *
 * Sopra questi fili ci sono anche i thread POSIX: lib/include/pthread.h.
 *
 * ! IL LUCCHETTO DORME DAVVERO, dal 4 settembre 2026: chi non riesce a
 * prenderlo esce dalla coda dello scheduler invece di girare cedendo la CPU, e
 * ci rientra quando chi lo teneva lo lascia. Senza contesa non costa nemmeno
 * una chiamata di sistema — vedi i tre stati in libc.c.
 * ============================================================================= */
#define FILI_MAX_PER_PROCESSO  8   /* capogruppo compreso */

/* Crea un filo che parte da `fn(arg)`. Rende il tid, o -1 con errno:
 *   EAGAIN  non ci sono piu' piazzole (FILI_MAX_PER_PROCESSO)
 *   ENOMEM  memoria finita mentre si allocava il suo stack
 *   EFAULT  `fn` non e' un indirizzo di codice utente */
int     thread_crea(void (*fn)(void *), void *arg);
void    thread_esci(int codice);             /* non ritorna */
int     thread_attendi(int tid, int *codice); /* 0, oppure -1 con errno */

/* ! FERMARE UN FILO E' CHIEDERGLIELO, e non c'e' modo di imporlo: un filo
 * interrotto dove capita lascerebbe i lucchetti presi, i file a meta' e le
 * strutture come stavano — e dentro un processo solo quelle sono le strutture
 * di TUTTI. thread_ferma lascia un messaggio; e' il filo a scegliere dove
 * leggerlo, e a uscire con thread_esci quando ha finito di mettere a posto.
 *
 *     while (!thread_devo_fermarmi()) {
 *         ...un pezzo di lavoro...
 *     }
 *     ...lascia i lucchetti, chiudi quel che hai aperto...
 *     thread_esci(0);
 *
 * ! CHI DORME VIENE SCROLLATO, altrimenti non guarderebbe mai: se il filo sta
 * dormendo su un'attesa, thread_ferma lo sveglia; se sta per addormentarsi, la
 * sua prossima attesa non dorme (torna -1 con EINTR). Una scrollata sola —
 * quel che serve perche' guardi — e non un «non dormire mai piu'», che
 * farebbe girare a vuoto la pulizia che il filo deve ancora fare.
 *
 * ! E IL FILO SI ACCORGE SOLO DOVE GUARDA. Un'attesa dentro condizione_aspetta
 * va bene, perche' si aspetta sempre dentro un `while` e li' si puo' guardare
 * anche questo:
 *
 *     while (!c_e_roba && !thread_devo_fermarmi())
 *         condizione_aspetta(&piena, &m);
 *
 * ma un semaforo_prendi senza scadenza NON e' un punto di controllo: chi vuole
 * potersi fermare li' usa semaforo_prendi_ms e riguarda a ogni giro. Una
 * lettura da tastiera o da rete, allo stesso modo, non si interrompe.
 *
 * thread_ferma rende 0, oppure -1 con ESRCH se quel tid non e' del gruppo. */
int     thread_ferma(int tid);
int     thread_devo_fermarmi(void);   /* 1 se qualcuno l'ha chiesto */

/* Il programma a cui appartiene un pid (0 = chi chiama), cioe' il pid del suo
 * capogruppo; -1 con ESRCH se non c'e'. Serve ai servizi: un messaggio porta il
 * pid del FILO che l'ha mandato, e le risorse sono del programma. */
int     proc_gruppo(int pid);
/* ip.drv: who received the ticket of a socket sent with SCM_RIGHTS: 0 nobody
 * yet, the group's pid, or < 0 when it is gone (kernel 0.397, SYS_BIGLIETTO) */
int     biglietto_stato(unsigned int id);

/* =============================================================================
 * ! EXOS_SOLO_POSIX NASCONDE I NOMI DI EX-OS (30 settembre 2026, @EXILLA-JS).
 *
 * I tre tipi qui sotto — Mutex, Condizione, Semaforo — stanno nel namespace
 * globale con nomi comuni, e il codice di terzi ne ha di suoi: dentro
 * SpiderMonkey, con `using namespace js`, `Mutex` era ambiguo fra ::Mutex e
 * js::Mutex. Chi compila codice di terzi definisce EXOS_SOLO_POSIX
 * (tools/exilla/js-costruisci.sh lo fa per Firefox) e questi nomi — tipi e
 * funzioni — spariscono; restano pthread.h e semaphore.h, che usano il tipo
 * vero (volatile int). I programmi di EX-OS non cambiano.
 * ============================================================================= */
#define MUTEX_LIBERO  0

#ifndef EXOS_SOLO_POSIX
/* ! UN LUCCHETTO CHE GIRA, e il tipo e' un intero apposta: si azzera con
 * MUTEX_LIBERO e non ha bisogno di nessuna funzione di inizializzazione, che
 * e' l'unica forma che non si puo' dimenticare di chiamare. */
typedef volatile int Mutex;
#endif

/* ! L'ATTESA CHE DORME, ed e' quel che sta sotto al lucchetto. Si dorme su un
 * indirizzo finche' qualcuno non sveglia chi aspetta LI'.
 *
 * `atteso` chiude la corsa fra «ho guardato» e «mi sono addormentato»: il
 * confronto lo fa il kernel a interruzioni spente, e se il valore nel
 * frattempo e' cambiato non si dorme affatto (rende -1 con EAGAIN). Senza,
 * una sveglia arrivata in quella finestra si perderebbe e il filo dormirebbe
 * per sempre.
 *
 * `ms` a zero vuol dire senza scadenza. L'indirizzo vale DENTRO il gruppo di
 * fili: due processi diversi non si aspettano a vicenda cosi'. */
int     attesa_dormi(volatile int *dove, int atteso, unsigned int ms);
int     attesa_sveglia(volatile int *dove, int quanti);  /* 0 = tutti */

#ifndef EXOS_SOLO_POSIX
void    mutex_prendi(Mutex *m);
int     mutex_prova(Mutex *m);   /* 1 se preso, 0 se era occupato */
void    mutex_lascia(Mutex *m);
#endif

/* ! UNA CONDIZIONE E' UN CONTATORE DI SEGNALI, e anche qui il tipo e' un intero
 * apposta: si azzera con CONDIZIONE_ZERO e non c'e' nessuna inizializzazione da
 * dimenticare. Non tiene la lista di chi aspetta — quella sta nel kernel, ed e'
 * la coda di chi dorme su quell'indirizzo.
 *
 * SI ASPETTA COSI', E NON ALTRIMENTI:
 *
 *     mutex_prendi(&m);
 *     while (!c_e_roba)                       <-- `while`, non `if`
 *         condizione_aspetta(&piena, &m);
 *     ...si prende la roba...
 *     mutex_lascia(&m);
 *
 * Il risveglio dice «guarda di nuovo», non «adesso c'e'»: puo' arrivare per un
 * segnale, per la scadenza, o perche' un segnale era gia' passato. Chi guarda
 * una volta sola, prima o poi prosegue con la condizione falsa.
 *
 * condizione_aspetta LASCIA il lucchetto mentre dorme e lo RIPRENDE prima di
 * tornare; chi segnala non ha bisogno di tenerlo. `ms` a zero non ha scadenza,
 * e la scadenza non si distingue da un risveglio (col `while` non serve). */
#define CONDIZIONE_ZERO  0
#ifndef EXOS_SOLO_POSIX
typedef volatile int Condizione;

void    condizione_aspetta(Condizione *c, Mutex *m);
void    condizione_aspetta_ms(Condizione *c, Mutex *m, unsigned int ms);
void    condizione_segnala(Condizione *c);        /* uno */
void    condizione_segnala_tutti(Condizione *c);  /* tutti */
#endif

/* ! UN SEMAFORO E' UN CONTATORE DI POSTI, e si inizializza col numero di posti
 * che ci sono: `Semaforo posti_liberi = 1;` e' una coda di un posto,
 * SEMAFORO_ZERO e' una coda che comincia vuota. Prendere aspetta finche' il
 * conto non e' maggiore di zero, e allora lo scala di uno; lasciare lo alza e
 * sveglia uno di quelli che aspettano.
 *
 * A differenza del lucchetto NON HA UN PADRONE: chi lascia puo' non essere chi
 * ha preso, ed e' proprio quel che serve fra un produttore e un consumatore. */
#define SEMAFORO_ZERO  0
#ifndef EXOS_SOLO_POSIX
typedef volatile int Semaforo;

void    semaforo_prendi(Semaforo *s);
/* ! QUI `ms` A ZERO VUOL DIRE «NON ASPETTARE», al contrario di attesa_dormi
 * dove vuol dire «senza scadenza»: la scadenza la conta questa funzione con
 * uptime_ms(), e un'attesa senza fine ha gia' il suo nome, semaforo_prendi. */
int     semaforo_prendi_ms(Semaforo *s, unsigned int ms); /* 0, o -1 ETIMEDOUT */
int     semaforo_prova(Semaforo *s);   /* 1 se preso subito, 0 se era a zero */
void    semaforo_lascia(Semaforo *s);
#endif /* !EXOS_SOLO_POSIX */

/* =============================================================================
 * ! sleep RITORNA unsigned int, E NON void — corretto ad agosto 2026
 *
 * POSIX dice che sleep() ritorna **i secondi che restavano da dormire**
 * quando un segnale l'ha interrotta, e 0 se ha dormito tutto. Non e' una
 * finezza: il modo canonico di usarla e'
 *
 *     while ((secs = sleep(secs))) { }
 *
 * cioe' «riprova finche' non hai finito davvero» — ed e' esattamente cio'
 * che scrive src/c++11/thread.cc della libstdc++. Con una sleep che
 * ritorna void quella riga non compila:
 *
 *     error: void value not ignored as it ought to be
 *
 * ! SU EX-OS IL VALORE E' SEMPRE 0, e non e' una bugia: non ci sono
 * segnali che possano interrompere il sonno, quindi la dormita e' sempre
 * completa. La firma dice la verita' sul contratto; il valore dice la
 * verita' su questo sistema.
 *
 * usleep ritorna int per la stessa ragione (0, o -1 con errno): e' quello
 * che dice POSIX, e chi controlla il ritorno non deve scoprire qui che
 * non c'e'.
 * ============================================================================= */
int             usleep(unsigned int us);
unsigned int    sleep(unsigned int sec);

/* =============================================================================
 * Data e ora dall'orologio CMOS della macchina.
 *
 * DUPLICATA A MANO da kernel/include/rtc.h e lib/libc.c (stessa
 * convenzione di DirEntry e MemInfo): le tre copie devono restare
 * identiche.
 *
 * Diversa da uptime_ms(), che misura DURATE e non sa che ora sia. Qui
 * c'e' l'ora del giorno vera, quella che l'orologio a batteria continua
 * a contare anche a macchina spenta.
 *
 * time_now() ritorna 0, oppure -19 (ENODEV) se l'orologio non risponde
 * o consegna una data impossibile — succede su hardware vecchio con la
 * batteria del CMOS scarica. In quel caso *t non viene toccata: un
 * programma deve poter dire "ora ignota" invece di mostrare il 47 del
 * mese 93.
 * ============================================================================= */
typedef struct {
    unsigned int anno;      /* 4 cifre, es. 2026 */
    unsigned int mese;      /* 1-12 */
    unsigned int giorno;    /* 1-31 */
    unsigned int ora;       /* 0-23 */
    unsigned int minuto;    /* 0-59 */
    unsigned int secondo;   /* 0-59 */
} RtcTime;

int time_now(RtcTime *t);

/* =============================================================================
 * Rimettere l'orologio — dal kernel 0.218
 *
 * Ritorna 0, oppure un -errno come time_now (non -1: e' una chiamata di
 * EX-OS, non di POSIX):
 *
 *   -EPERM   chi chiama non e' root. L'ora di sistema non e'
 *            un'impostazione personale: cambiarla cambia la data di ogni
 *            file che chiunque scrivera' da quel momento.
 *   -EINVAL  la data non esiste (il 31 di febbraio, un anno fuori da
 *            1980-2099).
 *   -ENODEV  l'orologio non risponde.
 *
 * ! L'ANNO MASSIMO E' 2099, mentre time_now ne accetta fino al 2199: il
 * chip tiene DUE CIFRE, e la lettura le interpreta con la convenzione
 * «sotto 70 = 2000+». Chiedere il 2150 vorrebbe dire rileggere il 2050.
 *
 * ! E NON SI CHIAMA PER CORREGGERE UNA DERIVA. Ferma il conteggio del chip
 * per il tempo della scrittura: e' il gesto di chi rimette l'ora.
 * ============================================================================= */
int time_set(const RtcTime *t);

/* (0.340) The time zone of the kernel: minutes east of UTC, ue = 1 for the
 * European summer rule. fuso_set is root's (`date -fuso:`, which also writes
 * /boot/fuso.cfg for the next boot). 0 or a -errno, like time_set. */
int fuso_get(int *minuti, int *ue);
int fuso_set(int minuti, int ue);

/* =============================================================================
 * La stessa ora, nella forma del C standard
 *
 * DUPLICATE A MANO in lib/libc.c e ripetute in lib/include/time.h.
 *
 * (0.340) L'orologio CMOS di EX-OS e' ora locale; time() da' i secondi UTC,
 * con il fuso del kernel (/boot/fuso.cfg, date -fuso:), e localtime() li
 * rimette in ora locale. time_now() resta l'orologio come lo tiene il CMOS.
 *
 * time_t e' `long`: a 32 bit con segno arriva al 2038.
 * ============================================================================= */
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
    int tm_sec;     /* 0..60 */
    int tm_min;     /* 0..59 */
    int tm_hour;    /* 0..23 */
    int tm_mday;    /* 1..31 */
    int tm_mon;     /* 0..11 — gennaio e' ZERO */
    int tm_year;    /* anni dal 1900 */
    int tm_wday;    /* 0..6, domenica = 0 */
    int tm_yday;    /* 0..365 */
    int tm_isdst;   /* 1 in European summer time (localtime, 0.340) */

    /* =========================================================================
     * ! I DUE CAMPI DEL FUSO CI SONO E DICONO LA VERITA' (0.340: quelli
     * del fuso del kernel, /boot/fuso.cfg; gmtime 0 e «UTC»).
     *
     * Non sono un'aggiunta di comodo: stanno in POSIX dal 2024, li hanno la
     * glibc e i BSD, e il codice di terzi li usa senza chiedere permesso —
     * il primo a chiederli e' stato QuickJS, che senza `tm_gmtoff` non
     * compila la sua `Date`.
     *
     * ! Fino alla 0.339 valevano sempre 0 e «UTC», perche' EX-OS non sapeva
     * dove si trovava. Dalla 0.340 il kernel conosce il fuso (date -fuso:)
     * e localtime() li riempie con quello.
     *
     * ! STANNO IN FONDO, ed e' l'unico posto dove potevano stare. I campi
     * di prima non si spostano di un byte, quindi un binario gia' collegato
     * continua a leggerli agli scostamenti di sempre. Ma `sizeof` cambia:
     * chi passa una PROPRIA struct tm a gmtime_r dev'essere ricompilato con
     * questo header — ed e' per questo che le due funzioni nuove sono nuove
     * e non il rifacimento di due vecchie.
     * ========================================================================= */
    long        tm_gmtoff;  /* secondi a est di UTC */
    const char *tm_zone;    /* il nome del fuso: "CET", "CEST", "UTC"... */
};

struct timeval {
    /* time_t, non long: vedi il commento sulla sua definizione. */
    time_t tv_sec;
    long   tv_usec;   /* risoluzione vera: 10 ms, il tick del PIT */
};

/* Ritorna (time_t)-1 se l'orologio non risponde: zero significherebbe il
 * 1970, cioe' una data sbagliata spacciata per buona. */
time_t     time(time_t *t);
struct tm *gmtime(const time_t *t);      /* risultato in una struttura STATICA */
struct tm *localtime(const time_t *t);   /* gmtime piu' il fuso (0.340) */

/* ! LE DUE VERSIONI RIENTRANTI, che scrivono dove dice CHI CHIAMA. Le altre
 * due tengono il risultato in una struttura statica: due chiamate di seguito e
 * la prima e' persa, e con due processi leggeri sarebbe peggio. Rendono `out`,
 * o NULL se `t` e' NULL — come vuole POSIX. */
struct tm *gmtime_r(const time_t *t, struct tm *out);
struct tm *localtime_r(const time_t *t, struct tm *out);
/* ! L'INVERSA DI gmtime, E NORMALIZZA LA STRUTTURA CHE RICEVE — per
 * questo il parametro non e' const. Un tm_mon a 12 diventa gennaio
 * dell'anno dopo, un tm_sec a 90 diventa un minuto e mezzo: e' cosi' che
 * si fa aritmetica sulle date. tm_wday e tm_yday in ingresso vengono
 * IGNORATI e riscritti. Interpreta i campi come ora locale (0.340); anche
 * tm_isdst si ignora, decide la regola del fuso. */
time_t     mktime(struct tm *tm);
/* timegm: mktime in UTC, senza fuso. */
time_t     timegm(struct tm *tm);
int        gettimeofday(struct timeval *tv, void *fuso);
/* settimeofday (voce 173, FreeBASIC's SETDATE/SETTIME): root sets the clock
 * as Linux; the CMOS keeps local time to the second, so the zone is applied
 * and the microseconds rounded. The second argument is ignored, as Linux
 * ignores all but its obsolete use. EPERM for others. */
int        settimeofday(const struct timeval *tv, const void *fuso);
/* <sys/timeb.h> (1 December 2026, LibreOffice's clucene): the old BSD clock,
 * on gettimeofday; timezone in minutes west of UTC, dstflag 0 */
struct timeb {
    time_t         time;
    unsigned short millitm;
    short          timezone;
    short          dstflag;
};
int        ftime(struct timeb *tp);

/* La differenza fra due istanti, in secondi. Su EX-OS time_t e' un intero
 * di secondi e la sottrazione basterebbe: c'e' perche' lo standard non
 * garantisce che time_t sia aritmetico, e chi scrive difftime scrive
 * codice che vale anche altrove. */
double     difftime(time_t fine, time_t inizio);

/* ! LA RISOLUZIONE VERA E' 10 ms, il tick del PIT: tv_nsec e' sempre un
 * multiplo di 10 000 000. La struttura ha i nanosecondi perche' cosi' e'
 * fatta, non perche' li sappiamo misurare. */
/* ! tv_sec E' time_t DAL 29 SETTEMBRE 2026, come vuole POSIX e come era gia'
 * timeval (vedi il commento su time_t in lib/libc.c). Era long: 32 bit dentro
 * una struttura che il crate `libc` di Rust — e con lui la std e tutto il
 * codice Rust di Firefox — legge con un tv_sec da 64. Un programma Rust avrebbe
 * letto tv_nsec nella meta' alta dei secondi. Misura: 8 -> 12 byte; nessuna
 * libreria di terzi precompilata usa funzioni che la passano (controllato con
 * nm sulle .a della toolchain). */
struct timespec {
    time_t tv_sec;
    long   tv_nsec;
};
#define TIME_UTC 1
/* Ritorna `base` se ha funzionato, 0 se no — e non e' la solita
 * convenzione 0/-1: e' quella di timespec_get, ed e' un modo classico di
 * sbagliare a usarla. */
int        timespec_get(struct timespec *ts, int base);

/* ! La risoluzione vera e' 10 ms, non un nanosecondo: sotto c'e' il
 * timer a 100 Hz. Si arrotonda per ECCESSO, cosi' una richiesta piu'
 * corta di un tick dorme davvero invece di tornare subito. */
int        nanosleep(const struct timespec *req, struct timespec *rem);

/* =============================================================================
 * clock_gettime — i due orologi di POSIX (@PTHREAD, 28 settembre 2026)
 *
 * CLOCK_REALTIME e' l'ora del calendario (timespec_get); CLOCK_MONOTONIC conta
 * dall'accensione e non torna mai indietro (uptime_ms). ! Il secondo e' quello
 * giusto per le scadenze: un orologio che l'utente rimette cambierebbe la
 * durata di un'attesa gia' cominciata. La risoluzione e' 10 ms per tutt'e due.
 * Un orologio sconosciuto rende -1 con EINVAL.
 * ============================================================================= */
typedef int clockid_t;
#define CLOCK_REALTIME            0
#define CLOCK_MONOTONIC           1
#define CLOCK_PROCESS_CPUTIME_ID  2
#define CLOCK_THREAD_CPUTIME_ID   3
#define CLOCK_MONOTONIC_RAW       4
#define CLOCK_REALTIME_COARSE     5
#define CLOCK_MONOTONIC_COARSE    6
#define CLOCK_BOOTTIME            7
int        clock_gettime(clockid_t orologio, struct timespec *ts);
/* CLOCK_REALTIME only (the others cannot be set, EINVAL as Linux); root */
int        clock_settime(clockid_t orologio, const struct timespec *ts);
int        clock_getres(clockid_t orologio, struct timespec *ts);
int        clock_getcpuclockid(int pid, clockid_t *orologio);   /* 0.388 */
/* (19/11/2026, voce 105) POSIX: returns the error, not -1. TIMER_ABSTIME
 * waits for that time on that clock; the CPU clocks are ENOTSUP. */
#define TIMER_ABSTIME 1
int        clock_nanosleep(clockid_t orologio, int flag, const struct timespec *req,
                           struct timespec *rem);

/* ! Tutte e quattro tornano 0, e non significa «root»: significa che su
 * EX-OS non esiste la domanda. Serve a OPENSSL_issetugid(), che chiede
 * «giro con privilegi non miei?» — e qui la risposta onesta e' no. */
/* ! RENDONO L'IDENTITA' VERA dal 17 agosto 2026: prima erano zero fisso, che
 * era onesto quando non c'erano utenti e sarebbe una bugia adesso.
 *
 * setuid() la puo' chiamare solo root e serve a scendere: e' cosi' che `login`
 * cambia utente senza che esista il bit setuid sui file. Rende 0, o -1 con
 * errno EPERM. */
int        setuid(unsigned int uid);
/* setgid: the group as the kernel keeps it (25 October 2026, MariaDB's
 * --user). Asking for the group one already has succeeds for anybody; another
 * group only for root, with SYS_SETUID, which keeps the uid. setgroups and
 * initgroups set the supplementary groups since kernel 0.404 (before, they
 * succeeded and changed nothing); EPERM for anyone but root, like Linux. */
int        setgid(unsigned int gid);
int        setgroups(size_t n, const unsigned int *gruppi);
int        getgroups(int dim, gid_t elenco[]);    /* here for <unistd.h>, as POSIX */
/* POSIX's real, effective and saved ids (kernel 0.397, vsftpd): -1 leaves
 * one as it is; root sets any, anyone else only to an id it holds (EPERM).
 * setreuid/setregid as Linux (the saved id follows a new effective one). */
int        setreuid(uid_t reale, uid_t effettivo);
int        setregid(gid_t reale, gid_t effettivo);
int        seteuid(uid_t uid);
int        setegid(gid_t gid);
int        setresuid(uid_t reale, uid_t effettivo, uid_t salvato);
int        setresgid(gid_t reale, gid_t effettivo, gid_t salvato);
int        initgroups(const char *utente, unsigned int gid);
/* getlogin: the user of the session, from $USER ("utente" without it); the
 * _r form copies it and gives ERANGE if it does not fit. */
char      *getlogin(void);
int        getlogin_r(char *buf, size_t dim);
/* crypt: the hash of a password in the setting's method ($exos$, $6$, $5$,
 * $1$; "*0" and EINVAL for any other), compared with getspnam's sp_pwdp
 * (<shadow.h>, <crypt.h>; voce 189). getusershell: the shells of
 * /boot/shells, /bin/sh without it. lib/libc_crypt.c. */
char      *crypt(const char *chiave, const char *impostazione);
char      *getusershell(void);
void       setusershell(void);
void       endusershell(void);
/* Consegna un file a un altro utente. Solo root; su FAT rende -1 con ENOSYS
 * invece di fingere. */
int        chown(const char *percorso, unsigned int uid, unsigned int gid);

/* Il framebuffer, e SOLO quello. Non serve essere root ne' un driver: e' una
 * capacita' stretta al posto di mmio_map, che mappa un indirizzo qualunque ed
 * e' riservata. Rende 0 con errno se non c'e' un framebuffer.
 * ! Dal kernel 0.359 e' di root e di chi siede a una console (login): a un
 * utente arrivato da telnet rende 0 con errno EPERM. */
void      *fb_map(void);
/* uid_t and gid_t as POSIX (voce 173: they were int, and FreeBASIC's
 * st_uid == geteuid() compared signed with unsigned); the same register */
uid_t      getuid(void);
/* The uid of another process (kernel 0.250); -1 and ESRCH if there is none.
 * A service uses it to know who sent a message: IPC does not carry it. */
int        proc_uid(int pid);
uid_t      geteuid(void);
gid_t      getgid(void);
gid_t      getegid(void);

/* Formatta una data secondo `fmt`. Ritorna i caratteri scritti (NUL
 * escluso), o 0 se non ci stavano — nel qual caso il contenuto di `buf`
 * non e' utilizzabile, come dice lo standard.
 *
 * ! NON HA TUTTE LE CONVERSIONI, e quelle che non ha le ricopia alla
 * lettera invece di ingoiarle. %z e %Z dicono sempre +0000 e UTC: EX-OS
 * non ha fusi orari. Vedi lib/libc.c per l'elenco di cosa c'e'. */
size_t     strftime(char *buf, size_t max, const char *fmt, const struct tm *tm);

/* La data in venticinque caratteri e un a capo: "Sun Aug  2 17:04:05 2026\n".
 * ! Il risultato sta in un buffer STATICO, sovrascritto dalla chiamata
 * dopo — come gmtime e localtime. */
char      *asctime(const struct tm *tm);
char      *ctime(const time_t *t);
/* The same in the caller's buffer, at least 26 bytes (POSIX). */
char      *asctime_r(const struct tm *tm, char *buf);
char      *ctime_r(const time_t *t, char *buf);

/* utime: the dates of a file (struct utimbuf in <utime.h>; NULL = now),
 * from kernel 0.373. See lib/libc.c, SYS_TEMPI. */
int        utime(const char *path, const void *tempi);

/* =============================================================================
 * Console virtuali
 *
 * Quattro schermi indipendenti, uno solo visibile per volta. Ogni
 * processo ne ha una — la eredita dal padre — e write(1, ...) finisce
 * sempre lì: un programma che gira su una console nascosta continua a
 * disegnare nel proprio buffer e si ritrova lo schermo intatto quando
 * l'utente ci torna sopra con Alt+F1..F4.
 *
 * La commutazione la fa il DRIVER TASTIERA quando riconosce Alt+Fn: un
 * normale programma non ha motivo di chiamare console_switch(), e
 * console_write() serve solo a chi deve scrivere su una console che non
 * e' la propria — cioe' al driver tastiera, per l'eco dei tasti.
 *
 * Struttura DUPLICATA A MANO da kernel/include/syscall.h e lib/libc.c.
 * ============================================================================= */
typedef struct {
    unsigned int totale;    /* quante console esistono */
    unsigned int mia;       /* quella del processo chiamante */
    unsigned int visibile;  /* quella attualmente a video */

    /* PID in primo piano sulla console del chiamante, 0 se nessuno.
     *
     * Serve a chi prende la tastiera parlando DIRETTAMENTE al servizio
     * 'kbd' via IPC — la modalita' raw di /bin/gfedit — perche' quella
     * strada non passa da sys_read e la guardia del kernel non la vede.
     * Un programma del genere deve controllare da se' di essere in primo
     * piano: se lo lanciassero con '&' ruberebbe i tasti alla shell, che
     * resterebbe bloccata in attesa di una riga che non arriverebbe mai. */
    unsigned int fg;
} ConsoleInfo;

int console_info(ConsoleInfo *ci);
int console_switch(unsigned int n);

/* Chi tiene la console della GRAFICA. `azione`: 0 chiedi (rende il numero
 * della console, -1 se nessuna), 1 prendi (quella del chiamante), 2 lascia;
 * kernel 0.392 (voce 184): 3 pausa per un cambio di modo, 4 riprendi, 5 il
 * pid di chi la tiene (un kernel piu' vecchio: il numero della console).
 *
 * ! LO STATO STA NEL KERNEL, non nel server grafico: quando il server muore —
 * anche ucciso — qualcuno deve poter dire «li' non c'e' piu' niente», e un
 * flag tenuto dal server morirebbe con lui lasciando la porta aperta su una
 * stanza vuota. Il kernel ricontrolla da se' che chi l'aveva presa sia vivo. */
int console_grafica(int azione);

/* The text of the GRAPHICS console — the desktop's log: every line of its
 * cells, trailing blanks cut, '\n' after each, at most max bytes and no
 * '\0'. Returns the bytes written, -1 when no graphics is running, a
 * negative error when the graphics belongs to another user. The window that
 * shows it is «Registro di sistema» (@EXWIN-LOG, 26 September 2026). */
int console_testo(char *buf, unsigned int max);

/* The same log as a RING: the last 32 KB written to the graphics console,
 * not just what is on its screen, each line starting «hh:mm:ss   pid  ».
 * Same returns as console_testo; on a kernel older than 0.220 a negative
 * error (ENOSYS), and then console_testo is what there is. */
int console_registro(char *buf, unsigned int max);

/* Who Ctrl+C stops on text console n: the pid the shell declared with
 * pty_ctl(0, PTY_CTL_FG, pid) on that console, 0 if nobody — the shell is at
 * its prompt — or if that process is gone. Only root may ask; it is the
 * keyboard driver's question (@TASTI-SISTEMA, 28 September 2026). A negative
 * error on a kernel older than 0.221. */
int console_ctrlc(unsigned int n);
/* The keyboard driver tells the kernel how many bytes a read on text
 * console n would find now, so that poll() on the console works (kernel
 * 0.279). Root only. */
int console_pronto(unsigned int n, unsigned int quanti);
int console_write(unsigned int n, const void *buf, unsigned int len);

/* =============================================================================
 * console_setfg — dichiara chi ha la tastiera su questa console
 *
 * ! CHI LANCIA UN PROGRAMMA INTERATTIVO DEVE PASSARGLI IL PRIMO PIANO, e
 * poi riprenderselo. sys_read su stdin serve SOLO il processo dichiarato in
 * primo piano: a tutti gli altri rende zero, cioe' fine dell'input. E' il
 * controllo dei job — un comando lanciato con '&' non deve rubare la
 * tastiera alla shell — ma vale per chiunque, non solo per il background.
 *
 * Il modo in cui si sbaglia non somiglia a un errore. Un programma che ne
 * lancia un altro senza cedere il primo piano lo condanna a leggere zero
 * byte da ogni domanda: le risposte diventano tutte quella predefinita, e
 * l'utente vede scorrere le domande senza poterci mettere mano. Nessun
 * messaggio, nessun codice d'errore — solo scelte fatte da nessuno.
 *
 *     pid = spawn(prog, argv);
 *     console_setfg((unsigned)pid);        <- adesso legge lui
 *     waitpid(pid, &stato, 0);
 *     console_setfg((unsigned)getpid());   <- e adesso di nuovo io
 *
 * La shell lo fa da sempre (avvia_figlio in bin/sh/shell.c); e' chi sta in
 * mezzo — install che lancia toolinst — a doverselo ricordare.
 * ============================================================================= */
int console_setfg(unsigned int pid);

/* Millisecondi dall'avvio. Serve a dare una scadenza REALE a un'attesa
 * senza contare iterazioni (che dipende dalla velocita' della CPU) e senza
 * dormire a passi (che non puo' scendere sotto il tick da 10 ms).
 *
 * Avanza a scatti di 10 (PIT a 100Hz) e torna a zero dopo ~24,8 giorni:
 * confrontare sempre DIFFERENZE fra due letture in aritmetica senza segno,
 *   unsigned inizio = uptime_ms();
 *   ... while (uptime_ms() - inizio < timeout_ms) ...
 * che attraversa il wrap correttamente. Mai confrontare valori assoluti. */
unsigned int uptime_ms(void);

/* =============================================================================
 * Stato della memoria fisica, per fascia. Valori in KB; "usata" = totale -
 * libera. STRUTTURA DUPLICATA A MANO da kernel/include/syscall.h (stessa
 * convenzione di DirEntry): deve restare identica, e meminfo() fallisce
 * con -EINVAL se le due copie divergono di dimensione.
 *
 * Le fasce sono quelle dell'architettura PC:
 *   convenzionale  < 640 KB
 *   superiore/UMA  640 KB - 1 MB (BIOS, video, ROM)
 *   estesa (XMS)   >= 1 MB, dove vive tutto il sistema
 *
 * I campi ems_* (memoria ESPANSA) valgono sempre 0, e non e' una lacuna:
 * l'espansa e' un meccanismo a banchi commutati per superare il limite di
 * 1 MB del modo reale su 8086/286. Su un 386+ in modo protetto con
 * paginazione quel limite non esiste e tutta la RAM oltre 1 MB e'
 * direttamente indirizzabile come estesa. Vedi il commento esteso in
 * kernel/include/syscall.h.
 * ============================================================================= */
/* EX-OS's own: hidden from third-party code (afdko has its own MemInfo) */
#ifndef EXOS_SOLO_POSIX
typedef struct {
    unsigned int conv_total_kb, conv_free_kb;
    unsigned int uma_total_kb,  uma_free_kb;
    unsigned int ext_total_kb,  ext_free_kb;
    unsigned int ems_total_kb,  ems_free_kb;
    unsigned int total_kb,      free_kb;
    unsigned int page_size;
    /* from kernel 0.276: the swap area, all 0 without one (or on an older
     * kernel: meminfo() then asks with the old size) */
    unsigned int swap_total_kb, swap_used_kb;   /* the area, KB in use     */
    unsigned int swap_out, swap_in;             /* pages out / back since boot */
} MemInfo;

/* Riempie *mi. Ritorna 0, o un valore negativo in caso di errore. */
int meminfo(MemInfo *mi);
#endif /* !EXOS_SOLO_POSIX */

/* =============================================================================
 * I processori della macchina, come li ha trovati il kernel all'avvio.
 * STRUTTURA DUPLICATA A MANO da kernel/include/smp.h (SmpInfo, SmpCpu): deve
 * restare identica, e cpu_info() fallisce con -EINVAL se divergono.
 *
 * `n` dice quanti ce ne sono; quanti lavorano lo dice lo stato di ognuno
 * (CPU_STATO_LAVORA, piu' quello d'avvio). Dal kernel 0.319 lavorano tutti
 * per difetto (smp = 2).
 * ============================================================================= */
/* cpu_info() fills the first 16 (the structure of programs built up to
 * kernel 0.318); cpu_info_tutti() gives all of them. */
#define CPU_INFO_MAX        16

#define CPU_FONTE_NESSUNA   0   /* nessuna tabella: un processore */
#define CPU_FONTE_ACPI      1   /* ACPI, tabella MADT */
#define CPU_FONTE_MP        2   /* tabella MultiProcessor 1.4 */
#define CPU_FONTE_MP_FISSA  3   /* MP, configurazione predefinita */

#define CPU_STATO_AVVIO     1   /* quello su cui gira EX-OS */
#define CPU_STATO_FERMO     2   /* acceso, in attesa: riceve timer e messaggi */
#define CPU_STATO_MUTO      3   /* svegliato, non ha risposto */
#define CPU_STATO_LASCIATO  4   /* elencato, non svegliato (vedi motivo) */
#define CPU_STATO_LAVORA    5   /* esegue processi (smp = 2 in kernel.cfg, dalla 0.246) */

#define CPU_MOTIVO_NESSUNO  0
#define CPU_MOTIVO_CFG      1   /* kernel.cfg: smp = 0 */
#define CPU_MOTIVO_X2APIC   2   /* APIC in modo x2APIC */
#define CPU_MOTIVO_SPENTO   3   /* APIC locale spento dal BIOS */
#define CPU_MOTIVO_MEMORIA  4   /* niente memoria per mappare o per le pile */

typedef struct {
    unsigned char apic_id;
    unsigned char stato;        /* CPU_STATO_* */
    unsigned char apic_ver;
    unsigned char numero;       /* kernel 0.319: its number when it works (0 the boot
                                 * one, as cpu, sched_getcpu and /proc/stat count),
                                 * 255 otherwise; up to 0.318 always 0 */
    unsigned int  firma;        /* CPUID.1 EAX; 0 se il processore non ha risposto */
    unsigned int  capacita;     /* CPUID.1 EDX */
    unsigned int  battiti;      /* interrupt del suo timer ricevuti (100 al secondo) */
    unsigned int  messaggi;     /* messaggi da un altro processore ricevuti */
} CpuVoce;

typedef struct {
    unsigned int n;             /* processori elencati (almeno 1) */
    unsigned int fermi;         /* quanti in piu' hanno risposto */
    unsigned int fonte;         /* CPU_FONTE_* */
    unsigned int motivo;        /* CPU_MOTIVO_* */
    unsigned int apic_locale;   /* indirizzo fisico, 0 se non c'e' */
    unsigned int n_ioapic;
    unsigned int ioapic;        /* indirizzo fisico del primo */
    unsigned int troppi;        /* elencati e non tenuti dal kernel: memoria finita */
    unsigned int timer_per_tick;/* conteggi del timer dell'APIC in 10 ms; 0 = non misurato */
    unsigned int tick;          /* tick del sistema (100 al secondo) alla chiamata */
    CpuVoce      cpu[CPU_INFO_MAX];
} CpuInfo;

/* Riempie *ci. Ritorna 0, o un valore negativo in caso di errore.
 * ! Ogni chiamata manda anche un messaggio a ogni processore in attesa: chi
 * richiama poco dopo vede `messaggi` cresciuto di uno su ciascuno. */
int cpu_info(CpuInfo *ci);
/* Every processor, no ceiling (kernel 0.319): malloc'd, room for ci->n
 * entries (cpu[] goes past CPU_INFO_MAX); free() it. NULL on error. */
CpuInfo *cpu_info_tutti(void);

/* Where threads may run, and processors reserved to a process (kernel
 * 0.319). A set is an array of 32-bit words, bit n = processor n (the
 * numbers hwinfo shows; 0 = the boot processor). pid 0 = the calling
 * thread. Each returns >= 0, or -errno.
 *   cpu_aff_leggi   fills the set; returns the words a full set needs
 *   cpu_aff_scrivi  sets it (own processes, or root); -EINVAL if it would
 *                   leave no usable processor
 *   cpu_riserva     processor `cpu` only for the process `pid`, whose
 *                   threads go there (root; never processor 0)
 *   cpu_libera      processor `cpu` back to everybody (root)
 *   cpu_riserve     the owner (pid of the process, 0 = nobody) of each
 *                   processor at work; returns how many work
 *   cpu_qui         the processor the caller is running on */
int cpu_aff_leggi(int pid, unsigned int *set, unsigned int parole);
int cpu_aff_scrivi(int pid, const unsigned int *set, unsigned int parole);
int cpu_riserva(int pid, unsigned int cpu);
int cpu_libera(unsigned int cpu);
int cpu_riserve(unsigned int *chi, unsigned int quanti);
int cpu_qui(void);
int cpu_lavora(void);       /* mette al lavoro i processori parcheggiati (root) */

/* Il registro dei messaggi del kernel (kernel 0.242): quel che ha detto
 * all'avvio (quale = 0, fino a 32 KB, mai sovrascritto) e gli ultimi messaggi
 * (quale = 1, un anello di 32 KB). Rende i byte copiati o un -errno. */
int klog_leggi(char *buf, unsigned int byte, int quale);

/* Passa all'AHCI, per questa sessione, i dischi che il controller offre anche
 * di li' (kernel 0.245, solo amministratore). Rende quanti, o un -errno. */
int ahci_passa(void);

/* The machine resets itself in `secondi` unless called again; 0 = off (root). */
int guardia_imposta(unsigned int secondi);

/* cpufreq_info / cpufreq_modo - the CPU frequency (kernel 0.311, SYS_CPUFREQ
 * 261, voce 78). The SAME structure as kernel/include/cpufreq.h, field by
 * field: change both. mhz[0] is the fastest state; mhz 0 = the formula for
 * this family is not known. cpufreq_modo is for root; 0, or -1 with errno
 * (EPERM, EINVAL, ENODEV when this CPU has no control). See /dev/cpufreq.drv. */
#define CPUFREQ_STATI_MAX   16
#define CPUFREQ_CPU_MAX     16
#define CPUFREQ_NESSUNO     0
#define CPUFREQ_AMD_PSTATE  1
#define CPUFREQ_INTEL_EIST  2
#define CPUFREQ_NO_CPUID        1
#define CPUFREQ_NO_SUPPORTO     2
#define CPUFREQ_NO_VIRTUALE     3
#define CPUFREQ_NO_TSC          4
#define CPUFREQ_NO_BIOS         5
#define CPUFREQ_NO_HWP          6
#define CPUFREQ_NO_STATI        7
#define CPUFREQ_NO_CORE2        8   /* Core 2: pairs in dmesg, not driven yet (kernel 0.342) */
#define CPUFREQ_SPENTO      0
#define CPUFREQ_AUTO        1
#define CPUFREQ_MAX         2
#define CPUFREQ_MIN         3
#define CPUFREQ_FISSO       4
#define CPUFREQ_IGNOTO      0xFFFFFFFFu
#define CPUFREQ_OP_INFO     0
#define CPUFREQ_OP_MODO     1
typedef struct {
    unsigned int versione;
    unsigned int tipo, perche;
    unsigned int famiglia, modello;
    unsigned int n;
    unsigned int mhz[CPUFREQ_STATI_MAX];
    unsigned int primo, ultimo;
    unsigned int modo, fisso;
    unsigned int su, giu;
    unsigned int ncpu;
    unsigned int cpu_stato[CPUFREQ_CPU_MAX];
    unsigned int cpu_carico[CPUFREQ_CPU_MAX];
    unsigned int cpu_cambi[CPUFREQ_CPU_MAX];
} CpuFreqInfo;
int cpufreq_info(CpuFreqInfo *i);
int cpufreq_modo(unsigned int modo, unsigned int fisso);

/* attivita_tocca / attivita_da - when the machine was last used (kernel
 * 0.312, SYS_ATTIVITA 262, voce 78 b). The input drivers call attivita_tocca
 * at every key, click and mouse movement; /dev/dpms.drv calls attivita_da,
 * the milliseconds since then (since boot if nobody touched), to switch the
 * screen off. -1 with errno ENOSYS on a kernel older than 0.312: tocca is
 * then a no-op, which is what an input driver wants. A player showing a
 * video may call attivita_tocca too, to keep the screen on. */
void attivita_tocca(void);
int  attivita_da(void);

/* The pass with an HBA reset, verified against IDE (kernel 0.295, root only).
 * 2 = reads and a write are fine, 1 = reads fine and no free sector to write
 * on, 0 = nothing to pass. A failed comparison resets the machine. */
int ahci_prova(void);
int ahci_col_reset(void);    /* 1 if this session's pass was ahci_prova */

/* Scrive nel log del kernel i registri dei controller che potrebbero essere
 * AHCI, in sola lettura (si leggono con `dmesg AHCI`). Quanti, o un -errno. */
int ahci_guarda(void);

/* Senza cambiare niente: 0 = nessun disco da passare all'AHCI, 1 = ce n'e' uno
 * che potrebbe e sta ancora sui registri IDE, 2 = e' gia' passato. Un valore
 * negativo e' un -errno (kernel vecchio, o non si e' amministratore). */
int ahci_stato(void);

/* =============================================================================
 * Descrizione di un processo e dei suoi stack. DUPLICATA A MANO in
 * kernel/include/syscall.h e lib/libc.c: deve restare identica, e
 * procinfo() fallisce con -EINVAL se le copie divergono di dimensione.
 *
 *   ustack_top    indirizzo piu' alto dello stack utente (fisso)
 *   ustack_base   pagina piu' bassa ATTUALMENTE mappata; scende quando lo
 *                 stack cresce su fault. top - base = RAM impegnata ORA
 *   ustack_limit  confine della riserva. top - limit = spazio riservato.
 *                 0 = task kernel, che non ha stack utente
 *   kstack_*      stack kernel: allocato per intero alla creazione e mai
 *                 cresciuto, li' la dimensione e' ancora fissa
 * ============================================================================= */
/* ! HIDDEN FROM THIRD-PARTY CODE (EXOS_SOLO_POSIX): «ProcInfo» is also a
 * struct of LLVM (lib/TargetParser/X86TargetParser.cpp, 16 October 2026). */
#ifndef EXOS_SOLO_POSIX
#define PROCINFO_NAME_MAX   32
#define PROCINFO_MAX_BATCH  16   /* voci per chiamata */

typedef struct {
    unsigned int pid;
    unsigned int ppid;
    unsigned int state;     /* 1=READY 2=RUNNING 3=BLOCKED 4=ZOMBIE 5=SLEEPING */
    unsigned int prio;
    char         name[PROCINFO_NAME_MAX];
    unsigned int ustack_top;
    unsigned int ustack_base;
    unsigned int ustack_limit;
    unsigned int kstack_base;
    unsigned int kstack_top;
} ProcInfo;

/* Riempie fino a max voci partendo dalla start-esima (paginazione come
 * listdir_from). Ritorna quante ne ha scritte, 0 quando sono finite. */
int procinfo(ProcInfo *buf, unsigned int max, unsigned int start);

/* I processi con utente, file aperti e montaggio del programma; con `punto`
 * (es. "/" o "/disk") solo quelli che lo usano, e `perche` dice come
 * (@RDBOOT passo 4). DUPLICATA A MANO da kernel/include/syscall.h: deve
 * restare identica, la misura viaggia con la chiamata. Paginazione come
 * procinfo; punto NULL = tutti. */
#define PROCUSO_PUNTO_MAX   24
#define PROCUSO_PROGRAMMA   1u    /* il suo eseguibile sta li' (aperto)     */
#define PROCUSO_FILE        2u    /* ha file aperti li'                     */
#define PROCUSO_CARTELLA    4u    /* la sua directory corrente e' li'       */

typedef struct {
    unsigned int pid;
    unsigned int ppid;
    unsigned int state;     /* come ProcInfo */
    unsigned int uid;
    unsigned int perche;    /* PROCUSO_*: solo con un punto */
    unsigned int n_file;    /* file aperti: su quel punto, o in tutto */
    char         name[PROCINFO_NAME_MAX];
    char         punto_prog[PROCUSO_PUNTO_MAX];  /* "" = in RAM */
} ProcUso;

int proc_uso(ProcUso *buf, unsigned int max, unsigned int start, const char *punto);
#endif /* !EXOS_SOLO_POSIX: ProcInfo */

/* =============================================================================
 * Disco fisico e sua tabella delle partizioni. DUPLICATA A MANO in
 * kernel/include/syscall.h e lib/libc.c: deve restare identica.
 *
 * I 64 bit viaggiano spezzati in _lo/_hi per non dover concordare un
 * allineamento a 8 byte fra kernel e libc attraverso l'ABI.
 *
 * settori_*  quanto il disco dichiara ORA (IDENTIFY DEVICE)
 * nativi_*   capacita' di fabbrica (READ NATIVE MAX ADDRESS)
 * clippato   1 se nativi > settori: c'e' spazio NASCOSTO. E' il caso di un
 *            disco da 64 GB che si presenta come da 32, per una HPA
 *            attiva o per un jumper di limitazione.
 * ============================================================================= */
/* ! NASCOSTI AL CODICE DI TERZI (EXOS_SOLO_POSIX): «DiskInfo» e' anche una
 * struttura di Gecko (xpcom/base/nsSystemInfo.h). */
#ifndef EXOS_SOLO_POSIX
#define DISKINFO_MAX_PART   16

/* Schema */
#define PT_SCHEMA_NESSUNO   0
#define PT_SCHEMA_MBR       1
#define PT_SCHEMA_GPT       2

/* Anomalie (maschera) — vedi kernel/include/mbr.h per il dettaglio */
#define PT_PROB_FIRMA       0x0001
#define PT_PROB_OLTRE_FINE  0x0002
#define PT_PROB_SOVRAPP     0x0004
#define PT_PROB_CATENA      0x0008
#define PT_PROB_BOOTFLAG    0x0010
#define PT_PROB_GPT         0x0020
#define PT_PROB_VUOTA       0x0040
#define PT_PROB_TROPPE_EXT  0x0080
#define PT_PROB_TRONCATA    0x0100
#define PT_PROB_SETTORE0    0x0200
#define PT_PROB_GPT_COPIA   0x0400
#define PT_PROB_GPT_ROTTA   0x0800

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

/* Riempie *di per l'unita' idx (0..3). Ritorna 0 anche se lo slot e'
 * vuoto: in quel caso di->presente vale 0. */
int diskinfo(unsigned int idx, DiskInfo *di);
#endif /* EXOS_SOLO_POSIX */

/* Dispositivo a blocchi. `primo`/`settori` sono la FINESTRA: ogni accesso
 * viene tradotto e rifiutato se ne esce. DUPLICATA A MANO in
 * kernel/include/syscall.h e lib/libc.c. */
#define BLKINFO_NOME_MAX    12
typedef struct {
    char         nome[BLKINFO_NOME_MAX];
    unsigned int tipo;          /* 1 floppy, 2 disco, 3 partizione, 4 CD,
                                 * 5 servito da un processo (una chiavetta) */
    unsigned int sola_lettura;
    unsigned int primo_lo, primo_hi;
    unsigned int settori_lo, settori_hi;
    /* 1 = il driver che lo serviva e' morto mentre era montato: c'e' ancora
     * ma ogni accesso rende errore, e va smontato. */
    unsigned int guasto;
} BlkInfo;

int blkinfo(BlkInfo *buf, unsigned int max, unsigned int start);

/* =============================================================================
 * Montaggi
 *
 * `punto` e' un percorso assoluto ("/disk") e NON deve esistere gia': i
 * punti di montaggio sono virtuali e compaiono nell'elenco della root
 * perche' li aggiunge il VFS. Montare su un nome esistente viene
 * rifiutato invece di nasconderlo in silenzio.
 *
 * I montaggi sono in lettura/scrittura salvo MNT_SOLA_LETTURA; su un
 * montaggio in sola lettura ogni tentativo di modifica torna -EROFS.
 * ============================================================================= */
#ifndef EXOS_SOLO_POSIX      /* GIO has a MountInfo and a mount() of its own (voce 160) */
#define MOUNTINFO_PUNTO_MAX 24

typedef struct {
    char         punto[MOUNTINFO_PUNTO_MAX];
    char         dev[BLKINFO_NOME_MAX];
    unsigned int fs;             /* 12, 16, 32 FAT; 2, 3, 4 ext; 9 ISO 9660; 10 proc */
    unsigned int sola_lettura;
} MountInfo;

/* flag: MNT_SOLA_LETTURA per montare senza permettere modifiche. */
#define MNT_SOLA_LETTURA 0x0001

int mount(const char *dev, const char *punto, unsigned int flag);
int umount(const char *punto);
int mountinfo(MountInfo *buf, unsigned int max, unsigned int start);
#endif /* !EXOS_SOLO_POSIX: Montaggi */

/* =============================================================================
 * Installazione dell'avvio su disco
 *
 * `punto` e' un punto di montaggio GIA' ATTIVO in scrittura ("/disk") che
 * contiene /BOOT/STAGE2.BIN e /BOOT/KERNEL.BIN.
 *
 * Il kernel scrive l'MBR (solo il codice: la tabella delle partizioni non
 * viene toccata) e il settore di avvio della partizione (conservandone il
 * BPB), con dentro la mappa dei settori dei due file.
 *
 * ! La mappa vale finche' quei file non si spostano: ricopiare il kernel
 * OBBLIGA a rieseguire l'installazione. -29 (ESPIPE) significa che un file
 * e' frammentato e non riassumibile in un intervallo unico.
 * ============================================================================= */
typedef struct {
    unsigned int s2_lba, s2_cnt;
    unsigned int k_lba,  k_cnt;   /* primo intervallo, e settori TOTALI */
    unsigned int k_next;          /* in quanti intervalli e' spezzato */
    unsigned int disco;
    unsigned int voce;
} BootInstallInfo;

int bootinstall(const char *punto, BootInstallInfo *info);

/* ! CALCOLA LA MAPPA E NON SCRIVE NIENTE. Serve a sapere se due file
 * sarebbero mappabili PRIMA di cancellare quelli che funzionano: su FAT la
 * mappa ammette un solo intervallo, e un kernel cresciuto di qualche KB
 * puo' non entrarci piu'. I nomi sono senza directory e minuscoli (la
 * directory e' sempre /boot), NULL per quelli predefiniti. */
int bootverify(const char *punto, const char *nome_s2, const char *nome_k,
               BootInstallInfo *info);

/* =============================================================================
 * Scrittura della tabella delle partizioni
 *
 * Si passano SEMPRE tutti e quattro gli slot delle primarie, anche quelli
 * liberi (tipo = 0): una tabella e' un oggetto unico, e consegnarla una
 * voce alla volta darebbe stati intermedi in cui le partizioni si
 * sovrappongono, che il kernel non potrebbe validare.
 *
 * Il kernel RIFIUTA in blocco — senza scrivere niente — una proposta che
 * abbia una qualunque delle anomalie che `disk` sa segnalare, piu' due
 * casi che riguardano solo la scrittura: un disco GPT, e un'estesa che
 * contiene partizioni logiche e che la proposta sposterebbe o
 * cancellerebbe (le logiche da qui non si toccano).
 *
 * Rifiuta anche se una partizione di quel disco e' MONTATA — compresa la
 * root, se il sistema sta girando da li'.
 *
 * In caso di -22 (EINVAL) il campo `problemi` contiene la maschera
 * PT_PROB_* di cosa non andava: usala per dire all'utente quale controllo
 * non e' passato invece di un generico "rifiutata".
 *
 * Dopo il successo i dispositivi hd<n>p* sono gia' aggiornati: non serve
 * riavviare.
 *
 * ! Non formatta niente. Le partizioni nuove contengono quello che c'era
 * prima in quei settori.
 * ============================================================================= */
#define PARTWRITE_MAX_VOCI  4

typedef struct {
    unsigned int attiva;                  /* 0x00, oppure 0x80 = avviabile */
    unsigned int tipo;                    /* byte di tipo MBR; 0 = slot libero */
    unsigned int inizio_lo,  inizio_hi;   /* LBA assoluto del primo settore */
    unsigned int settori_lo, settori_hi;  /* lunghezza in settori */
} PartVoce;

typedef struct {
    unsigned int problemi;                  /* USCITA: maschera PT_PROB_* */
    PartVoce     voce[PARTWRITE_MAX_VOCI];  /* voce[i] = slot i+1 */
} PartTabella;

int partwrite(unsigned int disco, PartTabella *tab);

/* =============================================================================
 * Settori grezzi di una partizione
 *
 * Serve a scrivere un filesystem dentro una partizione: le strutture di un
 * volume — settore di avvio, tabelle FAT, directory radice — nessun
 * filesystem montato sa produrle, perche' il filesystem e' proprio cio' che
 * si sta creando.
 *
 * Il kernel accetta SOLO nomi di partizione ("hd0p1"), mai un disco intero
 * ("hd0") ne' il floppy. Non e' una limitazione arbitraria: e' cio' che
 * rende la tabella delle partizioni irraggiungibile da qui. Il settore 0
 * non appartiene a nessuna partizione, quindi non esiste una coppia
 * (nome, lba) che lo raggiunga.
 *
 * Rifiuta anche una partizione MONTATA: sopra c'e' una cache write-back, e
 * scriverci sotto significa che il primo sync ci ricopre i settori vecchi.
 *
 * `lba` e' RELATIVO alla partizione: 0 e' il suo primo settore, non quello
 * del disco. Ogni accesso fuori dalla finestra viene rifiutato.
 *
 * Al massimo BLKIO_MAX_SETT settori per chiamata. Ritornano quanti ne hanno
 * trasferiti, o un errno negativo: -1 (EPERM) non e' una partizione,
 * -16 (EBUSY) e' montata, -2 (ENOENT) non esiste, -22 (EINVAL) fuori
 * finestra o n fuori scala.
 * ============================================================================= */
#define BLKIO_MAX_SETT      64      /* 32 KB per chiamata */

int blkread (const char *dev, unsigned int lba, unsigned int n, void *buf);
int blkwrite(const char *dev, unsigned int lba, unsigned int n, const void *buf);

/* =============================================================================
 * Cambia la dimensione di un file
 *
 * ALLUNGARE non alloca niente: lo spazio in mezzo diventa un BUCO, che si
 * legge come zeri e non occupa spazio sul volume finche' non ci si scrive.
 * E' il modo di creare un file grande senza consumare il disco.
 *
 * ACCORCIARE libera i blocchi in coda. I byte oltre la nuova dimensione
 * sono persi: riallungando si ottengono zeri, non i dati di prima.
 *
 * -38 (ENOSYS) sul floppy: fat12.c non ha un troncamento. -30 (EROFS) su
 * un montaggio in sola lettura, -21 (EISDIR) su una directory.
 * ============================================================================= */
#if defined(EXOS_OFF64) || defined(__x86_64__)
int truncate(const char *path, off_t size) EXOS_LFS(truncate);
#else
int truncate(const char *path, unsigned int size);
#endif
int truncate64(const char *path, off64_t size);




/* Flag open */
#define O_RDONLY    0
#define O_WRONLY    1
#define O_RDWR      2
#define O_CREAT     0x40
#define O_TRUNC     0x200
#define O_APPEND    0x400
#define O_NONBLOCK  0x800
/* Accettati e tolti dalla libc prima del kernel (i numeri di Linux):
 * O_NOFOLLOW
 * perche' non ci sono collegamenti simbolici da non seguire, O_NOCTTY
 * (0.409) vale per /dev/pts/N: senza, il primo terminale che apre
 * chi guida una sessione diventa il suo (vedi setsid). */
#define O_NOCTTY    0x100
#define O_NOFOLLOW  0x20000
/* O_DIRECTORY (1/12/2026): ENOTDIR if not a directory; the libc remembers
 * the path of a directory it opens, for openat & c. (see below) */
#define O_DIRECTORY 0x10000
/* O_CLOEXEC reaches the kernel (0.349): the descriptor closes at exec */
#define O_CLOEXEC   0x80000
/* (18/11/2026, Qt) every open is already large (lseek64 at 32 bit): 0 as on
 * x86_64 Linux and musl */
#define O_LARGEFILE 0
#define O_ACCMODE   3

/* =============================================================================
 * Un secondo descrittore sullo stesso file — dup, dup2, fcntl
 *
 * ! CONDIVIDONO IL FILE E LA POSIZIONE, come su POSIX, dal kernel 0.326:
 * una read() da uno sposta anche l'altro, e cosi' fra padre e figlio dopo
 * spawn o fork (voce 94: `sh x.sh > log &` e il suo figlio in sottofondo si
 * scrivevano sopra). Fino alla 0.325 ognuno teneva la sua posizione. Finche'
 * ne resta uno, il file non si chiude, che e' il motivo per cui dup() esiste.
 *
 * dup2() e' anche l'unico modo di sostituire stdin/stdout/stderr: close()
 * su 0, 1 o 2 e' rifiutata apposta, perche' lascerebbe il processo senza
 * uscita, mentre chi arriva da dup2 il rimpiazzo ce l'ha gia'.
 * ============================================================================= */
#define F_DUPFD     0
#define F_GETFD     1
#define F_SETFD     2
#define F_GETFL     3
#define F_SETFL     4
/* Signal-driven I/O, Linux's numbers (D58, 17 December 2026: alsa-lib's hw
 * plugin names them). Since kernel 0.394 (D67) the owner gets SIGIO, or
 * F_SETSIG's signal with si_fd, si_band and si_code POLL_IN / POLL_OUT, when
 * a pipe, a unix socket, a pty, the console, an eventfd or inotify becomes
 * ready (kernel/include/asincrono.h). The sockets of ip.drv (TCP, UDP) are
 * the libc's: there F_SETOWN still says EOPNOTSUPP. */
#define O_ASYNC     0x2000
#define FASYNC      O_ASYNC
#define F_SETOWN    8
#define F_GETOWN    9
#define F_SETSIG    10
#define F_GETSIG    11
/* F_GETOWN of a group is negative, which a return value cannot tell from
 * an errno: fcntl asks with F_GETOWN_EX, as glibc does (kernel 0.394) */
#define F_SETOWN_EX 15
#define F_GETOWN_EX 16
#define F_OWNER_TID  0
#define F_OWNER_PID  1
#define F_OWNER_PGRP 2
/* struct f_owner_ex: <fcntl.h>. Here its field 'type' reached every program
 * that includes <stdint.h>, and openlibm has a macro with that name. */
/* memfd seals (kernel 0.396): on a memfd_create(MFD_ALLOW_SEALING) */
#define F_GETPIPE_SZ 1032       /* 65536 since kernel 0.409; there is no F_SETPIPE_SZ */
#define F_ADD_SEALS  1033
#define F_GET_SEALS  1034
#define F_SEAL_SEAL          0x0001
#define F_SEAL_SHRINK        0x0002
#define F_SEAL_GROW          0x0004
#define F_SEAL_WRITE         0x0008
#define F_SEAL_FUTURE_WRITE  0x0010

/* FD_CLOEXEC (kernel 0.349): exec closes the descriptor, as on every Unix.
 * Up to 0.348 F_GETFD answered 0 and fork + exec kept every descriptor.
 * F_DUPFD_CLOEXEC is F_DUPFD with the bit on the copy; dup, dup2 and
 * F_DUPFD clear it. spawn() still hands the child only what it names. */
#define FD_CLOEXEC  1
#define F_DUPFD_CLOEXEC 1030

int dup(int fd);
int dup2(int vecchio, int nuovo);
int dup3(int vecchio, int nuovo, int flag);    /* flag: O_CLOEXEC (0.349) */
int fcntl(int fd, int cmd, ...) EXOS_LFS(fcntl);
/* lockf: Linux's numbers */
#define F_ULOCK 0
#define F_LOCK  1
#define F_TLOCK 2
#define F_TEST  3
int lockf(int fd, int cmd, off_t lung) EXOS_LFS(lockf);
int lockf64(int fd, int cmd, long long lung);

/* =============================================================================
 * Posizionamento e informazioni sui file
 *
 * st_attr usa le convenzioni FAT su TUTTI i filesystem, perche' sono
 * quelle che i programmi gia' interpretano: 0x10 directory, 0x01 sola
 * lettura.
 *
 * st_ident e' l'IDENTITA' dell'oggetto: due percorsi danno lo stesso
 * numero se e solo se sono lo stesso file o la stessa directory, su
 * qualunque filesystem e attraverso i montaggi. Si chiamava
 * st_first_clus e valeva 0 fuori da FAT — con le conseguenze raccontate
 * sopra stat_interno() in kernel/fs/vfs.c. E' anche cio' che finisce in
 * st_ino di `struct stat`.
 * ============================================================================= */
#define SEEK_DATA   3       /* the next data from here, ENXIO if none (K11) */
#define SEEK_HOLE   4       /* the next hole; the end of the file is one */
#define SEEK_SET    0
#define SEEK_CUR    1
#define SEEK_END    2

/* Dalla 0.339 (SYS_STAT 268) porta anche modo, proprietario, collegamenti
 * e tempi Unix: 56 byte a 32 e a 64 bit. Copia di kernel/include/syscall.h.
 * Fino alla 0.338 erano cinque campi, con la data in formato FAT. */
typedef struct {
    unsigned long long st_size;
    long long          st_mtime;    /* secondi Unix, 0 = il volume non la tiene */
    long long          st_atime;
    long long          st_ctime;
    unsigned int       st_ident;
    unsigned int       st_nlink;
    unsigned int       st_mode;     /* tipo e permessi POSIX, quelli del volume */
    unsigned int       st_uid;
    unsigned int       st_gid;
    unsigned short     st_attr;
    unsigned short     st_riserva;
} Stat;

/* Attributi FAT, da usare su Stat.st_attr. Si chiamavano S_ISDIR e
 * S_ISREG fino ad agosto 2026: quei due nomi sono di POSIX e li' operano
 * su st_mode, che e' un'altra cosa. Due macro con lo stesso nome e un
 * campo diverso in ingresso sono un errore che non si vede — compila,
 * gira, risponde sbagliato — quindi qui hanno preso il prefisso del
 * sistema a cui appartengono. */
#define EXOS_ATTR_DIR(attr)     (((attr) & 0x10) != 0)
#define EXOS_ATTR_REG(attr)     (((attr) & 0x10) == 0)
#define EXOS_ATTR_RDONLY(attr)  (((attr) & 0x01) != 0)

/* =============================================================================
 * struct stat — la forma POSIX della stessa informazione
 *
 * Stat (sopra) e' l'ABI della syscall: quello che il filesystem sa.
 * struct stat e' quello che si aspetta il codice scritto per un sistema
 * POSIX, ed e' cio' che stat() riempie.
 *
 * Non e' una duplicazione: la prima attraversa il confine col kernel e
 * cambiarla vuol dire cambiare il kernel (e ricollegare ogni programma,
 * come alla 0.339); la seconda e' la forma della libreria.
 *
 * Dalla 0.339 st_mode, st_uid, st_gid, st_nlink e i tre tempi sono quelli
 * del volume: su ext2 e ext4 l'inode, su /proc quelli dei processi. FAT e
 * ISO 9660 non hanno proprietari: li' uid e gid valgono 0, i collegamenti
 * 1, e i permessi sono quelli che EX-OS ha sempre mostrato, dall'attributo
 * di sola lettura: 0555 in sola lettura, 0755 una directory, 0644 il resto.
 * ============================================================================= */
#define S_IFMT      0170000
#define S_IFDIR     0040000
#define S_IFREG     0100000
#define S_ISDIR(m)  (((m) & S_IFMT) == S_IFDIR)
#define S_ISREG(m)  (((m) & S_IFMT) == S_IFREG)

/* =============================================================================
 * ! I TIPI DI FILE CHE EX-OS NON HA
 *
 * FIFO, dispositivi a blocchi, collegamenti simbolici. EX-OS non ne crea;
 * stat() mette S_IFCHR solo su /dev/null, /dev/ptmx e /dev/pts/N e
 * S_IFSOCK solo su un socket. Dalla 0.339 su un ext2 fatto altrove (con
 * Linux) stat() riporta il tipo scritto nell'inode, anche un collegamento:
 * EX-OS non lo segue, e dirlo e' meglio che chiamarlo file normale.
 *
 * Ci sono per lo stesso motivo dei codici errno della rete e delle
 * costanti DT_*: **servono a essere nominati**. La <filesystem> del C++17
 * costruisce `std::filesystem::file_type` con uno switch su tutti — e un
 * nome mancante è un errore di compilazione, non un ramo morto.
 *
 * ! Ritornare sempre 0 è la risposta GIUSTA, non un ripiego: su EX-OS un
 * collegamento simbolico non esiste, quindi «questo file è un
 * collegamento?» ha davvero risposta no. È diverso dal caso in cui non si
 * sapesse rispondere.
 *
 * I valori sono quelli di Linux e non vanno reinventati: il giorno che i
 * collegamenti simbolici arrivassero, S_IFLNK dovrà valere 0120000 come
 * ovunque.
 * ============================================================================= */
#define S_IFIFO     0010000
#define S_IFCHR     0020000
#define S_IFBLK     0060000
#define S_IFLNK     0120000
#define S_IFSOCK    0140000
#define S_ISFIFO(m) (((m) & S_IFMT) == S_IFIFO)
#define S_ISCHR(m)  (((m) & S_IFMT) == S_IFCHR)
#define S_ISBLK(m)  (((m) & S_IFMT) == S_IFBLK)
#define S_ISLNK(m)  (((m) & S_IFMT) == S_IFLNK)
#define S_ISSOCK(m) (((m) & S_IFMT) == S_IFSOCK)

/* I bit dei permessi. Dalla 0.339 su ext2 e ext4 st_mode porta quelli
 * dell'inode, che chmod() cambia; su FAT e ISO 9660 vengono dall'attributo
 * di sola lettura (vedi sopra). */
#define S_IRWXU     0000700
#define S_IRUSR     0000400
#define S_IWUSR     0000200
#define S_IXUSR     0000100
/* the old BSD names, as glibc (clucene opens with S_IREAD | S_IWRITE) */
#define S_IREAD     S_IRUSR
#define S_IWRITE    S_IWUSR
#define S_IEXEC     S_IXUSR
#define S_IRWXG     0000070
#define S_IRGRP     0000040
#define S_IWGRP     0000020
#define S_IXGRP     0000010
#define S_IRWXO     0000007
#define S_IROTH     0000004
#define S_IWOTH     0000002
#define S_IXOTH     0000001
#define S_ISUID     0004000
#define S_ISGID     0002000
#define S_ISVTX     0001000

/* ! I CAMPI HANNO I TIPI DI POSIX, NON `unsigned int`, e la differenza
 * non e' cosmetica.
 *
 * Fino ad agosto 2026 erano tutti `unsigned int`. Sul nostro bersaglio
 * hanno la stessa larghezza dei tipi giusti, quindi i VALORI erano
 * corretti e nessuno se ne era accorto — ma il tipo si vede appena
 * qualcuno prende l'INDIRIZZO di un campo:
 *
 *     libcpp/files.cc:803: error: invalid conversion from 'unsigned int*'
 *                          to 'off_t*' {aka 'long int*'}
 *
 * cioe' `&st.st_size` passato dove serve un `off_t *`. E' il preprocessore
 * di GCC, che lo fa per dire al lettore quanti byte ha letto davvero.
 *
 * ! `st_size` E' SEGNATO (`off_t` e' `long`), quindi il tetto e' 2 GB e
 * non 4. E' lo stesso limite che ha gia' `lseek()`, che e' la syscall
 * sotto: dichiararlo senza segno non renderebbe piu' grandi i file,
 * renderebbe solo silenziosa la troncatura al confine col kernel. */
/* ! LA DEFINIZIONE STA IN exos_stat.h (30 settembre 2026). Per i programmi di
 * EX-OS arriva da qui come sempre; per il codice di terzi (EXOS_SOLO_POSIX)
 * solo da <sys/stat.h>, come con glibc: cairo ha una sua «struct stat» (le
 * statistiche del suo osservatore) e non include <sys/stat.h>. */
#ifndef EXOS_SOLO_POSIX
#include "exos_stat.h"
#else
struct stat;
#endif

void   *sbrk(int incr);      /* cima dell'heap; ritorna la posizione VECCHIA */
off_t   lseek(int fd, off_t offset, int whence) EXOS_LFS(lseek);
off64_t lseek64(int fd, off64_t offset, int whence);

/* =============================================================================
 * Proprietario e permessi — StatPerm
 *
 * ! E' UNA CHIAMATA IN PIU', NON CAMPI IN PIU' A `Stat`, ed e' la stessa regola
 * scritta accanto a spawn_su_console piu' avanti: cambiare una struttura che i
 * programmi si passano gia' vuol dire ricostruire tutto cio' che la usa, e
 * `Stat` la usa chiunque apra un file. Percio' `st_uid` e `st_gid` di
 * `struct stat` restano a zero e continuano a dire il falso — la verita' la
 * chiede chi la vuole, con questa.
 *
 * ! `modo == 0` VUOL DIRE «QUESTO VOLUME NON HA PROPRIETARI», non «nessun
 * permesso»: su FAT e su ISO 9660 non esistono, e il VFS lo dichiara cosi'.
 * Chi stampa i permessi deve distinguere i due casi, o mostrerebbe
 * `----------` su ogni file di un floppy.
 *
 * STRUTTURA DUPLICATA A MANO da kernel/include/syscall.h, come DirEntry e
 * MemInfo: deve restare identica, e statperm() rende -EINVAL se le due copie
 * divergono di dimensione.
 * ============================================================================= */
typedef struct {
    unsigned short modo;    /* permessi POSIX (0644, 0755...), 0 = non ci sono */
    unsigned short uid;
    unsigned short gid;
} StatPerm;

int     statperm(const char *path, StatPerm *p);

/* =============================================================================
 * Dal numero al nome — /boot/utenti
 *
 * ! ADESSO GLI UTENTI SONO DUE, ed e' la condizione che questo sistema chiede
 * prima di condividere qualcosa: la traduzione uid -> nome stava dentro
 * /bin/id, e con `ls -l` sarebbe diventata una seconda copia dello stesso
 * parser. Due copie di un formato di file divergono al primo campo aggiunto.
 *
 * ! LEGGE IL FILE PUBBLICO, non quello delle password: /boot/utenti e' 0644 e
 * contiene `nome:uid:gid`; le impronte stanno in /boot/ombra, che e' 0600. Se
 * i due non fossero separati, tradurre un uid riuscirebbe solo a root.
 *
 * Rende 1 se l'ha trovato. Il file puo' non esserci — avviando da floppy o da
 * CD non c'e' affatto — e non e' un errore: chi chiama mostra il numero.
 * ============================================================================= */
int     nome_utente(unsigned int uid, char *out, unsigned int max);

/* =============================================================================
 * diventa_root() — diventare root provando di sapere una password
 *
 * ! LA VERIFICA LA FA IL KERNEL, e non e' un giro piu' lungo: /boot/ombra e'
 * 0600, quindi un processo di un utente normale NON PUO' LEGGERLO — ed e'
 * esattamente il punto. Se controllasse un programma in spazio utente
 * bisognerebbe consegnargli qualcosa di quel file, e allora il file potrebbe
 * anche essere pubblico.
 *
 * ! ED E' UNA CAPACITA' STRETTA, NON IL BIT setuid SUI FILE: quello renderebbe
 * pericoloso ogni eseguibile che lo porta. Qui c'e' un solo modo di diventare
 * root, e passa da una password.
 *
 * La regola: DIMOSTRA DI ESSERE `nome`, e se `nome` puo' fare root lo diventi.
 * `nome` puo' fare root se ha uid 0, oppure se sta in /boot/amministratori.
 *
 * Rende 0 se il processo e' diventato root, -EPERM altrimenti — e non dice
 * quale delle due cose e' andata storta, perche' la differenza serve solo a
 * chi sta provando i nomi.
 * ============================================================================= */
/* ! IL NOME NON E' `su`, ED E' UN CASO ISTRUTTIVO: `su` in una libreria e' tre
 * lettere buttate in uno spazio di nomi che tutti condividono, e infatti
 * bin/mkfs/ext2.c aveva gia' una sua `su`. Il compilatore l'ha detto subito —
 * ma un nome corto in una libreria condivisa e' una collisione che aspetta. */
int     diventa_root(const char *nome, const char *password);

/* stat() riempie la struttura POSIX; statraw() da' i campi grezzi del
 * filesystem (attributi FAT, primo cluster, data e ora codificate) a chi
 * ne ha bisogno davvero — mkfs, fdisk, un ls che mostri gli attributi. */
/* chmod CAMBIA DAVVERO I PERMESSI (SYS_CHMOD) su ext2, dove proprietario e
 * modo esistono; su FAT rende ENOSYS, perche' FAT non li ha.
 * ! fchmod INVECE NON CAMBIA NIENTE: non c'e' una syscall che lavori su un
 * descrittore, e rende 0 per il codice di terzi che la chiama. Chi deve
 * rendere eseguibile un file che ha scritto chiami chmod(percorso, 0755).
 * (Corretto il 30 settembre 2026: qui era scritto che EX-OS non ha permessi,
 * cosa vera prima di agosto e non piu' dopo.)
 * (kernel 0.367) fchmod e fchown su un TERMINALE (/dev/pts/N) cambiano
 * davvero (SYS_FCHMOD, SYS_FCHOWN): login lo da' all'utente. Sui file resta
 * quanto detto sopra. */
int     chmod(const char *path, mode_t modo);
int     fchmod(int fd, mode_t modo);
/* fchmodat: on a directory descriptor too (see openat); AT_SYMLINK_NOFOLLOW
 * is chmod, EX-OS has no symbolic links */
int     fchmodat(int dirfd, const char *path, mode_t modo, int flag);
int     fchown(int fd, unsigned int uid, unsigned int gid);
mode_t  umask(mode_t maschera);

int     stat(const char *path, struct stat *st) EXOS_STAT2(stat);
/* Identica a stat: EX-OS non ha collegamenti simbolici, quindi non c'e'
 * niente da non seguire. C'e' perche' il codice di terzi la nomina. */
int     lstat(const char *path, struct stat *st) EXOS_STAT2(lstat);
int     statraw(const char *path, Stat *st);

/* fstat() lavora su un file APERTO. Per un file la risposta e' quella di
 * stat() sul suo percorso — identita' (st_ino) e data comprese — e viene
 * dal kernel (SYS_FSTAT, dal 0.228). Per console e pipe, e su un kernel
 * piu' vecchio, c'e' solo la dimensione: st_mode dice "file regolare",
 * st_ino e i tempi valgono zero. */
int     fstat(int fd, struct stat *st) EXOS_STAT2(fstat);
/* the same with a 64-bit st_size (struct stat64, exos_stat.h): what stat,
 * lstat, fstat are with _FILE_OFFSET_BITS=64 on the 32-bit system */
struct stat64;
int     stat64(const char *path, struct stat64 *st) __asm__("__exos_stat64_3");
int     lstat64(const char *path, struct stat64 *st) __asm__("__exos_lstat64_3");
int     fstat64(int fd, struct stat64 *st) __asm__("__exos_fstat64_3");
/* Dimensione di un file APERTO, lasciando la posizione dov'era.
 * Non c'e' una syscall fstat: si compone di due lseek. */
long    fsize(int fd);

/* Voce di directory (vedi SYS_READDIR in kernel/include/syscall.h —
 * struct identica, deve restare sincronizzata a mano: stessa convenzione
 * usata altrove nel progetto, es. i numeri di syscall duplicati in
 * bin/sh/shell.c invece di includere gli header del kernel). */
/* 256 = 255 caratteri + NUL, il massimo di ext2. Su FAT i nomi restano
 * 8.3 e ne usano 13: il campo e' largo per il filesystem piu' generoso. */
#define DIRENT_NAME_MAX 256

/* Voci che il kernel consegna al MASSIMO per chiamata. Chiederne di piu'
 * non e' un errore ma non serve: la chiamata ne restituisce comunque
 * questo numero, e chi usa l'idioma "ne ho ricevute meno di quante ne ho
 * chieste, quindi sono finite" si fermerebbe a meta' directory. Usare
 * questa costante come dimensione del proprio blocco rende quell'idioma
 * sempre vero. */
#define LISTDIR_MAX_BATCH 16
/* ! HIDDEN FROM THIRD-PARTY CODE (EXOS_SOLO_POSIX, 1 December 2026): CPython
 * has a DirEntry of its own (posixmodule.c, os.scandir). */
#ifndef EXOS_SOLO_POSIX
/* ! `ident` E' L'IDENTITA' DEL FILE, la stessa di Stat.st_ident, ed e' cio'
 * che readdir() mette in d_ino. Prima non c'era e d_ino valeva zero su ogni
 * voce: GNU make — che come ogni Unix legge lo zero come «voce cancellata» —
 * vedeva ogni directory vuota. Il perche' per esteso sta accanto alla
 * struttura gemella in kernel/include/syscall.h, che deve restare identica
 * a questa. */
typedef struct {
    char           name[DIRENT_NAME_MAX];
    unsigned int   size;
    unsigned int   ident;
    unsigned char  is_dir;
    unsigned char  tipo;    /* (kernel 0.382) 0x87 a symbolic link; older kernels: no 0x80 */
} DirEntry;

/* listdir — elenca una directory in un colpo solo (non e' la classica
 * tripletta POSIX opendir/readdir/closedir, qui non serve un handle).
 * path: NULL/""/"/" per la root, "/NOME" per una subdirectory.
 * Ritorna il numero di entry scritte in buf (>=0), o <0 in caso di errore. */
int     listdir(const char *path, DirEntry *buf, int max);
#endif /* !EXOS_SOLO_POSIX */

/* =============================================================================
 * I NOMI DEGLI ERRORI
 *
 * I numeri c'erano dal principio — le syscall li ritornano negativi e
 * strerror() li traduce — ma i NOMI no, e senza quelli non compila una
 * riga di codice di terzi: `if (errno == ENOENT)` e' in ogni programma
 * scritto per POSIX, a cominciare da quelli che si vogliono portare qui.
 *
 * I valori sono quelli di Linux, come il resto della numerazione delle
 * syscall, e devono restare allineati alla tabella di strerror() in
 * lib/libc.c e ai codici del kernel.
 * ============================================================================= */
#define EPERM         1
#define ENOENT        2
#define ESRCH         3
#define EINTR         4
#define EIO           5
#define ENXIO         6
#define E2BIG         7
#define ENOEXEC       8
#define EBADF         9
#define ECHILD       10
#define EAGAIN       11
#define ENOMEM       12
#define EACCES       13
#define EFAULT       14
#define EBUSY        16
#define EEXIST       17
#define EXDEV        18
#define ENODEV       19
#define ENOTDIR      20
#define EISDIR       21
#define EINVAL       22
#define ENFILE       23
#define EMFILE       24
#define ENOTTY       25
#define EFBIG        27
#define ENOSPC       28
#define ESPIPE       29
#define EROFS        30
#define EMLINK       31
#define EPIPE        32
/* Nessuna funzione di EX-OS ritorna EDOM: non c'e' una libm che possa
 * ricevere un argomento fuori dominio. C'e' perche' il codice di terzi lo
 * usa come "questo valore non ha senso qui" — libctf ci segnala una
 * chiave di hash impossibile — e senza il nome non compila. */
#define EDOM         33
#define ERANGE       34
#define ENAMETOOLONG 36
#define ENOSYS       38
#define ENOTEMPTY    39
#define ELOOP        40
/* Sequenza multibyte non convertibile: la ritorna wcstombs quando un
 * carattere largo non ci sta in un byte. Vedi <wchar.h>. */
#define EILSEQ        84
#define ETIMEDOUT   110
#define ENOMEDIUM   123

/* =============================================================================
 * ! I NOMI CHE EX-OS NON RITORNERA' MAI
 *
 * Tutto quello che segue riguarda cose che questo sistema NON HA: socket,
 * rete, blocchi sui file, code di messaggi. Nessuna syscall di EX-OS
 * ritornera' mai uno di questi numeri, e non e' previsto che accada.
 *
 * CI SONO PERCHE' SERVONO A ESSERE NOMINATI, non a essere ritornati. La
 * libstdc++ costruisce l'enumerazione `std::errc` da questo elenco
 * (bits/error_constants.h): ogni nome mancante e' un errore di
 * compilazione, e senza `std::errc` non c'e' <system_error>, che sta sotto
 * a mezza libreria standard. Lo stesso vale per il codice di terzi che
 * scrive `case EWOULDBLOCK:` in uno switch: gli serve la costante, non il
 * comportamento.
 *
 * I valori sono quelli di Linux, come tutto il resto della numerazione.
 * ! Se un giorno EX-OS avra' i socket, questi numeri sono gia' quelli
 * giusti e non vanno rinumerati — e' il motivo per cui si copiano invece
 * di inventarli.
 * ============================================================================= */
#define EDEADLK          35
#define EDEADLOCK        EDEADLK   /* the old name, as Linux (2/12/2026, LibreOffice tools) */
#define ENOLCK           37
#define ENOMSG           42
#define ENOTSOCK         88
#define EDESTADDRREQ     89
#define EMSGSIZE         90
#define EPROTOTYPE       91
#define ENOPROTOOPT      92
#define EPROTONOSUPPORT  93
#define EOPNOTSUPP       95
#define EAFNOSUPPORT     97
#define EADDRINUSE       98
#define EADDRNOTAVAIL    99
#define ENETDOWN        100
#define ENETUNREACH     101
#define ENETRESET       102
#define ECONNABORTED    103
#define ECONNRESET      104
#define ENOBUFS         105
#define EISCONN         106
#define ENOTCONN        107
#define ECONNREFUSED    111
#define EHOSTDOWN       112     /* non lo produce nessuno; il nome serve a NSPR */
/* Neanche questi li produce nessuno: i nomi (e i numeri di Linux) li chiede
 * rustix, il crate Rust dell'HTTP/3 di Firefox (tappa 6). */
#define EMULTIHOP        72
#define EPFNOSUPPORT     96
#define ESOCKTNOSUPPORT  94   /* the socket type is not supported (Linux's number) */
#define ETOOMANYREFS    109
#define EUSERS           87   /* too many users (Linux's number; LibreOffice's sal names it) */
/* Linux's numbers; LibreOffice's sal translates them, EX-OS returns none */
#define ESHUTDOWN       108
#define ESTALE          116
#define EDQUOT          122
#define EHOSTUNREACH    113
#define EALREADY        114
#define EINPROGRESS     115
/* ! Su Linux EWOULDBLOCK E' EAGAIN, stesso numero: sono due nomi per la
 * stessa condizione. Definirlo con un valore proprio romperebbe ogni
 * `if (errno == EAGAIN || errno == EWOULDBLOCK)` — che e' il modo in cui
 * il codice portabile si difende dai sistemi dove invece differiscono. */
#define EWOULDBLOCK     EAGAIN

/* Il resto di cio' che <system_error> nomina: code di messaggi System V,
 * flussi STREAMS, mutex robusti. Stessa regola dei precedenti — servono a
 * essere nominati, non a essere ritornati. */
#define EIDRM            43
#define ETXTBSY          26
#define EOVERFLOW        75
#define ENOTSUP     EOPNOTSUPP   /* due nomi per la stessa cosa, come su Linux */
#define ECANCELED       125
#define EOWNERDEAD      130
#define ENOTRECOVERABLE 131
#define ENODATA          61
#define ENOSR            63
#define ENOSTR           60
#define ETIME            62
#define EBADMSG          74
#define ENOLINK          67
#define EPROTO           71
#define EBADFD           77      /* a descriptor in a bad state: ALSA's (D58) */

/* =============================================================================
 * PROCESSI — spawn con ambiente e redirezioni
 *
 * ! SpawnAzione/SpawnExtra sono duplicate da kernel/include/syscall.h (la
 * stessa convenzione di DirEntry, MemInfo e i numeri di syscall): le due
 * copie DEVONO restare identiche, perche' e' la struttura che attraversa
 * la syscall. La magia esiste per non far leggere ESI ai programmi
 * compilati per la vecchia forma a tre argomenti — vedi il commento nel
 * kernel.
 * ============================================================================= */
/* ! UNA DEFINIZIONE SOLA dal 17 agosto 2026: ce n'erano quattro e una e'
 * rimasta indietro, costando alla shell redirezioni e ambiente per tre
 * giorni senza un messaggio. Vedi lib/include/spawn_abi.h. */
#include "spawn_abi.h"

/* La forma comoda per chi chiama: percorso invece di buffer a lunghezza
 * fissa, e nessuna magia da ricordare.
 *
 * ! CON `percorso` NON NULL il figlio APRE quel file; con `percorso`
 * NULL riceve invece il descrittore `fd_padre` di chi lo lancia — ed e'
 * cosi' che si costruisce `cmd1 | cmd2`:
 *
 *     int p[2]; pipe(p);
 *     SpawnRedir a = { 1, 0, NULL, p[1] };   // stdout del figlio = scrittura
 *     spawn_ex("/bin/cmd1", argv, environ, &a, 1);
 *     close(p[1]);                            // ! vedi sotto
 *
 * ! IL PADRE DEVE CHIUDERE L'ESTREMITA' CHE HA PASSATO. Se non lo fa, la
 * pipe conta ancora uno scrittore vivo — lui — e chi legge non vedra' mai
 * la fine dei dati: aspettera' per sempre byte che nessuno scrivera'. E'
 * l'errore classico con le pipe, e qui non c'e' niente che lo segnali. */
typedef struct {
    int         fd;             /* descrittore del figlio da sostituire */
    int         flags;          /* O_WRONLY | O_CREAT | O_TRUNC, ... */
    const char *percorso;       /* NULL = passa un descrittore, vedi sotto */
    int         fd_padre;       /* usato solo se `percorso` e' NULL */
} SpawnRedir;

/* Lancia `path` e ritorna il PID del figlio, o un errno negativo. Non
 * aspetta: per quello c'e' waitpid(). spawn() passa l'ambiente corrente e
 * nessuna redirezione. */
/* =============================================================================
 * pipe — un tubo di byte, e le tre regole che lo fanno funzionare
 *
 * `fd[0]` legge, `fd[1]` scrive. Ritorna 0, o -1 con errno.
 *
 * ! 1. LEGGERE DA UNA PIPE VUOTA CON UNO SCRITTORE VIVO BLOCCA, non
 *       ritorna 0. Zero significa «non arrivera' piu' niente», e si ha
 *       solo quando l'ultima estremita' di scrittura e' stata chiusa.
 *
 * ! 2. SCRIVERE SENZA PIU' LETTORI da -1 con EPIPE. Su Unix arriverebbe
 *       anche SIGPIPE, che EX-OS non ha: chi non guarda il valore di
 *       ritorno di write() non se ne accorge.
 *
 * ! 3. A BLOCKING write() ENDS WHEN ALL IS WRITTEN (kernel 0.388), as on
 *       Linux, and one of up to PIPE_BUF bytes never mixes with another
 *       writer's (POSIX). Until 0.387 it returned what fitted in the 4 KB
 *       buffer. With O_NONBLOCK: up to PIPE_BUF all or EAGAIN, more in part.
 *
 * PER COLLEGARE DUE PROCESSI serve passare un'estremita' al figlio, e lo
 * si fa con SpawnRedir a `percorso` NULL — vedi il suo commento piu'
 * avanti. ! E il padre DEVE chiudere l'estremita' che ha passato, o chi
 * legge non vedra' mai la fine dei dati.
 * ============================================================================= */
int     pipe(int fd[2]);

/* =============================================================================
 * LA VERSIONE DI UNO STRUMENTO — dichiarata una volta, stampata da sola
 *
 * Ogni programma di EX-OS porta una versione propria, e la regola e' quella del
 * kernel: **+0.001 a ogni modifica**, tre decimali sempre presenti.
 *
 *     EX_VERSIONE("browser", "0.001");     in cima al file, fuori da main
 *
 * Da quel momento `browser -version` stampa «browser 0.001» ed esce, e le
 * applicazioni grafiche passano gli stessi due pezzi a exinfo_testo(), che li
 * mostra in «Informazioni su».
 *
 * ! IL PROGRAMMA NON GUARDA argv, E NON DEVE. Se ognuno si scrivesse il proprio
 * `if (strcmp(argv[i], "-version"))` sarebbero cinquantanove copie della stessa
 * riga: la prima volta uguali, poi una stampa il nome e un'altra no, una esce
 * con 0 e un'altra con 1, e tre si dimenticano l'opzione nella pagina d'uso.
 * Se ne occupa l'avvio della libc (lib/libc_avvio.c), che vede argv prima di
 * main.
 *
 * ! E SI ACCENDE SOLO SE IL PROGRAMMA LA DICHIARA. I due simboli sono DEBOLI:
 * chi non usa la macro non ha `-version`, e il codice di terzi — `make`, `gcc`,
 * `fbc`, che si collegano alla nostra libc e hanno un `--version` loro — non se
 * ne accorge nemmeno.
 *
 * ! LA PAROLA INTERA, NON `-v`. Una lettera sola era gia' presa da tre
 * programmi con tre significati diversi: «parla di piu'» in sshd e telnetd,
 * «visualizza il file» in textline. Una regola che vale per tutti tranne tre
 * non e' una regola — e chi legge `-version` in uno script capisce cosa chiede
 * senza andare a vedere il programma.
 *
 * ! E DEV'ESSERE L'UNICO ARGOMENTO: `prog -version` e' una domanda,
 * `prog -version qualcosa` e' un comando malformato.
 * ============================================================================= */
#define EX_VERSIONE(nome, versione)                 \
    const char *const __ex_nome     = (nome);       \
    const char *const __ex_versione = (versione)

int     spawn(const char *path, char *const argv[]);
int     spawn_ex(const char *path, char *const argv[], char *const envp[],
                 const SpawnRedir *redir, int n_redir);

/* Come spawn_ex(), ma il figlio nasce sulla CONSOLE indicata invece che su
 * quella del padre. `console` negativa = quella del padre, cioe' spawn_ex().
 *
 * ! SERVE AL SERVER GRAFICO, ed e' il motivo per cui esiste: deve poter stare
 * su una console tutta sua mentre su un'altra continua a girare una shell, e
 * con Alt+Fn si passa dall'una all'altra. Senza, il server nasce dove gira chi
 * l'ha lanciato — addosso alla shell — e i due si contendono lo schermo.
 *
 * ! E' UNA FUNZIONE IN PIU', NON UN PARAMETRO IN PIU' A spawn_ex(). Cambiare
 * la firma di una funzione che i programmi gia' chiamano vuol dire ricostruire
 * tutto cio' che la usa, ed e' esattamente cio' che il blocco EXTRA di
 * SYS_SPAWN e' stato inventato per evitare. */
int     spawn_su_console(const char *path, char *const argv[],
                         char *const envp[], const SpawnRedir *redir,
                         int n_redir, int console);

/* Come spawn_ex(), ma il figlio nasce con l'IDENTITA' indicata invece che con
 * quella di chi lo lancia.
 *
 * ! SOLO root PUO' CHIAMARLA: a chiunque altro risponde -1 con EPERM, e non
 * lancia niente. E' la stessa regola di setuid() — l'unica direzione possibile
 * e' giu' — spostata dal processo che chiama al processo che nasce.
 *
 * ! SERVE A CHI DEVE RESTARE root MENTRE APRE UNA SESSIONE ALTRUI. `sudo` non
 * ne ha bisogno: sale, esegue e muore. `login` si': e' un ciclo, e scendendo
 * con setuid() non poteva piu' leggere /boot/ombra per l'accesso successivo —
 * al primo `exit` la console restava chiusa per tutti. */
int     spawn_utente(const char *path, char *const argv[], char *const envp[],
                     unsigned int uid, unsigned int gid);
/* ! TWO SYMBOLS EACH (D44, 9 December 2026), as stat: code compiled before
 * has the old W* macros inside (WEXITSTATUS = s & 0xFF) and calls waitpid,
 * wait, wait4, system, pclose, which keep the old status (the bare code);
 * new code is sent to __exos_*_u, the status as Unix encodes it. */
int     waitpid(int pid, int *stato, int opzioni) __asm__("__exos_waitpid_u");
int     wait(int *stato) __asm__("__exos_wait_u");

/* =============================================================================
 * Lo stato di un figlio — <sys/wait.h>
 *
 * LA CODIFICA DI UNIX (D44, 9 dicembre 2026): codice di uscita negli otto
 * bit ALTI, numero del segnale nei sette bassi (0x80 = core, 0x7F = fermo).
 * Fino al kernel 0.387 il kernel scriveva il codice nudo e queste macro
 * dicevano "nessuno muore mai di segnale" - vero prima che i segnali ci
 * fossero (0.227). Ora waitpid usa SYS_ATTENDI_UNIX; con un kernel vecchio
 * la libc trasforma il codice in un'uscita (codice << 8). Chi legge
 * `*stato` a mano deve passare per le macro, come su Linux.
 * ============================================================================= */
#define WNOHANG         0x0001
#define WUNTRACED       0x0002

#define WEXITSTATUS(s)  (((s) & 0xFF00) >> 8)
#define WTERMSIG(s)     ((s) & 0x7F)
#define WSTOPSIG(s)     WEXITSTATUS(s)
#define WIFEXITED(s)    (WTERMSIG(s) == 0)
#define WIFSIGNALED(s)  (((signed char)(((s) & 0x7F) + 1) >> 1) > 0)
#define WIFSTOPPED(s)   (((s) & 0xFF) == 0x7F)
#define WIFCONTINUED(s) ((s) == 0xFFFF)
#define WCOREDUMP(s)    ((s) & 0x80)
#define W_EXITCODE(r, s) ((r) << 8 | (s))
#define W_STOPCODE(s)   ((s) << 8 | 0x7F)

/* =============================================================================
 * AMBIENTE
 *
 * environ e' quello che il padre ha passato. getenv() ripiega sulla
 * sezione [env] di /boot/kernel.cfg per le chiavi che non trova: senza
 * quel ripiego il primo processo — che il padre non ce l'ha — resterebbe
 * senza PATH. Vedi il commento in lib/libc.c.
 * ============================================================================= */
/* ! PER IL CODICE DI TERZI (EXOS_SOLO_POSIX) environ E' LA VARIABILE VERA,
 * non la macro: quello si collega sempre statico a libc.a, dove environ e'
 * proprio la memoria che __environ_dove() rende (lib/libc.c). La macro
 * rompeva chi usa il nome per una variabile locale — Gecko scrive
 * `char** environ = PR_DuplicateEnvironment();`. */
#ifdef EXOS_SOLO_POSIX
extern char **environ;
#else
#define environ (*__environ_dove())
#endif

int     putenv(char *voce);          /* la voce ENTRA nell'ambiente, senza copia */
int     setenv(const char *nome, const char *valore, int sovrascrivi);
int     unsetenv(const char *nome);

/* =============================================================================
 * DIRECTORY nella forma POSIX (sopra listdir)
 * ============================================================================= */
/* I tipi di voce di directory, con i valori di Linux.
 *
 * ! EX-OS NE RITORNA SOLO TRE: DT_DIR, DT_REG e DT_UNKNOWN. Gli altri
 * quattro riguardano cose che questo sistema non ha — FIFO, dispositivi a
 * caratteri e a blocchi, collegamenti simbolici, socket — e nessuna
 * readdir() ne restituira' mai uno.
 *
 * Ci sono per lo stesso motivo dei codici errno della rete: **servono a
 * essere nominati**. La <filesystem> del C++17 fa `case DT_LNK:` in uno
 * switch (libstdc++-v3/src/filesystem/dir-common.h), e un nome mancante e'
 * un errore di compilazione — non un ramo che non verra' mai preso.
 *
 * ! I valori sono quelli di Linux e non vanno reinventati: il giorno che
 * EX-OS avesse i collegamenti simbolici, DT_LNK dovra' valere 10 come
 * ovunque, o ogni programma portato di la' leggerebbe il tipo sbagliato. */
#define DT_UNKNOWN   0
#define DT_FIFO      1
#define DT_CHR       2
#define DT_DIR       4
#define DT_BLK       6
#define DT_REG       8
#define DT_LNK      10
#define DT_SOCK     12
#define DT_WHT      14

struct dirent {
    unsigned int  d_ino;
    unsigned char d_type;
    char          d_name[DIRENT_NAME_MAX];
};

typedef struct __dir DIR;

DIR           *opendir(const char *path);
struct dirent *readdir(DIR *d);
void           rewinddir(DIR *d);
int            closedir(DIR *d);

/* A whole directory in one call (POSIX 2008): the entries filter() keeps,
 * sorted with compar, in an array of malloc'd copies the caller frees one
 * by one and then as a whole. alphasort compares the names with strcoll
 * (the C locale: strcmp). PHP's scandir() uses them (28 October 2026). */
int            scandir(const char *path, struct dirent ***lista,
                       int (*filtro)(const struct dirent *),
                       int (*confronta)(const struct dirent **, const struct dirent **));
int            alphasort(const struct dirent **a, const struct dirent **b);
/* GNU: digit runs by value, "a2" before "a10" (D58) */
int            versionsort(const struct dirent **a, const struct dirent **b);
int            strverscmp(const char *s1, const char *s2);

/* =============================================================================
 * File temporanei, interrogazioni, rinomina
 * ============================================================================= */
#define F_OK    0
/* The *at functions (1 December 2026): dirfd is AT_FDCWD or a directory
 * opened with open/openat (O_DIRECTORY or read-only), whose path the libc
 * remembers; a directory descriptor inherited across exec gives ENOSYS.
 * AT_SYMLINK_NOFOLLOW changes nothing (no symbolic links), nor AT_EACCESS
 * (real and effective user are one). AT_EMPTY_PATH with "" = dirfd itself.
 * ! A directory renamed while open keeps its old name here. Only in the
 * libc of ports (the cross toolchain's libc.a, ld-exos.so), not in the
 * Makefile's: the floppy and rdboot have no room for it. */
#define AT_FDCWD            (-100)
#define AT_SYMLINK_NOFOLLOW 0x100
#define AT_EACCESS          0x200
#define AT_REMOVEDIR        0x200
#define AT_SYMLINK_FOLLOW   0x400
#define AT_NO_AUTOMOUNT     0x800
#define AT_EMPTY_PATH       0x1000
#define RENAME_NOREPLACE    1
#define RENAME_EXCHANGE     2   /* EINVAL: no file system of EX-OS can swap */
int     faccessat(int dirfd, const char *path, int modo, int flag);
int     openat(int dirfd, const char *path, int flags, ...);
int     fstatat(int dirfd, const char *path, struct stat *st, int flag) EXOS_STAT2(fstatat);
int     fstatat64(int dirfd, const char *path, struct stat64 *st, int flag) __asm__("__exos_fstatat64_3");
int     unlinkat(int dirfd, const char *path, int flag);
int     mkdirat(int dirfd, const char *path, mode_t modo);
/* named pipes and special files (kernel 0.388, SYS_MKNOD 302): S_IFIFO opens
 * as one pipe for all its openers, S_IFSOCK a socket's name, S_IFREG an
 * empty file; S_IFCHR and S_IFBLK EPERM (EX-OS's devices are names, not
 * inodes). FIFO and socket on ext2/ext4 only, EPERM elsewhere. */
int     mkfifo(const char *path, mode_t modo);
int     mkfifoat(int dirfd, const char *path, mode_t modo);
int     mknod(const char *path, mode_t modo, dev_t dispositivo);
int     mknodat(int dirfd, const char *path, mode_t modo, dev_t dispositivo);
int     renameat(int da_fd, const char *da, int a_fd, const char *a);
int     renameat2(int da_fd, const char *da, int a_fd, const char *a, unsigned int flag);
ssize_t readlinkat(int dirfd, const char *path, char *buf, size_t n);
int     fchownat(int dirfd, const char *path, unsigned int uid, unsigned int gid, int flag);
int     symlinkat(const char *bersaglio, int dirfd, const char *path);
int     fchdir(int fd);
DIR    *fdopendir(int fd);      /* closedir closes fd */
int     dirfd(DIR *d);
/* (kernel 0.395, D57) Linux's linux_dirent64 records of an open directory,
 * as glibc 2.30's getdents64: the bytes written, 0 at the end, -1 and
 * errno (EINVAL buffer too small, ENOTDIR, ENOSYS on an older kernel) */
ssize_t getdents64(int fd, void *buf, size_t n);
/* pipe2: pipe() e poi i flag (O_NONBLOCK, e O_CLOEXEC dal kernel 0.349).
 * Solo in libc.a. */
int     pipe2(int fd[2], int flag);
#define X_OK    1
#define W_OK    2
#define R_OK    4

char   *tmpnam(char *buf);
int     mkstemp(char *modello);      /* il modello finisce per XXXXXX */
int     mkstemps(char *modello, int suffisso);   /* XXXXXX poi un suffisso; solo in libc.a */
char   *mkdtemp(char *modello);      /* XXXXXX: crea la directory (0700) e ne rende il nome; solo in libc.a */
/* voce 160 (lib/libc_glib.c, libc.a only): what GLib asks */
int     mkostemp(char *modello, int flag);               /* mkstemp with O_CLOEXEC, O_APPEND... */
int     mkostemps(char *modello, int suffisso, int flag);
int     getresuid(uid_t *r, uid_t *e, uid_t *s);         /* the three ids (kernel 0.397) */
int     getresgid(gid_t *r, gid_t *e, gid_t *s);
pid_t   gettid(void);                                    /* the thread's id */
void   *memmem(const void *pagliaio, size_t lp, const void *ago, size_t la);
void   *valloc(size_t n);                                /* page-aligned */
int     close_range(unsigned int primo, unsigned int ultimo, int flag);
#define CLOSE_RANGE_CLOEXEC 4
int     posix_fallocate(int fd, off_t da, off_t quanti); /* the error is returned, not in errno */
int     fallocate(int fd, int modo, off_t da, off_t quanti);   /* modo 0 only, else EOPNOTSUPP */
/* statx, copy_file_range, posix_fadvise (D29, libc.a): java.base. statx
 * fills STATX_BASIC_STATS (no birth time); copy_file_range copies through
 * a buffer; posix_fadvise checks and takes no advice (the cache decides). */
#ifndef STATX_TYPE
#define STATX_TYPE          0x0001u
#define STATX_MODE          0x0002u
#define STATX_NLINK         0x0004u
#define STATX_UID           0x0008u
#define STATX_GID           0x0010u
#define STATX_ATIME         0x0020u
#define STATX_MTIME         0x0040u
#define STATX_CTIME         0x0080u
#define STATX_INO           0x0100u
#define STATX_SIZE          0x0200u
#define STATX_BLOCKS        0x0400u
#define STATX_BASIC_STATS   0x07FFu
#define STATX_BTIME         0x0800u
#define STATX_ALL           0x0FFFu
#define STATX_MNT_ID        0x1000u
#define AT_STATX_SYNC_AS_STAT 0x0000
#define AT_STATX_FORCE_SYNC   0x2000
#define AT_STATX_DONT_SYNC    0x4000
struct statx_timestamp { long long tv_sec; unsigned int tv_nsec; int __riservato; };
struct statx {
    unsigned int stx_mask, stx_blksize;
    unsigned long long stx_attributes;
    unsigned int stx_nlink, stx_uid, stx_gid;
    unsigned short stx_mode, __spare0[1];
    unsigned long long stx_ino, stx_size, stx_blocks, stx_attributes_mask;
    struct statx_timestamp stx_atime, stx_btime, stx_ctime, stx_mtime;
    unsigned int stx_rdev_major, stx_rdev_minor, stx_dev_major, stx_dev_minor;
    unsigned long long stx_mnt_id;
    unsigned int stx_dio_mem_align, stx_dio_offset_align;
    unsigned long long __spare3[12];
};
#endif
int     statx(int dirfd, const char *path, int flag, unsigned int mask, struct statx *sx);
ssize_t copy_file_range(int in, off64_t *pin, int out, off64_t *pout, size_t n, unsigned int flags);
#define POSIX_FADV_NORMAL     0
#define POSIX_FADV_RANDOM     1
#define POSIX_FADV_SEQUENTIAL 2
#define POSIX_FADV_WILLNEED   3
#define POSIX_FADV_DONTNEED   4
#define POSIX_FADV_NOREUSE    5
int     posix_fadvise(int fd, off_t da, off_t quanti, int consiglio);   /* the error is returned */
int     posix_fadvise64(int fd, off64_t da, off64_t quanti, int consiglio);
/* ! mktemp NON crea il file: da' solo il nome, e fra il nome e l'uso ci
 * puo' entrare qualcun altro. E' cosi' su ogni Unix — si usi mkstemp. */
char   *mktemp(char *modello);
FILE   *tmpfile(void);
int     access(const char *path, int modo);
int     isatty(int fd);
/* Cambia il NOME di un file senza spostarne i dati (dalla 0.161: prima
 * copiava e cancellava). ! DUE DIFFERENZE DA POSIX: solo nella STESSA
 * directory e nello stesso montaggio (ENOSYS per il resto), e NON
 * sostituisce la destinazione (EEXIST). La garanzia in cambio e' che i
 * blocchi non si spostano — vedi lib/libc.c. */
int     rename(const char *da, const char *a);
int     atexit(void (*fn)(void));

/* =============================================================================
 * SIGNALS — Linux numbers. Since kernel 0.227 they are delivered for real
 * (sigaction, faults, kill), in the static libc.a; the libc.so on the floppy
 * keeps the old signal()/raise() that only call the handler from raise().
 * See lib/libc.c and kernel/sched/segnali.c.
 * ============================================================================= */
#define SIGHUP   1
#define SIGINT   2
#define SIGQUIT  3
#define SIGILL   4
#define SIGTRAP  5
#define SIGABRT  6
#define SIGIOT   SIGABRT
#define SIGBUS   7
#define SIGFPE   8
#define SIGKILL  9
#define SIGUSR1 10
#define SIGSEGV 11
#define SIGUSR2 12
#define SIGPIPE 13
#define SIGALRM 14
#define SIGTERM 15
#define SIGSTKFLT 16
#define SIGCHLD 17
#define SIGCONT 18
#define SIGSTOP 19
#define SIGTSTP 20
#define SIGTTIN 21
#define SIGTTOU 22
#define SIGURG  23
#define SIGXCPU 24
#define SIGXFSZ 25
#define SIGVTALRM 26
#define SIGPROF 27
#define SIGWINCH 28
#define SIGIO   29
#define SIGPOLL SIGIO
#define SIGPWR  30
#define SIGSYS  31
#define SIG_MAX 32
/* ! NSIG e' lo STESSO numero di SIG_MAX con il nome che usa il codice di
 * terzi: e' quello con cui si dimensiona una tabella di gestori, e
 * src/rtlib/signals.c di FreeBASIC fa esattamente `sigTb[NSIG]`. Due nomi
 * per una cosa sola non e' bello, ma inventarne un terzo lo sarebbe meno. */
#define NSIG    SIG_MAX

/* ! Il tipo su cui si puo' scrivere e leggere ATOMICAMENTE rispetto a un
 * gestore di segnale — l'unica cosa che lo standard C permette di toccare
 * da dentro un handler, insieme alle funzioni async-signal-safe.
 *
 * Su i386 un `int` allineato si legge e si scrive con una sola istruzione,
 * quindi `int` e' la risposta giusta e non un ripiego. `volatile` NON fa
 * parte del typedef, come su ogni altro sistema: lo mette chi dichiara la
 * variabile (`static volatile sig_atomic_t flag;`), perche' e' la variabile
 * a dover essere volatile, non il tipo.
 *
 * C'e' perche' <csignal> della libstdc++ fa `using ::sig_atomic_t;`. */
typedef int sig_atomic_t;

#define SIG_DFL ((void (*)(int))0)
#define SIG_IGN ((void (*)(int))1)
#define SIG_ERR ((void (*)(int))-1)

void  (*signal(int sig, void (*gestore)(int)))(int);
int     raise(int sig);
char *strsignal(int sig);

/* ! sigset_t IS 32 BITS, one per signal: EX-OS has no realtime signals.
 * The Rust libc crate for EX-OS (tools/rust-exos/std/libc-exos.rs) says the
 * same, and struct sigaction below has its field order. */
typedef unsigned int sigset_t;

typedef union sigval {
    int   sival_int;
    void *sival_ptr;
} sigval_t;

/* 128 bytes like Linux i386, with si_addr and si_pid where Linux has them.
 * ! DUPLICATED BY HAND from SegInfo in kernel/include/syscall.h. */
typedef struct {
    int si_signo;
    int si_errno;
    int si_code;
    union {
        void *si_addr;              /* SIGSEGV, SIGBUS, SIGILL, SIGFPE */
        struct {
            int          si_pid;
            unsigned int si_uid;
            int          si_status;     /* SIGCHLD and waitid: the exit code */
        } _mandato;
        struct {                        /* sigqueue (0.388): Linux's _rt */
            int          si_pid;
            unsigned int si_uid;
            union sigval si_value;
        } _coda;
        struct {                        /* a POSIX timer (0.388): Linux's _timer */
            int          si_tid;
            int          si_overrun;
            union sigval si_sigval;
        } _timer;
        struct {                        /* SIGPOLL/SIGIO: Linux's _sigpoll (D58;
                                         * sent since kernel 0.394, D67) */
            long         si_band;
            int          si_fd;
        } _sigpoll;
        struct {                        /* seccomp's SIGSYS (D42): Linux's _sigsys */
            void        *_call_addr;
            int          _syscall;
            unsigned int _arch;
        } _sigsys;
        int _resto[29];
    } _campi;
} siginfo_t;
#define si_addr  _campi.si_addr
#define si_pid   _campi._mandato.si_pid
#define si_uid   _campi._mandato.si_uid
#define si_status _campi._mandato.si_status
#define si_value _campi._coda.si_value
#define si_int   _campi._coda.si_value.sival_int
#define si_ptr   _campi._coda.si_value.sival_ptr
#define si_timerid _campi._timer.si_tid
#define si_overrun _campi._timer.si_overrun
#define si_call_addr _campi._sigsys._call_addr
#define si_syscall   _campi._sigsys._syscall
#define si_arch      _campi._sigsys._arch
#define si_band      _campi._sigpoll.si_band
#define si_fd        _campi._sigpoll.si_fd
#define SYS_SECCOMP  1                  /* si_code of seccomp's SIGSYS */
#define SYS_USER_DISPATCH 2

/* waitid (18/11/2026, kernel 0.348, Qt's forkfd). Only WEXITED reports
 * anything: no process stops or continues on EX-OS. A child killed by a
 * signal ended with 128 + the signal, as waitpid says: CLD_EXITED with that
 * code. P_PGID with 0 is the caller's group. */
typedef enum { P_ALL = 0, P_PID = 1, P_PGID = 2 } idtype_t;
#define WSTOPPED        0x0002
#define WEXITED         0x0004
#define WCONTINUED      0x0008
#define WNOWAIT         0x01000000      /* = kernel/include/syscall.h */
int     waitid(idtype_t tipo, id_t id, siginfo_t *info, int opzioni);

/* si_code */
#define SI_USER      0
#define SI_KERNEL    0x80
#define SI_TKILL     (-6)
/* SIGCHLD's codes, Linux numbers (18/11/2026, Qt's forkfd and QProcess) */
#define CLD_EXITED    1
#define CLD_KILLED    2
#define CLD_DUMPED    3
#define CLD_TRAPPED   4
#define CLD_STOPPED   5
#define CLD_CONTINUED 6
/* SIGIO's codes, Linux numbers (kernel 0.394, D67) */
#define POLL_IN       1
#define POLL_OUT      2
#define POLL_MSG      3
#define POLL_ERR      4
#define POLL_PRI      5
#define POLL_HUP      6
#define SEGV_MAPERR  1
#define SEGV_ACCERR  2
#define BUS_ADRALN   1
#define ILL_ILLOPN   2
#define FPE_INTDIV   1
#define TRAP_BRKPT   1
/* Il resto dei codici, coi numeri di Linux: il kernel produce solo quelli
 * sopra, ma il codice di terzi li nomina tutti in uno switch. */
#define ILL_ILLOPC   1
#define ILL_ILLADR   3
#define ILL_ILLTRP   4
#define ILL_PRVOPC   5
#define ILL_PRVREG   6
#define ILL_COPROC   7
#define ILL_BADSTK   8
#define FPE_INTOVF   2
#define FPE_FLTDIV   3
#define FPE_FLTOVF   4
#define FPE_FLTUND   5
#define FPE_FLTRES   6
#define FPE_FLTINV   7
#define FPE_FLTSUB   8
#define BUS_ADRERR   2
#define BUS_OBJERR   3
#define TRAP_TRACE   2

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

#define SA_NOCLDSTOP 0x00000001     /* accepted, meaningless: no job control */
#define SA_NOCLDWAIT 0x00000002
#define SA_SIGINFO   0x00000004
#define SA_ONSTACK   0x08000000
#define SA_RESTART   0x10000000     /* what happens anyway: nothing is interrupted */
#define SA_NODEFER   0x40000000
#define SA_RESETHAND 0x80000000
#define SA_NOMASK    SA_NODEFER
#define SA_ONESHOT   SA_RESETHAND

#define SIG_BLOCK    0
#define SIG_UNBLOCK  1
#define SIG_SETMASK  2

typedef struct {
    void  *ss_sp;
    int    ss_flags;
    size_t ss_size;
} stack_t;
#define SS_ONSTACK   1
#define SS_DISABLE   2
#define MINSIGSTKSZ  2048
#define SIGSTKSZ     8192

/* mcontext_t / ucontext_t: Linux i386 up to uc_mcontext, so that
 * uc_mcontext.gregs[REG_EIP] means what it means there. The handler may
 * change the registers: the interrupted code resumes from them.
 * ! DUPLICATED BY HAND from SegContesto in kernel/include/syscall.h. */
#if defined(__x86_64__)
/* @EXOS-64: l'ordine di Linux x86-64. ! COPIATO A MANO da SegContesto in
 * kernel/include/syscall.h, come quello a 32 bit qui sotto. */
enum {
    REG_R8 = 0, REG_R9, REG_R10, REG_R11, REG_R12, REG_R13, REG_R14, REG_R15,
    REG_RDI, REG_RSI, REG_RBP, REG_RBX, REG_RDX, REG_RAX, REG_RCX, REG_RSP,
    REG_RIP, REG_EFL, REG_CSGSFS, REG_ERR, REG_TRAPNO, REG_OLDMASK, REG_CR2
};
#define NGREG 23
typedef long long greg_t;
typedef greg_t gregset_t[NGREG];
typedef struct {
    gregset_t     gregs;
    void         *fpregs;           /* the FPU and SSE state (FXSAVE, 512 bytes) */
    unsigned long __riservato[8];
} mcontext_t;
#else
enum {
    REG_GS = 0, REG_FS, REG_ES, REG_DS, REG_EDI, REG_ESI, REG_EBP, REG_ESP,
    REG_EBX, REG_EDX, REG_ECX, REG_EAX, REG_TRAPNO, REG_ERR, REG_EIP, REG_CS,
    REG_EFL, REG_UESP, REG_SS
};
#define NGREG 19
typedef int greg_t;
typedef greg_t gregset_t[NGREG];
typedef struct {
    gregset_t     gregs;
    void         *fpregs;           /* the x87 state (FNSAVE, 108 bytes) */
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

int     sigaction(int sig, const struct sigaction *nuova, struct sigaction *prima);
int     sigprocmask(int come, const sigset_t *nuova, sigset_t *prima);
/* POSIX puts these two in <signal.h> too, not only <pthread.h>: gnulib's
 * pselect and select replacements call pthread_sigmask with only <signal.h>
 * (libunistring, voce 178). pthread_t is unsigned long (lib/include/pthread.h). */
int     pthread_sigmask(int come, const sigset_t *nuovo, sigset_t *vecchio);
int     pthread_kill(unsigned long filo, int sig);
int     sigaltstack(const stack_t *nuova, stack_t *prima);
int     kill(int pid, int sig);
int     execve(const char *percorso, char *const argv[], char *const envp[]);
int     sigemptyset(sigset_t *s);
int     sigfillset(sigset_t *s);
int     sigaddset(sigset_t *s, int sig);
int     sigdelset(sigset_t *s, int sig);
int     sigismember(const sigset_t *s, int sig);

/* =============================================================================
 * Localizzazione (solo "C") e interrogazioni sul sistema
 * ============================================================================= */
#define LC_ALL       0
#define LC_COLLATE   1
#define LC_CTYPE     2
#define LC_MONETARY  3
#define LC_NUMERIC   4
#define LC_TIME      5
#define LC_MESSAGES  6

char   *setlocale(int categoria, const char *nome);

/* Locale objects (7 November 2026, Mesa): there is one locale, "C", so one
 * object; newlocale refuses any other name with ENOENT. Static libc only. */
#define LC_CTYPE_MASK     (1 << LC_CTYPE)
#define LC_NUMERIC_MASK   (1 << LC_NUMERIC)
#define LC_TIME_MASK      (1 << LC_TIME)
#define LC_COLLATE_MASK   (1 << LC_COLLATE)
#define LC_MONETARY_MASK  (1 << LC_MONETARY)
#define LC_MESSAGES_MASK  (1 << LC_MESSAGES)
#define LC_ALL_MASK       (LC_CTYPE_MASK | LC_NUMERIC_MASK | LC_TIME_MASK | \
                           LC_COLLATE_MASK | LC_MONETARY_MASK | LC_MESSAGES_MASK)
typedef struct __exos_locale *locale_t;
#define LC_GLOBAL_LOCALE  ((locale_t)-1L)
locale_t    newlocale(int maschera, const char *nome, locale_t base);
locale_t    duplocale(locale_t l);
void        freelocale(locale_t l);
locale_t    uselocale(locale_t l);
/* (2/12/2026) POSIX 2024: the name of a category of l (gettext's gnulib) */
const char *getlocalename_l(int categoria, locale_t l);
double      strtod_l(const char *s, char **fine, locale_t l);
float       strtof_l(const char *s, char **fine, locale_t l);
long long   strtoll_l(const char *s, char **fine, int base, locale_t l);             /* voce 160 */
unsigned long long strtoull_l(const char *s, char **fine, int base, locale_t l);
long double strtold_l(const char *s, char **fine, locale_t l);
/* (19/11/2026) one language of messages: strerror's, whatever the locale */
char       *strerror_l(int err, locale_t l);

/* =============================================================================
 * struct lconv, localeconv — le convenzioni numeriche della locale
 *
 * Esiste solo la locale "C", quindi i valori sono quelli che lo standard
 * prescrive per lei: il punto come separatore decimale e **tutto il resto
 * vuoto**. ! I campi non impostati valgono `CHAR_MAX`, che significa
 * «questa locale non lo specifica» — NON zero, che vorrebbe dire «zero
 * cifre». E' la distinzione su cui sbaglia chi la implementa a memoria, e
 * un programma che raggruppa le migliaia leggendo `grouping` la vede
 * subito: con zero stamperebbe gruppi vuoti all'infinito.
 * ============================================================================= */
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

/* ! Ritorna un puntatore a una struttura STATICA che non va modificata:
 * e' l'interfaccia dello standard, non una scorciatoia. */
struct lconv *localeconv(void);

#define _SC_ARG_MAX             0
#define _SC_OPEN_MAX            4
#define _SC_PAGESIZE            30
#define _SC_CLK_TCK             2
#define _SC_IOV_MAX             60
#define _SC_NPROCESSORS_ONLN    84
/* La RAM, in pagine (i numeri di Linux): la chiede llama.cpp di Firefox per
 * decidere quanto modello caricare. Vengono da meminfo(). */
#define _SC_PHYS_PAGES          85
#define _SC_AVPHYS_PAGES        86
#define _SC_PAGE_SIZE           _SC_PAGESIZE
/* Quanto buffer chiede getpwuid_r (vedi <pwd.h>): 64 + 256. */
#define _SC_GETPW_R_SIZE_MAX    70
#define _SC_GETGR_R_SIZE_MAX    69   /* getgrgid_r: Linux's number (1/12/2026) */
/* how many symbolic links a path may cross: 40 since kernel 0.382, as Linux
 * (ELOOP after); before, no links and the POSIX minimum 8 (Qt's time zones) */
#define _SC_SYMLOOP_MAX         173
/* the longest name ttyname gives, /dev/pts/N (1/12/2026, CPython's os.ttyname) */
#define _SC_TTY_NAME_MAX        72
/* the longest name gethostname gives, HOST_NAME_MAX (2/12/2026, util-linux) */
#define _SC_HOST_NAME_MAX       180

long    sysconf(int nome);

/* srandom/random: un generatore a se', distinto da rand(). initstate e
 * setstate (1/12/2026): the state in the caller's buffer, at least 8 bytes. */
void    srandom(unsigned int seme);
long    random(void);
char   *initstate(unsigned int seme, char *buf, size_t n);
char   *setstate(char *buf);

/* alarm, setitimer, getitimer (kernel 0.317): SIGALRM from the kernel, at
 * 10 ms resolution. One alarm per process: alarm and ITIMER_REAL are the same
 * timer. ITIMER_VIRTUAL and ITIMER_PROF give EINVAL. A caught signal cuts
 * short read, write, waitpid, poll, sleep: EINTR, or the call starts again
 * after the handler if it has SA_RESTART (signal() sets it). */
unsigned int alarm(unsigned int secondi);
unsigned int ualarm(unsigned int us, unsigned int ogni);
#ifndef ITIMER_REAL
#define ITIMER_REAL     0
#define ITIMER_VIRTUAL  1
#define ITIMER_PROF     2
struct itimerval {
    struct timeval it_interval;   /* 0 = once */
    struct timeval it_value;      /* 0 = off */
};
#endif
int setitimer(int quale, const struct itimerval *nuovo, struct itimerval *vecchio);
int getitimer(int quale, struct itimerval *ora);
/* pause: waits for a signal; -1 with EINTR (0.317). */
int pause(void);

/* strptime: le conversioni della localita' C (%Y %m %d %H %M %S %y %j %e
 * %b %B %h %a %A %p %n %t %T %D %R %%). Solo in libc.a. */
struct tm;
char   *strptime(const char *s, const char *fmt, struct tm *tm);

/* La dimensione della pagina, con il nome che le da' BSD. E' `sysconf
 * (_SC_PAGESIZE)` scritto piu' corto, e c'e' perche' il codice di terzi
 * usa l'uno o l'altro senza criterio — ggc-page.cc di GCC usa questo. */
int     getpagesize(void);

/* The size of the descriptor table, BSD's name for sysconf(_SC_OPEN_MAX):
 * RLIMIT_NOFILE of the program. PHP uses it for php://fd (28 October 2026). */
int     getdtablesize(void);

/* =============================================================================
 * mmap, munmap — memoria a pagine dal kernel
 *
 * ! SOLO MEMORIA ANONIMA. EX-OS non sa mappare un file: `fd` deve essere
 * -1 e `flags` deve contenere MAP_ANONYMOUS, altrimenti si prende ENODEV.
 * Mappare un file vorrebbe dire pagine sporche da riscrivere al momento
 * giusto, cioe' un pezzo di gestore della memoria che non c'e' — e una
 * mmap che finge di mappare un file consegnando zeri sarebbe il genere di
 * bugia che questo progetto rifiuta.
 *
 * ! SU FALLIMENTO RITORNA MAP_FAILED, cioe' (void *)-1, NON NULL. E' la
 * convenzione di POSIX, ed e' il modo classico di sbagliare a usarla:
 * `if (p == NULL)` non si accorge di niente.
 *
 * Chi ha solo bisogno di memoria usi malloc: questa serve a chi vuole
 * pagine intere e allineate, per esempio un garbage collector che ragiona
 * per pagine — ggc-page.cc di GCC fa esattamente cosi'.
 * ============================================================================= */
#define PROT_NONE       0x0
#define PROT_READ       0x1
#define PROT_WRITE      0x2
#define PROT_EXEC       0x4
#define MAP_SHARED      0x01
#define MAP_PRIVATE     0x02
#define MAP_FIXED       0x10
#define MAP_ANONYMOUS   0x20
#define MAP_ANON        MAP_ANONYMOUS
#define MAP_FILE        0       /* the old BSD name for "not anonymous": 0, as Linux */
/* Accettato e tolto: EX-OS non impegna la memoria prima del primo accesso
 * comunque (le pagine arrivano su fault). */
#define MAP_NORESERVE   0x4000
#define MAP_FAILED      ((void *)-1)

void   *mmap(void *addr, size_t lung, int prot, int flags, int fd, off_t off) EXOS_LFS(mmap);
void   *mmap64(void *addr, size_t lung, int prot, int flags, int fd, off64_t off);
int     munmap(void *addr, size_t lung);
/* Kernel 0.227, libc.a only (the floppy's libc.so has no room). PROT_NONE
 * is a page ring 3 cannot touch, PROT_EXEC is PROT_READ (no NX without PAE). A frame shared with other processes (library
 * code) cannot be made writable: EACCES. See paging_proteggi in the kernel. */
int     mprotect(void *addr, size_t lung, int prot);

/* pathconf: gli stessi limiti, ma riferiti a un file.
 * ! NON dipendono dal percorso: su EX-OS convivono quattro filesystem
 * con limiti diversi, e si risponde il massimo del piu' generoso — la
 * risposta prudente per chi dimensiona un buffer, quella sbagliata per
 * chi verifica se un nome ci sta. Vedi lib/libc.c. */
#define _PC_LINK_MAX            0
#define _PC_NAME_MAX            3
#define _PC_MAX_CANON           1   /* (18/11/2026, GNU nano) */
#define _PC_MAX_INPUT           2
#define _PC_PATH_MAX            4
#define _PC_PIPE_BUF            5
#define _PC_CHOWN_RESTRICTED    6
#define _PC_NO_TRUNC            7
#define _PC_VDISABLE            8

long    pathconf(const char *path, int nome);
long    fpathconf(int fd, int nome);

typedef long clock_t;

struct tms {
    clock_t tms_utime, tms_stime, tms_cutime, tms_cstime;
};

clock_t times(struct tms *t);
clock_t clock(void);

/* =============================================================================
 * getrusage — quanto ha consumato il processo
 *
 * ! EX-OS NON HA CONTABILITA' PER PROCESSO. Non c'e' un contatore di tick
 * spesi in modo utente e in modo kernel: lo scheduler assegna quanti e non
 * misura consumi. Quindi:
 *
 *   - `ru_utime` riporta il tempo TRASCORSO dall'avvio del sistema, non il
 *     tempo di CPU di questo processo. E' un limite superiore onesto, non
 *     una misura;
 *   - `ru_stime` e tutti gli altri campi valgono ZERO.
 *
 * Si dichiara perche' GCC la chiama con -ftime-report e perche' `times()`
 * da sola non basta a chi si aspetta questa forma. ! Chi ci costruisce
 * sopra un profilo otterra' numeri privi di significato: e' scritto qui,
 * ed e' scritto anche in lib/libc.c sopra l'implementazione.
 *
 * La struttura ha tutti i campi di POSIX anche se ne riempiamo due: chi
 * legge `ru_maxrss` deve poterlo scrivere senza che il codice non compili.
 * ============================================================================= */
#define RUSAGE_SELF      0
#define RUSAGE_CHILDREN (-1)

struct rusage {
    struct timeval ru_utime;    /* tempo in modo utente   — vedi sopra */
    struct timeval ru_stime;    /* tempo in modo kernel   — sempre 0 */
    long ru_maxrss;             /* tutti i campi seguenti sono 0 */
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

int getrusage(int chi, struct rusage *uso);

/* getpriority, setpriority, nice (kernel 0.377, voce 143): POSIX's nice
 * -20..19 on the kernel's five classes (< 0 high, 0 normal, 1..10 low,
 * 11..19 idle); more priority is root's only. Static and shared libc. */
#define PRIO_PROCESS 0
#define PRIO_PGRP    1
#define PRIO_USER    2
int getpriority(int quale, unsigned int chi);
int setpriority(int quale, unsigned int chi, int prio);
int nice(int quanto);

/* The boot logo (kernel 0.378, voce 150). avvio_logo(LOGO_STATO, 0) -> bit 0
 * logo = 1 in kernel.cfg (graphical login wanted), bit 1 the logo is on the
 * screen, bit 2 the screen is in graphics; avvio_logo(LOGO_AVANZA, per
 * thousand) moves its bar; avvio_logo(LOGO_FINE, 0) brings back the text.
 * -1 and errno on error (EPERM: AVANZA and FINE are root's). */
#define LOGO_STATO     0
#define LOGO_AVANZA    1
#define LOGO_FINE      2
#define LOGO_VOLUTO    1
#define LOGO_SCHERMO   2
#define LOGO_GRAFICA   4
int avvio_logo(int op, unsigned int val);

/* The syscalls of this process on the serial line (kernel 0.382, /bin/traccia):
 * 0 off, 1 the failed ones, 2 all; children and threads made later inherit
 * it. Returns the previous level, -1 and errno (ENOSYS before 0.382). */
int traccia_syscall(int livello);

/* wait4: waitpid with the child's resource use - EX-OS keeps none, so *uso
 * comes back zeroed (16 October 2026, LLVM's Program.inc). */
int wait4(int pid, int *stato, int opzioni, struct rusage *uso) __asm__("__exos_wait4_u");

/* Process groups and sessions, the kernel's (0.409): fork and spawn inherit
 * them, kill(-group) and killpg reach all of a group, Ctrl+C the group in the
 * foreground (tcsetpgrp, <termios.h>). EX-OS has no stopped state: SIGTTIN,
 * SIGTTOU and SIGTSTP stop nobody. */
int setsid(void);
int getsid(int pid);
int getpgid(int pid);
int getpgrp(void);
int setpgid(int pid, int pgid);
int setpgrp(void);
int killpg(int pgrp, int sig);

/* sigpending: always the empty set (no syscall knows the pending ones yet).
 * sigwait, sigtimedwait, sigwaitinfo, sigsuspend: real since kernel 0.279
 * (MariaDB); a signal another program sends and the target blocks stays
 * pending for them. Static libc only. */
int sigpending(sigset_t *s);
int sigwait(const sigset_t *s, int *sig);
int sigtimedwait(const sigset_t *s, siginfo_t *info, const struct timespec *t);
int sigwaitinfo(const sigset_t *s, siginfo_t *info);
int sigsuspend(const sigset_t *maschera);

/* sigqueue and the POSIX timers (kernel 0.388, D29). Static libc only. A
 * handler with SA_SIGINFO and sigwaitinfo read si_code, si_pid, si_uid and
 * si_value as on Linux (kill: SI_USER and the sender). Timers on REALTIME,
 * MONOTONIC, BOOTTIME and the processor-time clocks (PROCESS_CPUTIME_ID,
 * THREAD_CPUTIME_ID, pthread_getcpuclockid); SIGEV_SIGNAL, SIGEV_NONE,
 * SIGEV_THREAD (a new thread per expiry, as glibc), SIGEV_THREAD_ID. The
 * kernel counts in 10 ms ticks: a timer fires at the first tick after its
 * time, never before. 32 signals, no SIGRTMIN (D48). */
#ifndef EXOS_PTHREAD_ATTR_T
#define EXOS_PTHREAD_ATTR_T             /* also <pthread.h>'s: one type */
typedef struct {
    int     staccato;
    size_t  pila;           /* misura chiesta (la sceglie il kernel) */
    void   *pila_base;      /* riempiti da pthread_getattr_np */
    size_t  pila_misura;
} pthread_attr_t;
#endif
typedef void *timer_t;
#define SI_QUEUE        (-1)
#define SI_TIMER        (-2)
#define SIGEV_SIGNAL    0
#define SIGEV_NONE      1
#define SIGEV_THREAD    2
#define SIGEV_THREAD_ID 4
typedef struct sigevent {
    union sigval sigev_value;
    int          sigev_signo;
    int          sigev_notify;
    union {
#if defined(__x86_64__)
        int      _pad[12];              /* 64 bytes in all, as glibc */
#else
        int      _pad[13];
#endif
        pid_t    _tid;
        struct {
            void            (*_function)(union sigval);
            pthread_attr_t   *_attribute;
        } _sigev_thread;
    } _sigev_un;
} sigevent_t;
#define sigev_notify_function   _sigev_un._sigev_thread._function
#define sigev_notify_attributes _sigev_un._sigev_thread._attribute
#define sigev_notify_thread_id  _sigev_un._tid
struct itimerspec {
    struct timespec it_interval;
    struct timespec it_value;
};
int sigqueue(pid_t pid, int sig, const union sigval valore);
int timer_create(clockid_t orologio, struct sigevent *ev, timer_t *t);
int timer_settime(timer_t t, int flag, const struct itimerspec *nuovo, struct itimerspec *vecchio);
int timer_gettime(timer_t t, struct itimerspec *ora);
int timer_getoverrun(timer_t t);
int timer_delete(timer_t t);
#define CLOCKS_PER_SEC  100

/* Come listdir, ma parte dalla 'start'-esima voce. Serve per percorrere
 * una directory piu' grande del buffer: il kernel limita comunque quante
 * voci restituisce per chiamata (vedi READDIR_MAX_BATCH), e senza questa
 * il resto della directory era invisibile SENZA alcuna segnalazione.
 *
 * Uso tipico:
 *   int start = 0, n;
 *   while ((n = listdir_from(dir, buf, MAX, start)) > 0) {
 *       ... elabora le n voci ...
 *       start += n;
 *       if (n < MAX) break;      // ultima pagina
 *   }
 */
#ifndef EXOS_SOLO_POSIX
int     listdir_from(const char *path, DirEntry *buf, int max, int start);
#endif

/* Programmi che usano la libc implementano main() invece di _start().
 * La libc fornisce _start (naked, weak): legge argc/argv dallo stack
 * iniziale costruito da sys_spawn e chiama _libc_start → main().
 * I programmi che definiscono _start() propria (es. hello, shell)
 * la sovrascrivono al link senza includere _libc_start.
 *
 * main() NON e' dichiarata qui, ed e' voluto: un prototipo
 * `int main(int, char **)` in un header incluso da tutti rende ERRORE
 * l'altra forma ammessa dallo standard, `int main(void)` — quella con cui
 * e' scritto quasi ogni programma di esempio e di prova. Chi ne ha
 * bisogno e' lib/libc.c, che se la dichiara da se': i due argomenti in
 * piu' che passa a un main(void) la convenzione cdecl li ignora. */
void    _libc_start(int argc, char **argv);  /* richiamata da _start naked */

/* =============================================================================
 * IPC — comunicazione kernel-mediata tra task ring3.
 *
 * Un driver o servizio registra un nome all'avvio (ipc_register), poi
 * resta in attesa di messaggi con ipc_recv. Un client cerca il PID del
 * servizio con ipc_lookup e gli invia richieste con ipc_send — senza mai
 * conoscere direttamente la memoria del destinatario: il kernel copia i
 * dati attraverso un buffer intermedio (vedi kernel/ipc/ipc.c).
 * ============================================================================= */
/* Payload massimo di un messaggio. Vale 1536 e non 512 perché un frame
 * Ethernet arriva a 1514 byte e un driver di rete deve poterlo
 * consegnare intero — il perché per esteso sta in kernel/include/sched.h. */
#define IPC_MSG_MAX_DATA    1536
#define IPC_NAME_LEN        16

typedef struct {
    unsigned int  sender_pid;
    /* ! IL CAMPO SI CHIAMA `tipo` E NON `type`, e non e' un vezzo linguistico.
     *
     * `type` e' una parola che il codice di terzi definisce come MACRO. Non e'
     * un caso limite: openlibm scrive `#define type float` in cima a
     * s_lroundf.c e poi include gli header di sistema, e a quel punto questa
     * riga diventa `unsigned int float` — un errore che il compilatore segnala
     * SULLA DEFINIZIONE DELLA MACRO, in un file di terzi, senza nominare mai
     * il nostro header:
     *
     *     src/s_lroundf.c:4:25: error: two or more data types in declaration
     *          4 | #define type            float
     *
     * Un header pubblico e' incluso da codice che non conosciamo, quindi non
     * puo' usare parole comuni come nomi di campo. Le altre della stessa
     * famiglia — `class`, `new`, `delete`, `template` — qui non ci sono, ed e'
     * stato verificato: le userebbe il C++ come parole chiave, e libstdc++
     * include questo file. */
    unsigned int  tipo;
    unsigned int  len;
    /* ! QUI NON C'E' NESSUN data[], E NON E' UNA DIMENTICANZA.
     *
     * Questa struttura serve solo a ricevere l'INTESTAZIONE di un
     * messaggio: ipc_recv scrive il payload nel buffer separato che gli
     * si passa, e non ha mai scritto niente qui dentro. Fino ad agosto
     * 2026 c'era comunque un array di 512 byte, copiato dal kernel per
     * intero a ogni ricezione — 512 byte di traffico e di stack per un
     * campo che nessuno leggeva.
     *
     * Toglierlo è servito a poter alzare il limite dei messaggi a 1536
     * senza che ogni driver si portasse 1.5 KB di stack in più per
     * niente. Il costo del frame Ethernet lo paga la mailbox nel kernel,
     * dove serve, e non chi la legge. */
} IpcMessage;

/* Invia un messaggio a dest_pid. data può essere NULL se len=0.
 * Ritorna 0 su successo, <0 su errore (-ESRCH se dest_pid non esiste,
 * -EBUSY se la mailbox del destinatario resta piena troppo a lungo). */
int     ipc_send(unsigned int dest_pid, unsigned int tipo,
                  const void *data, unsigned int len);

/* Riceve il prossimo messaggio nella propria mailbox, bloccando se
 * vuota. out_meta (opzionale) riceve sender_pid/type/len; buf riceve il
 * payload fino a buf_len byte. Ritorna 0 su successo. */
int     ipc_recv(IpcMessage *out_meta, void *buf, unsigned int buf_len);

/* =============================================================================
 * Come ipc_recv, ma rinuncia dopo timeout_ms e ritorna -110 (ETIMEDOUT).
 * timeout_ms == 0 = attesa senza scadenza, cioè esattamente ipc_recv.
 *
 * È la primitiva che permette a un programma interattivo di fare
 * qualcosa MENTRE aspetta. Senza, chi attende un tasto resta fermo
 * finché non lo si preme: nessun orologio che avanza, nessun
 * autosalvataggio a tempo, nessun aggiornamento di stato. Il ciclo
 * tipico e' quello di qualunque interfaccia —
 *
 *   for (;;) {
 *       disegna();
 *       if (ipc_recv_timeout(&meta, buf, sizeof buf, 500) == 0) gestisci(buf);
 *       // scaduta: si torna a disegnare, e l'orologio e' avanzato
 *   }
 *
 * La scadenza e' arrotondata per eccesso al tick del PIT (10 ms): non
 * ha senso chiederne una piu' fine di cosi'.
 * ============================================================================= */
int     ipc_recv_timeout(IpcMessage *out_meta, void *buf, unsigned int buf_len,
                         unsigned int timeout_ms);

/* =============================================================================
 * ipc_recv_chi — ricevere sapendo CHI ha scritto (kernel 0.356, voce 111)
 *
 * Come ipc_recv_timeout, e in piu' l'uid e il gid del mittente, TIMBRATI DAL
 * KERNEL quando il messaggio e' partito. Un driver che deve dire «questo solo
 * root» (la rete: trasmettere, ricevere i frame, scrivere un referto) decide
 * su quelli, senza chiedere l'uid del PID con una seconda chiamata: in mezzo il
 * PID poteva morire e passare a un altro.
 *
 * ! UN MESSAGGIO GIA' SULLO SCAFFALE (ipc_rimetti, ipc_scegli) NON HA TIMBRO:
 * arriva con uid e gid IPC_CHI_IGNOTO, che non e' root. Chi controlla i
 * permessi legge con questa e non mette niente sullo scaffale.
 *
 * Su un kernel prima della 0.356 rende -ENOSYS.
 * ============================================================================= */
typedef struct {
    unsigned int  sender_pid;
    unsigned int  tipo;
    unsigned int  len;
    unsigned int  uid;
    unsigned int  gid;
} IpcChi;

#define IPC_CHI_IGNOTO  0xFFFFFFFFu

int     ipc_recv_chi(IpcChi *out, void *buf, unsigned int buf_len,
                     unsigned int timeout_ms);

/* =============================================================================
 * ipc_filtro — chi puo' scrivere nella mia cassetta (kernel 0.359, voce 111)
 *
 *   IPC_FILTRO_CONSOLE  root e chi ha fatto login a una console della
 *                       macchina: tastiera, mouse, audio, schermo;
 *   IPC_FILTRO_MIO      root e il mio utente: wserver.
 *
 * Gli altri ricevono -EPERM da ipc_send, qualunque tipo mandino: nessun
 * protocollo deve inventarsi una risposta di rifiuto. Lo si chiama dopo
 * ipc_register. Su un kernel prima della 0.359 rende -ENOSYS, e la cassetta
 * resta aperta come prima.
 *
 * console_utente(0, n) dice chi siede alla console n (-1 nessuno);
 * console_utente(1, uid) e console_utente(2, 0) li usa login (solo root).
 * ============================================================================= */
#define IPC_FILTRO_APERTO   0
#define IPC_FILTRO_CONSOLE  1
#define IPC_FILTRO_MIO      2
int     ipc_filtro(unsigned int modo);
int     console_utente(unsigned int azione, unsigned int arg);

/* =============================================================================
 * ipc_scegli — aspettare il PROPRIO messaggio quando la cassetta e' di due
 *
 * ! LA MAILBOX E' UNA SOLA E I CONSUMATORI SONO PIU' D'UNO. Un'applicazione
 * grafica riceve nella stessa coda gli eventi del server a finestre E le
 * risposte dello stack IP; e non si puo' «non leggere» un messaggio, perche'
 * ipc_recv lo toglie dalla coda del kernel e non c'e' modo di sbirciare.
 *
 * Chi aspetta passa un FILTRO, che di ogni messaggio dice una di tre cose:
 *
 *     IPC_MIO      e' quello che aspettavo: consegnamelo
 *     IPC_ALTRUI   non e' mio: lascialo dov'e', lo aspetta un altro
 *     IPC_BUTTA    non e' di nessuno: e' una risposta vecchia, si butta
 *
 * ! CIO' CHE E' ALTRUI NON PASSA MAI PER LE MANI DI CHI NON LO VUOLE, ed e'
 * l'intero punto: resta sullo scaffale della libc, in ordine d'arrivo, finche'
 * non viene a prenderselo il suo padrone. Chi legge non puo' perdere quel che
 * non ha mai tenuto in mano.
 *
 * ! E NON SI RIMETTE NIENTE: un ALTRUI si SALTA. Rimettere e rileggere subito
 * rende lo stesso messaggio all'infinito, perche' lo scaffale si serve prima
 * della coda del kernel — la trappola che questa funzione toglie di mezzo.
 *
 * Rende i byte consegnati (>= 0), -ETIMEDOUT se scade, o l'errore del kernel.
 * `ms == 0` vuol dire attesa senza scadenza, come in tutta questa libc, e la
 * scadenza vale per TUTTA la chiamata, non per ogni singola lettura.
 *
 * ! E `ms == IPC_SUBITO` VUOL DIRE «SOLO QUEL CHE C'E' GIA'», che non e' la
 * stessa cosa di una scadenza corta: la piu' corta che il kernel sappia
 * rappresentare e' un tick del PIT, dieci millisecondi. Chi guarda la posta
 * mentre aspetta altro — la pompa dei messaggi di una finestra durante uno
 * scaricamento — la guarda otto volte per giro, e otto tick sono ottanta
 * millisecondi buttati a ogni giro.
 * ============================================================================= */
#define IPC_ALTRUI   0
#define IPC_MIO      1
#define IPC_BUTTA  (-1)

/* Una scadenza che vuol dire «non aspettare affatto». */
#define IPC_SUBITO  ((unsigned int)-1)

typedef int (*IpcFiltro)(const IpcMessage *meta, void *dato);

int     ipc_scegli(IpcFiltro filtro, void *dato, IpcMessage *out_meta,
                   void *buf, unsigned int buf_len, unsigned int ms);

/* Quanti messaggi sono gia' sullo scaffale, cioe' quanti se ne possono avere
 * senza chiedere niente al kernel.
 *
 * ! SERVE A CHI DORME SU poll(): poll guarda la coda DEL KERNEL, e un messaggio
 * gia' messo da parte non la fa scattare. Senza questo controllo un evento
 * lasciato sullo scaffale mentre si scaricava una pagina resterebbe li' fino al
 * prossimo messaggio che arriva davvero — su uno schermo fermo, per sempre. */
unsigned int ipc_pronto(void);

/* Mette un messaggio sullo scaffale, come fa ipc_scegli con un IPC_ALTRUI.
 *
 * ! E' LA PRIMITIVA SOTTO ipc_scegli, E QUASI SEMPRE SI VUOLE QUELLA. Chi la
 * chiama a mano deve ricordarsi che lo scaffale si serve PRIMA della coda del
 * kernel: rimettere un messaggio e rileggere subito vuol dire ritrovarselo
 * davanti all'infinito. E' il difetto che ha tenuto ferma la pompa dei messaggi
 * del navigatore per tutto il tempo che uno stack IP aveva una risposta da
 * parte.
 *
 * Rende 0, oppure -1 se lo scaffale e' pieno — e in quel caso il messaggio si
 * perde. */
int     ipc_rimetti(const IpcMessage *meta, const void *dati, unsigned int len);

/* Registra il chiamante come fornitore del servizio 'name' (es. "tty",
 * "floppy"). Ritorna 0 su successo, <0 se il nome è già in uso. */
int     ipc_register(const char *name);

/* Cerca il PID del processo che fornisce 'name'.
 * Ritorna il PID (>0) su successo, <0 se non trovato. */
int     ipc_lookup(const char *name);

/* Come ipc_lookup(), ma riprova per `ms` millisecondi prima di arrendersi.
 *
 * ! SERVE A CHI PARTE DA [modules] DI kernel.cfg: quei processi il kernel li
 * avvia TUTTI INSIEME, quindi chi dipende da un altro puo' arrivare prima che
 * quello si sia registrato. In uno script l'ordine lo garantiva chi l'ha
 * scritto; all'avvio non lo garantisce nessuno, e un driver che esce perche'
 * era in anticipo di mezzo secondo lascia la rete spenta fino al riavvio
 * successivo — dove magari funziona. */
int     ipc_attendi(const char *name, unsigned int ms);

/* =============================================================================
 * Hardware kernel-mediato — accesso a IRQ e porte I/O per driver ring3.
 *
 * Un driver ring3 non può eseguire in/out o gestire direttamente un IDT
 * gate (istruzioni privilegiate, CPL=3 le rifiuta con #GP). Il kernel
 * media entrambi gli accessi: irq_bind() fa arrivare gli interrupt
 * hardware come messaggi IPC (vedi IpcMessage — sender_pid=0 e
 * type=0xFFFFFFFF segnalano una notifica IRQ, il payload è l'uint32_t
 * col numero IRQ); ioport_bind() dichiara quali porte il processo può
 * toccare, verificate ad ogni ioport_in/ioport_out dal kernel.
 * ============================================================================= */
#define IPC_SENDER_KERNEL    0
#define IPC_TYPE_IRQ_NOTIFY  0xFFFFFFFFu

/* Rivendica un IRQ hardware (0-15). Ritorna 0 su successo, -EEXIST se
 * già rivendicato da un altro processo vivo. */
int     irq_bind(unsigned int irq);

/* ! OBBLIGATORIA DOPO OGNI NOTIFICA DI IRQ. Il kernel maschera la linea
 * PRIMA di consegnare la notifica, e finché non si chiama questa resta
 * chiusa: il driver riceverebbe un solo interrupt e poi silenzio.
 *
 * Non è burocrazia. Un driver ring3 non gira dentro l'interrupt: fra la
 * notifica e il momento in cui tocca la scheda passano dei tick. Su un
 * IRQ a livello — tutti quelli PCI — la scheda tiene la linea alta finché
 * non le si azzera il registro di stato, quindi senza mascheramento
 * l'interrupt riparte subito e il processo driver non riceve mai la CPU
 * per andare ad azzerarlo. La macchina si ferma.
 *
 * Si chiama DOPO aver azzerato lo stato della scheda, mai prima. */
int     irq_done(unsigned int irq);

/* Restituisce una linea rivendicata con irq_bind(). ! SERVE SOLO A UNA
 * SONDA: chi cerca su quale IRQ e' cablata una scheda che non lo dichiara
 * — una Sound Blaster anteriore alla 16 — ne rivendica quattro, ne scopre
 * una e deve poter ridare indietro le altre tre. NON e' un «chiudi» da
 * chiamare prima di uscire: alla morte del processo le rilascia tutte il
 * kernel, e un driver vivo che restituisce la linea del proprio hardware
 * sta solo spegnendolo senza dirlo. Rende 0, -EPERM se non e' tua. */
int     irq_unbind(unsigned int irq);

/* =============================================================================
 * Edges with their instant (kernel 0.323, voce 98)
 *
 * For a driver that measures the TIME between the edges of an interrupt line:
 * the ACK pin of the parallel port, where a Commodore datasette sends waves of
 * 180-500 microseconds, or a prototype board. The kernel notes the finest
 * clock at the entry of each interrupt, keeps the instants in a ring of
 * `quanti`, and sends ONE notification (IPC_TYPE_IRQ_NOTIFY) until they are
 * read; the line is not masked between edges, so irq_done is not needed.
 *
 * ! ONLY THE SOLE OWNER OF AN EDGE LINE: irq_bind first; -EBUSY if another
 * driver shares it (a shared PCI line is level-triggered and would never stop
 * interrupting without its driver clearing the card).
 *   irq_fronti_accendi  0, or -errno
 *   irq_fronti_leggi    how many instants it wrote (the oldest first)
 *   irq_fronti_stato    the clock's hz (TSC, or 1193182 without RDTSC) and
 *                       the clock now, for anybody; for the owner also the
 *                       edges lost to a full ring
 * ============================================================================= */
typedef struct {
    unsigned int       hz;
    unsigned int       cap;
    unsigned int       in_coda;
    unsigned int       persi;
    unsigned int       fronti;
    unsigned int       tsc;         /* 1 = hz is the TSC's, RDTSC reads it */
    unsigned int       spuri;       /* edges taken from a "spurious" IRQ 7/15 */
    unsigned int       riservato;
    unsigned long long adesso;
} IrqFrontiStato;
int     irq_fronti_accendi(unsigned int irq, unsigned int quanti);
int     irq_fronti_spegni(unsigned int irq);
int     irq_fronti_leggi(unsigned int irq, unsigned long long *istanti, unsigned int max);
int     irq_fronti_stato(unsigned int irq, IrqFrontiStato *s);

/* =============================================================================
 * fdprova — la prova passo passo del drive floppy
 *
 * Rende quanti passi hanno dato problemi (0 = nessuno), oppure -EPERM se non
 * la chiede root.
 *
 * ! I PASSI LI STAMPA IL KERNEL mentre la prova va avanti, non questa
 * funzione: meta' della prova la fa l'orecchio di chi sta davanti alla
 * macchina, e «adesso la testina va a cilindro 40» va letto PRIMA del rumore.
 * Chi chiama stampa il verdetto, non la cronaca. */
/* =============================================================================
 * La prova passo passo del drive floppy
 *
 * Riempie fino a `max` passi e rende quanti ne ha registrati, oppure -EPERM
 * se non la chiede root. Con `passi` NULL la prova si fa lo stesso.
 *
 * ! I PASSI SI ANNUNCIANO A SCHERMO MENTRE LA PROVA GIRA, e li stampa il
 * kernel: meta' della prova la fa l'orecchio di chi sta davanti alla macchina.
 * Questi dati servono a scriverne un log, non a raccontarla.
 *
 * ! FdPasso DEVE RESTARE IDENTICA a quella in kernel/include/syscall.h.
 * ============================================================================= */
#define FD_MSR          1
#define FD_RESET_IRQ    2
#define FD_SENSE        3
#define FD_MOTORE_ON    4
#define FD_RECAL        5
#define FD_SEEK         6
#define FD_LETTURA      7
#define FD_RIPETUTA     8
#define FD_MOTORE_OFF   9

typedef struct {
    unsigned int passo;
    unsigned int codice;
    int          esito;
    unsigned int a, b;
} FdPasso;

#define FD_RIACCESO    10

#define KB_OCCUPATO     20
#define KB_STATO        21
#define KB_SELFTEST     22
#define KB_PORTA        23
#define KB_CONFIG       24
#define KB_RESET        25
#define KB_SCANSIONE    26
#define KB_PIC          27
#define KB_TASTI        28

int     fdprova(FdPasso *passi, unsigned int max);

/* La prova passo passo della tastiera. Stesso contratto di fdprova().
 * ! CHIEDE CHE /dev/kbd.drv NON SIA CARICATO: legge il buffer dell'8042 a
 * tappeto, e due lettori si rubano i byte a vicenda. Si esegue da
 * dist/diagnostic.img, che i moduli non li carica. */
int     kbprova(FdPasso *passi, unsigned int max);

/* Solo lo stato: quale delle due strade serve la tastiera, se il servizio
 * 'kbd' e' registrato, chi ha l'IRQ1, se la linea e' aperta nel PIC.
 * ! QUESTA SI PUO' CHIAMARE CON kbd.drv CARICATO — guarda variabili del
 * kernel e non parla con l'8042, quindi non ruba byte a nessuno. */
int     kbstato(FdPasso *passi, unsigned int max);
#define KB_SORGENTE     29

/* =============================================================================
 * Memoria per un bus master — vedi kernel/include/syscall.h per il perche'
 *
 * ! DEVE RESTARE IDENTICA a DmaZona in kernel/include/syscall.h: la
 * struttura la riempie il kernel scrivendo nella memoria del processo, e
 * due definizioni che divergono danno un indirizzo fisico letto dal campo
 * sbagliato — cioe' una scheda che fa DMA dove capita.
 * ============================================================================= */
typedef struct {
    unsigned int byte;      /* in:  quanti byte servono */
    unsigned int virt;      /* out: indirizzo nel processo */
    unsigned int fisico;    /* out: indirizzo da dare alla scheda */
} DmaZona;

int     dma_alloc(DmaZona *z);
/* or'ed into DmaZona.byte: the block below 16 MB, where the ISA DMA
 * controller (8237: Sound Blaster, floppy) reaches; kernel 0.388 - an older
 * kernel answers EINVAL or ENOMEM (the size looks like 2 GB) */
#define DMA_ISA         0x80000000u

/* =============================================================================
 * mmio_map — i registri di un dispositivo, dentro il proprio processo
 *
 * `fisico` e `byte` descrivono la finestra che la scheda decodifica, e si
 * leggono da un BAR PCI (PciDispositivo.bar[i] con bar_io[i] == 0). In
 * uscita `virt` e' l'indirizzo con cui il processo la vede.
 *
 *     MmioZona m;
 *     m.fisico = d.bar[0];
 *     m.byte   = 0x20000;
 *     if (mmio_map(&m) == 0) reg = (volatile unsigned int *)m.virt;
 *
 * ! IL PUNTATORE VA `volatile`, SEMPRE. Un registro cambia senza che
 * nessuno scriva, e leggerlo ha effetti: senza volatile il compilatore
 * tiene il valore in un registro della CPU, ripete la lettura solo quando
 * gli pare, e un ciclo che aspetta un bit non finisce mai.
 *
 * ! SOLO PER I DRIVER, e «driver» vuol dire una cosa precisa: l'eseguibile
 * dev'essere stato caricato da un file che si chiama <qualcosa>.drv.
 * Altrimenti -EPERM. Non c'e' niente da chiamare per ottenere il permesso —
 * lo decide il kernel guardando il nome, quindi un programma che vuole
 * guidare dell'hardware va CHIAMATO in un modo, non corretto.
 *
 * E la finestra deve stare SOPRA la RAM: chiedere un indirizzo che e' memoria
 * normale da' -EPERM lo stesso, perche' sarebbe un buco verso il kernel e non
 * un servizio.
 *
 * Le pagine sono NON CACHEABILI d'ufficio, e non c'e' modo di chiederle
 * altrimenti: con la cache accesa le scritture ai registri resterebbero
 * nella cache e le letture renderebbero valori vecchi.
 *
 * ! NON SI SMAPPA. La finestra torna al sistema quando il processo muore.
 *
 * STRUTTURA DUPLICATA A MANO da kernel/include/syscall.h e ripetuta in
 * lib/libc.c, che non include questo file: TRE copie, tutte identiche.
 * ============================================================================= */
typedef struct {
    unsigned int fisico;    /* in:  base della finestra, da un BAR PCI */
    unsigned int byte;      /* in:  quanto e' larga */
    unsigned int virt;      /* out: dove il processo la vede */
} MmioZona;

/* ! ONE CARD, ONE DRIVER (kernel 0.374): a window of a card belongs to the
 * first program that maps it (-EBUSY for the next), unless both put
 * MMIO_CONDIVISA in `byte` (video). The legacy hole 0xA0000-0xFFFFF is
 * always common. */
#define MMIO_CONDIVISA 0x80000000u

int     mmio_map(MmioZona *m);

/* mmio_map of a window that may be above 4 GB (kernel 0.398), where a UEFI
 * firmware puts the 64-bit BARs: the address from pci_bar_mem() of
 * drivers/pci/pci_proto.h, m->byte as for mmio_map, m->virt back. */
int     mmio_map_a(MmioZona *m, unsigned long long fisico);

/* mmio_map with MMIO_CONDIVISA, leaving m->byte as the caller wrote it */
/* __inline__, not inline: -std=c89 programs (argon2 in LibreOffice) include this */
static __inline__ int mmio_map_condivisa(MmioZona *m)
{
    MmioZona c = *m;
    int      r;

    c.byte |= MMIO_CONDIVISA;
    r = mmio_map(&c);
    m->virt = c.virt;
    return r;
}

/* =============================================================================
 * UN DISCO SERVITO DA QUESTO PROCESSO — blk_offri / blk_attendi / blk_risposta
 *
 * ! A COSA SERVE. Un driver in ring 3 — una chiavetta USB, domani un disco di
 * rete — dichiara «esisto, sono grande cosi'», e da quel momento il suo
 * dispositivo si monta come qualunque altro: `mount usb0 /USB/DRIVE0`, e poi
 * `ls`, `cp`, tutto. Senza questo, un driver USB leggerebbe settori che
 * nessun filesystem puo' montare.
 *
 * Il giro e' sempre lo stesso, e sta in tre righe:
 *
 *     BlkOfferta o = { "usb0", settori, 0, 512, 0 };
 *     blk_offri(&o);
 *
 *     BlkRichiesta r;
 *     r.dati = buffer;  r.dati_max = sizeof(buffer);
 *     while (blk_attendi(&r, 0) == 0) {
 *         int esito = (r.op == BLKR3_LEGGI) ? leggi(r.lba_lo, r.settori, buffer)
 *                                           : scrivi(r.lba_lo, r.settori, buffer);
 *         blk_risposta(&r, esito);
 *     }
 *
 * ! IL BUFFER DEV'ESSERE DI ALMENO BLKR3_SETTORI_RICHIESTA SETTORI. Il kernel
 * spezza le richieste piu' lunghe, ma non quelle: se `dati_max` e' piu'
 * piccolo, blk_attendi() rende -EINVAL su una scrittura, e il filesystem si
 * ritrova un errore di I/O che sembra un guasto del disco.
 *
 * ! E NON SI LEGGE UN FILE SUL PROPRIO DISPOSITIVO. Si aspetterebbe la
 * risposta che si deve dare da soli: il kernel lo rifiuta con -EDEADLK invece
 * di lasciar credere a una macchina piantata.
 *
 * ! SOLO PER I DRIVER, come ioport_bind e mmio_map: chi offre un disco decide
 * cosa il filesystem ci legge dentro.
 *
 * STRUTTURE DUPLICATE A MANO da kernel/include/syscall.h, come VideoInfo e
 * ShmZona: stanno anche in tools/abi-bersaglio.c.
 * ============================================================================= */

#define BLKR3_LEGGI               1
#define BLKR3_SCRIVI              2
#define BLKR3_SVUOTA              3
#define BLKR3_SETTORI_RICHIESTA   8   /* il buffer non sia piu' piccolo di 8*512 */
/* (kernel 0.393) r.dati = NULL, r.dati_max = BLKR3_AREA | bytes: no buffer of
 * the driver's own, the kernel makes an AREA per device (a shared zone) and
 * at every answer of blk_attendi puts its address in r.dati and its size in
 * r.dati_max (with the bit): requests as big as the area, the sectors read
 * and written in place, one copy instead of two. Keep r.dati between calls:
 * a device ejected and offered again takes the same area back. An older
 * kernel answers -EFAULT. */
#define BLKR3_AREA                0x80000000u

typedef struct {
    char         nome[12];        /* "usb0": il nome con cui si montera' */
    unsigned int settori_lo, settori_hi;
    unsigned int byte_settore;    /* oggi solo 512 */
    unsigned int sola_lettura;
} BlkOfferta;

typedef struct {
    unsigned int op;              /* out: BLKR3_LEGGI, _SCRIVI o _SVUOTA */
    unsigned int lba_lo;          /* out */
    unsigned int lba_hi;          /* out */
    unsigned int settori;         /* out */
    unsigned int quale;           /* out: quale dei propri dispositivi */
    void        *dati;            /* in:  il buffer */
    unsigned int dati_max;        /* in:  quanto e' grande, in byte */
} BlkRichiesta;

/* Rende l'indice del dispositivo (>= 0) o -errno. */
int     blk_offri(BlkOfferta *o);

/* Aspetta la prossima richiesta. `ms` a 0 = senza scadenza.
 * Rende 0, -ETIMEDOUT, o un altro -errno. */
int     blk_attendi(BlkRichiesta *r, unsigned int ms);

/* Dichiara com'e' andata: `esito` 0 oppure -errno. */
int     blk_risposta(BlkRichiesta *r, int esito);

/* Rilegge la tabella delle partizioni di un dispositivo servito da un driver
 * (usb0, ram0) e registra le sue finestre: usb0p1, usb0p2, ...
 *
 * Rende quante ne ha trovate, 0 se il supporto non ha una tabella — il caso
 * normale di una chiavetta — oppure -errno.
 *
 * ! NON LA CHIAMA IL DRIVER CHE HA OFFERTO IL DISPOSITIVO: leggerebbe il
 * proprio disco e si aspetterebbe da solo (-EDEADLK). La chiama chi si accorge
 * che il dispositivo e' comparso. E' di root, come mount. */
int     blk_scansiona(const char *nome);

/* =============================================================================
 * blk_espelli — «questa chiavetta la tolgo»
 *
 * Ritira un dispositivo servito da un processo (usb0; dando una sua partizione
 * si risale al supporto). Il driver che lo serviva torna a guardare le porte,
 * quindi la stessa chiavetta tolta e reinfilata viene ripresa da capo.
 *
 * ! SMONTARE PRIMA, o rende -EBUSY: un dispositivo ritirato sotto un montaggio
 * non sparisce, resta li' guasto — che e' peggio di lasciarlo stare. Lo fa
 * /bin/eject, che smonta e poi chiama questa.
 *
 * Rende 0, -EBUSY se e' ancora montato (lui o una sua partizione), -EINVAL se
 * non e' servito da un processo (un disco ATA non si espelle), -ENOENT se quel
 * nome non c'e'. E' di root, come mount.
 * ========================================================================== */
int     blk_espelli(const char *nome);

/* =============================================================================
 * video_info — dov'e' il framebuffer e che forma ha
 *
 * ! SENZA QUESTO, mmio_map() NON BASTA A DISEGNARE. Sa mappare una finestra
 * fisica qualunque, ma l'indirizzo del framebuffer lo conosce solo il kernel:
 * gliel'ha dato Stage 2, l'unico che poteva chiederlo al BIOS in modo reale.
 * Senza, un server grafico dovrebbe INDOVINARE un indirizzo fisico.
 *
 * ! larghezza == 0 VUOL DIRE MODO TESTO, e non e' un errore: vuol dire che
 * nessuno ha chiesto la grafica, o che la scheda non offriva la risoluzione
 * richiesta e Stage 2 ha ripiegato sul testo.
 *
 * ! NON CONCEDE NIENTE, DICE DEI NUMERI, quindi non e' riservata ai driver:
 * mappare resta un privilegio da .drv, e chi non lo e' con questi numeri non
 * ci fa niente.
 *
 *     VideoInfo v;
 *     if (video_info(&v) == 0 && v.larghezza) {
 *         MmioZona m;
 *         m.fisico = v.fisico;
 *         m.byte   = v.passo * v.altezza;
 *         mmio_map(&m);              // solo da un .drv
 *     }
 *
 * STRUTTURA DUPLICATA A MANO da kernel/include/syscall.h e da lib/libc.c:
 * TRE copie, tutte identiche. Per questo sta in tools/abi-bersaglio.c.
 * ============================================================================= */
typedef struct {
    unsigned int fisico;    /* out: indirizzo fisico, 0 = modo testo */
    unsigned int passo;     /* out: byte per riga di scansione */
    unsigned int larghezza; /* out: pixel */
    unsigned int altezza;   /* out: pixel */
    unsigned int bit;       /* out: bit per pixel: 16, 24 o 32 */
} VideoInfo;

int     video_info(VideoInfo *v);

/* video_modi — the video modes the card offers (kernel 0.261): at most `max`
 * copied into v, the number known returned (0 when the system booted in
 * text mode: Stage 2 reads the list only when asked for graphics). The same
 * layout as kernel/include/syscall.h. */
typedef struct {
    unsigned short larghezza;
    unsigned short altezza;
    unsigned char  bit;
    unsigned char  riserva;
    unsigned short vbe;
} VideoModo;
int     video_modi(VideoModo *v, int max);

/* video_scheda — which card and which screen (kernel 0.267): what Stage 2
 * read with the BIOS at boot - the names the video BIOS gives of itself and
 * the screen's EDID. Rende 1 e riempie s; 0 when Stage 2 did not look (text
 * mode, or an older Stage 2). The same layout as kernel/include/syscall.h. */
typedef struct {
    unsigned int   magic;
    unsigned char  edid_ok;         /* 1 = edid[] holds the screen's EDID */
    unsigned char  riserva;
    unsigned short vbe_versione;    /* 0x0300 = VBE 3.0 */
    unsigned short memoria_64k;     /* video memory, in 64 KB */
    unsigned char  riserva2[6];
    char           fornitore[48];   /* e.g. "NVIDIA Corporation" */
    char           prodotto[48];    /* e.g. "MCP77 / MCP78 - mcp77-..." */
    char           revisione[16];
    char           oem[48];
    unsigned char  edid[128];
} VideoScheda;
int     video_scheda(VideoScheda *s);

/* video_schermo — the screen, from the EDID in s: the native resolution
 * (the first detailed timing, 0x0 if none), the size in cm, the PNP maker
 * (3 letters), the model number and the name. Rende 1, 0 without a valid
 * EDID (and then m is all zeros). */
typedef struct {
    unsigned int   larghezza, altezza;
    unsigned int   cm_largo, cm_alto;
    char           fabbricante[4];
    unsigned short modello;
    char           nome[14];
} VideoSchermo;
int     video_schermo(const VideoScheda *s, VideoSchermo *m);

/* video_cambia — the framebuffer moved (SYS_VIDEO_CAMBIA 30, kernel 0.272):
 * a card driver that switched the mode itself (nv50.drv) tells the kernel
 * where the new framebuffer is and its shape; the console is redone on it,
 * and video_info / fb_map give the new one from then on. Root and a .drv
 * only. 0, or -1 with errno: EPERM, EINVAL, EBUSY (the desktop holds the
 * graphics), EIO (could not be mapped: the old one stays). */
typedef struct {
    unsigned int fisico;        /* physical address */
    unsigned int larghezza, altezza;
    unsigned int passo;         /* bytes per line */
    unsigned int bit;           /* 16, 24 or 32 */
} VideoCambio;
int     video_cambia(const VideoCambio *v);
/* (kernel 0.393, voce 184 step A) fisico == 0: the driver put the card back
 * in the boot mode and gives the screen back (the console returns to the
 * boot framebuffer, or to text). video_avvio: that boot mode (fisico 0 =
 * text); -1 ENOSYS on an older kernel. */
int     video_avvio(VideoInfo *v);
/* bios_bassa (kernel 0.393, voce 184 step D): the first 0x600 bytes of memory
 * as Stage 2 left them - the real-mode interrupt vectors and the BIOS data
 * area - into buf, for a BIOS emulator (svga.drv). Root and a .drv only. 0,
 * or -1 with errno (ENOSYS: an older kernel). */
#define BIOS_BASSA_BYTE 0x600u
int     bios_bassa(void *buf);

/* avvio_blocco — `<driver> -install` / `-remove`: the driver's block in
 * /boot/avvio.sh, headed `# -install <name>` and ending at the first blank
 * line, so that hwconfig carries it over when it rewrites the file. righe =
 * the block's lines (comments and commands), NULL removes it. Placed before
 * `@echo Sistema pronto.`, or at the end. 1 written, 0 nothing to change, -1
 * with errno. avvio_ha_riga: 1 if a line of avvio.sh starts with inizio. */
int     avvio_blocco(const char *nome, const char *righe);
int     avvio_ha_riga(const char *inizio);

/* driver_installa & co. (voce 24): what `<driver> -install` / `-remove` call.
 * They check root, print one line and return the exit code (0 / 1).
 *   driver_installa        a block in avvio.sh (righe), or says that a line of
 *                          hwconfig already starts it; -remove comments that out
 *   driver_installa_prima  comando as one line before the first live line
 *                          starting prima_di (the card before `ip.drv`); with
 *                          no such line, the block senza
 *   driver_installa_modulo chiave = valore in [modules] of /boot/kernel.cfg
 *                          (kernel.cfg.bak keeps the old one); -remove only
 *                          if the key has that value
 *   driver_chi_accende     a part of the system: says who starts it
 * file_sostituisci: testo in place of path through path.nuovo; 1 or -1. */
int     driver_installa(const char *nome, const char *righe, int togli);
int     driver_installa_prima(const char *nome, const char *comando, const char *prima_di,
                              const char *senza, int togli);
/* driver_installa_rete: a network card, `nome &` before `ip.drv &` */
int     driver_installa_rete(const char *nome, int togli);
int     driver_installa_modulo(const char *nome, const char *chiave, const char *valore, int togli);
int     driver_chi_accende(const char *nome, const char *chi);
int     file_sostituisci(const char *path, const char *testo, unsigned int k);

/* modulo_kernel — kernel modules (kernel 0.263, SYS_MODULO 28).
 *   modulo_kernel(0, (uintptr_t)buf, size)   the loaded modules' names, one
 *                                            per line; returns how many
 *   modulo_kernel(1, (uintptr_t)path, forza) loads one (root only); forza = 1
 *                                            skips version, arch and SHA-256
 * -1 with errno: EBADMSG (not built for this kernel, or damaged), EEXIST
 * (already loaded), ENOEXEC (not a module, or it refused), EPERM, ENOENT. */
int     modulo_kernel(int op, uintptr_t a, uintptr_t b);

/* =============================================================================
 * log_seriale — una riga che arriva anche se nessuno guarda la tua console
 *
 * ! NON E' UN DOPPIONE DI printf, E LA DIFFERENZA E' TUTTA QUI. printf scrive
 * sulla console del processo: se quella console non e' quella a video, il
 * messaggio non lo legge nessuno — e se il processo e' un server grafico che
 * gira su una console sua, non lo legge nessuno MAI.
 *
 * Serve a chi deve poter riferire un guasto proprio quando il guasto gli
 * impedisce di farsi vedere. Il 14 agosto 2026 il server a finestre avviato
 * sulla console 1 non dipingeva, e i suoi messaggi d'errore finivano sulla
 * console che non si riusciva a guardare: uno strumento cieco costa piu' del
 * difetto che deve trovare.
 *
 * ! UNA RIGA PER CHIAMATA, tagliata a 200 caratteri e marcata con il PID. E'
 * un diario, non un flusso: chi ha dati da consegnare usa una pipe.
 * ============================================================================= */
int     log_seriale(const char *s);

/* =============================================================================
 * reboot — spegne, riavvia o ferma la macchina
 *
 * ! RENDE SOLO SE HA FALLITO. Se ha funzionato, questa chiamata non torna:
 * chi ci scrive dopo del codice deve trattarlo come un errore, non come il
 * caso normale.
 *
 * ! IL KERNEL SINCRONIZZA I DISCHI PRIMA, ed e' il motivo per cui questa
 * passa dal kernel invece di scrivere sulla porta dell'emulatore da ring 3:
 * spegnere senza svuotare le cache vuol dire perdere l'ultimo file scritto.
 * ============================================================================= */
#define EXOS_RB_POWEROFF  0     /* sincronizza, aspetta, spegne */
#define EXOS_RB_RESTART   1     /* sincronizza e riavvia */
#define EXOS_RB_HALT      2     /* sincronizza e ferma, senza spegnere */

int     reboot(int cosa);

/* =============================================================================
 * MEMORIA CONDIVISA FRA PROCESSI — le stesse pagine fisiche in due spazi
 *
 *     ShmZona z;
 *     strcpy(z.nome, "schermo");
 *     z.byte = 1228800;
 *     z.flag = SHM_CREA;              il primo la crea, gli altri mettono 0
 *     if (shm_apri(&z) == 0) {
 *         unsigned char *p = (unsigned char *)z.virt;
 *         ...
 *         shm_chiudi(p);
 *     }
 *
 * I messaggi IPC sono da 1536 byte: una finestra 640x480x32 sarebbero ~800
 * messaggi a fotogramma. Questa e' la strada per tutto cio' che e' piu' grande
 * di un messaggio.
 *
 * ! `byte` E' ANCHE UN CAMPO DI USCITA, ED E' LA COSA DA NON SBAGLIARE. Vale
 * come richiesta solo per chi CREA la zona; a chi si attacca viene reso quanto
 * la zona misura DAVVERO. Usare il valore che si e' chiesto invece di quello
 * che si e' ricevuto vuol dire due processi con due idee diverse della stessa
 * memoria: uno scrive dove l'altro non guarda, o legge oltre la fine.
 *
 * ! LA ZONA VIVE FINCHE' QUALCUNO LA TIENE APERTA. Non c'e' un shm_unlink: la
 * pagine tornano al sistema quando l'ultimo processo chiude o muore. Quindi
 * NON si puo' creare una zona, riempirla e uscire perche' qualcun altro la
 * trovi dopo — chi crea deve restare vivo finche' il secondo si e' attaccato.
 *
 * ! UN PROCESSO NON PUO' APRIRE DUE VOLTE LA STESSA ZONA: la seconda rende
 * -EEXIST. Una apri e una chiudi si corrispondono una a una, altrimenti chi
 * chiude una volta sola la lascerebbe aperta per sempre.
 *
 * Errori: -ENOENT (non c'e' e non hai chiesto SHM_CREA), -EEXIST (l'hai gia'
 * aperta tu), -ENOSPC (troppe zone nel sistema), -EMFILE (troppe per questo
 * processo), -ENOMEM (niente memoria, o piu' grande del massimo per zona),
 * -EINVAL (nome vuoto, troppo lungo o con caratteri di controllo).
 *
 * STRUTTURA DUPLICATA A MANO da kernel/include/syscall.h e ripetuta in
 * lib/libc.c, che non include questo file: TRE copie, tutte identiche.
 * ============================================================================= */
#define SHM_CREA    0x0001      /* creala se non c'e' (senza: solo attacco) */
/* (kernel 0.367) with SHM_CREA: -EEXIST if it is there already; and the mode
 * of a new zone (0 = 0600). Opening needs read and write; root passes. */
#define SHM_ESCL    0x0002
#define SHM_MODO(m) (((unsigned int)(m) & 0777u) << 16)

typedef struct {
    char         nome[16];  /* in:  come si chiama la zona */
    unsigned int byte;      /* in:  quanto grande la vuoi (solo se la crei)
                             * out: quanto e' grande DAVVERO */
    unsigned int flag;      /* in:  SHM_CREA, oppure 0 */
    unsigned int virt;      /* out: dove la vedi */
} ShmZona;

/* =============================================================================
 * RIMETTERE LO SCHERMO — la rete di sicurezza della grafica
 *
 * Se un server grafico muore con la scheda in modalita' grafica, il sistema e'
 * vivo — kernel, scheduler, seriale e tastiera funzionano — ma lo schermo
 * resta congelato su cio' che c'era: un comando digitato alla cieca viene
 * eseguito e non se ne vede l'effetto. Questa e' la chiamata che si digita
 * alla cieca, e /bin/testo e' il comando che la fa.
 *
 * Rimette il modo testo 80x25 programmando i registri VGA, senza passare dal
 * BIOS — che da modo protetto non e' raggiungibile. Ricarica anche il
 * carattere e la tavolozza, che una modalita' grafica sovrascrive: senza,
 * si otterrebbe uno schermo che risponde e non si legge.
 *
 * ! LA CONSOLE TORNA PULITA. Il testo che c'era prima non si conserva: era
 * disposto per una geometria diversa, e tenerlo darebbe righe mescolate.
 *
 * ! NON SERVE ESSERE UN DRIVER, apposta: serve proprio quando il processo
 * privilegiato e' morto, e una rete di sicurezza che si possa tirare solo dai
 * driver e' una rete che non c'e' nel momento in cui serve.
 *
 * Rende sempre 0. Il perche' per esteso, e il limite su hardware reale con
 * una VESA attiva, stanno in kernel/arch/x86/vga_modo3.c.
 * ============================================================================= */
int     modo_testo(void);

int     shm_apri(ShmZona *z);
int     shm_chiudi(void *p);

/* POSIX shared memory on top of the zones, libc.a only (@SHM-OPEN, 29
 * September 2026): shm_open gives a descriptor, ftruncate CREATES the zone
 * (on EX-OS a zone is born with its size), mmap on the descriptor returns
 * it. What differs from POSIX — O_EXCL is checked before attaching, a zone cannot grow,
 * MAP_PRIVATE is shared, shm_unlink only says 0, a process opens a name
 * once — is written in lib/libc.c. ftruncate works only on these
 * descriptors: files have truncate(path). */
int     shm_open(const char *nome, int flag, mode_t modo);
int     shm_unlink(const char *nome);
/* (0.358, voce 115) shm_open(SHM_ANON) and memfd_create give memory that is
 * a KERNEL descriptor (FD_SHM): it grows with ftruncate, maps MAP_SHARED with
 * mmap, and goes to another process with fork, spawn or SCM_RIGHTS, the same
 * memory there. MAP_PRIVATE of it is EINVAL. memfd_create: MFD_CLOEXEC and,
 * since kernel 0.396, MFD_ALLOW_SEALING (fcntl F_ADD_SEALS, F_GET_SEALS). */
#define MFD_CLOEXEC        0x0001u
#define MFD_ALLOW_SEALING  0x0002u
int     memfd_create(const char *nome, unsigned int flag);
int     ftruncate(int fd, off_t lung) EXOS_LFS(ftruncate);
int     ftruncate64(int fd, off64_t lung);

/* dlopen & c., libc.a only. Since 14 October 2026 ordinary ELF shared
 * objects (gcc -fPIC, ld -shared) are loaded by lib/libc_dl.c: DT_NEEDED,
 * every relocation of a PIC library, constructors, __thread variables
 * (general-dynamic), dlclose that unmaps, dladdr on library addresses. A
 * name without '/' is looked for in $LD_LIBRARY_PATH, DT_RUNPATH ($ORIGIN),
 * /lib, /exos/lib, /exwin/lib and the same under /cdrom. A library finds the
 * libc in the program through the libc's own table (lib/libc_esportati.h);
 * dlsym(RTLD_DEFAULT) searches it too. The EX-OS libraries are shared
 * objects as well since 19 November 2026 (voce 105, lib/include/exlib.h). */
#define RTLD_LAZY       0x0001
#define RTLD_NOW        0x0002
#define RTLD_NOLOAD     0x0004
#define RTLD_GLOBAL     0x0100
#define RTLD_LOCAL      0x0000
#define RTLD_NODELETE   0x1000
#define RTLD_DEFAULT    ((void *)0)
#define RTLD_NEXT       ((void *)-1)

typedef struct {
    const char *dli_fname;
    void       *dli_fbase;
    const char *dli_sname;
    void       *dli_saddr;
} Dl_info;

void   *dlopen(const char *nome, int flag);
void   *dlsym(void *h, const char *nome);
int     dlclose(void *h);
char   *dlerror(void);
int     dladdr(const void *indirizzo, Dl_info *info);

/* -----------------------------------------------------------------------------
 * interrompi() — «smettila», detto a un altro processo
 *
 * Rende 0, oppure -ESRCH (non c'e'), -EPERM (non e' tuo, o e' init), -EINVAL
 * (sei tu: per uscire c'e' exit).
 *
 * ! IL BERSAGLIO ESCE, NON RICEVE NIENTE. Non e' un segnale: non c'e' gestore,
 * non c'e' maschera, non si puo' ignorare — e il codice di uscita e' 130, come
 * una shell Unix riporta un Ctrl+C. Un programma non puo' quindi «pulire prima
 * di andarsene»: quello che ha aperto lo chiude il kernel.
 * --------------------------------------------------------------------------- */
int     interrompi(int pid);

/* -----------------------------------------------------------------------------
 * Pseudo-terminali — una pipe CON una disciplina di linea attaccata
 *
 *     int fd[2];
 *     pty_apri(fd);                  // fd[0] master, fd[1] slave
 *     SpawnRedir r[3] = { {0,0,NULL,fd[1]}, {1,0,NULL,fd[1]}, {2,0,NULL,fd[1]} };
 *     spawn_ex("/bin/sh", argv, environ, r, 3);
 *     close(fd[1]);                  // ! come con le pipe: si chiude il capo dato
 *
 * ! CHI SCRIVE NEL MASTER STA BATTENDO TASTI, non stampando: quei byte passano
 * dalla disciplina, che li accumula in una riga, li fa vedere (l'eco esce dal
 * master, da leggere e disegnare) e li consegna allo slave solo all'Invio.
 * Backspace cancella, Ctrl+C interrompe chi e' in primo piano, Ctrl+D a riga
 * vuota e' la fine dei dati.
 *
 * ! IL PRIMO PIANO SI DICHIARA, e finche' nessuno lo fa Ctrl+C non interrompe
 * nessuno: e' voluto. Il pty potrebbe prendersela con «l'ultimo che ha letto»,
 * che pero' e' quasi sempre la shell — cioe' la sessione invece del programma.
 *
 * Le costanti PTY_* stanno qui sotto e valgono anche per il kernel.
 * --------------------------------------------------------------------------- */
#define PTY_CANONICO    0x0001
#define PTY_ECO         0x0002

#define PTY_CTL_FG              1   /* arg = pid che Ctrl+C deve interrompere */
#define PTY_CTL_MODO            2   /* arg = PTY_CANONICO | PTY_ECO           */
#define PTY_CTL_MISURA          3   /* arg = (righe << 16) | colonne          */
#define PTY_CTL_LEGGI_MISURA    4   /* rende (righe << 16) | colonne          */

int     pty_apri(int fd[2]);
int     pty_ctl(int fd, unsigned int cmd, unsigned int arg);

/* =============================================================================
 * ASPETTARE PIU' SORGENTI INSIEME — poll() e select()
 *
 *     struct pollfd v[3];
 *     v[0].fd = FD_IPC;      v[0].events = POLLIN;   // la mailbox
 *     v[1].fd = fd_client;   v[1].events = POLLIN;   // una pipe
 *     v[2].fd = 0;           v[2].events = POLLIN;   // la tastiera
 *
 *     int n = poll(v, 3, 100);        // -1 = per sempre, 0 = solo un'occhiata
 *     if (n > 0 && (v[0].revents & POLLIN)) ipc_recv(...);
 *
 * Senza questo un programma che debba badare a piu' cose puo' aspettarne UNA
 * sola e interrogare le altre a giro: e' attesa attiva, funziona e brucia la
 * CPU. Un server a finestre aspetta tastiera, mouse e N client, e non puo'
 * scegliere quale.
 *
 * ! LA MAILBOX IPC SI NOMINA CON FD_IPC, e non e' un descrittore vero: non si
 * apre, non si chiude, non si eredita, non si duplica. Ha un numero — 32,
 * cioe' il primo che un descrittore vero non puo' avere — perche' i valori
 * NEGATIVI mantengono il significato POSIX di «salta questa voce», che e'
 * come si smette di badare a un client senza rifare l'elenco.
 *
 * Su questo sistema meta' degli eventi arriva li' dentro: driver, servizi e
 * notifiche di IRQ. Un poll che sapesse guardare solo i file lascerebbe fuori
 * proprio le sorgenti per cui serve.
 *
 * ! I FILE NORMALI SONO SEMPRE PRONTI, come dice POSIX: una read su un file
 * non blocca mai, al piu' arriva alla fine. Aspettare su un file vorrebbe
 * dire aspettare per sempre qualcosa che e' gia' successo.
 *
 * ! POLLERR, POLLHUP e POLLNVAL ARRIVANO ANCHE SE NON SI CHIEDONO. Sono
 * condizioni, non desideri: chi aspetta POLLOUT su una pipe i cui lettori
 * sono spariti deve saperlo, o scriverebbe per sempre nel vuoto.
 *
 * Rende quante voci hanno `revents` non nullo, 0 se la scadenza e' passata
 * senza che succedesse niente, o un valore negativo (-EINVAL se le voci sono
 * piu' dei descrittori che il programma puo' avere, -EFAULT se l'elenco non
 * e' leggibile).
 *
 * Fino al kernel 0.281 poll_kernel prendeva al piu' POLL_MAX (16) voci; dal
 * 0.282 le prime 16 stanno sulla pila del kernel e le altre in memoria presa
 * per la chiamata: il tetto e' RLIMIT_NOFILE, come su Linux.
 *
 * select() c'e' per i programmi che la usano gia', ed e' scritta SOPRA poll()
 * dentro la libc: nel kernel l'attesa su piu' sorgenti e' una sola, perche'
 * scriverla due volte vuol dire sbagliarla due volte. Le sue maschere non
 * possono nominare FD_IPC (= MAX_FD, 128), che non e' un descrittore vero.
 *
 * STRUTTURA DUPLICATA A MANO da kernel/include/syscall.h e ripetuta in
 * lib/libc.c, che non include questo file: TRE copie, tutte identiche.
 * ============================================================================= */
#define FD_IPC          128     /* la mailbox IPC come sorgente di poll(); = MAX_FD dal kernel 0.232 */
#define POLL_MAX        16      /* voci copiate sulla pila del kernel; oltre, kmalloc (0.282) */

#define POLLIN      0x0001      /* c'e' qualcosa da leggere */
#define POLLPRI     0x0002      /* dati urgenti: non ce ne sono mai, il nome serve (NSPR) */
#define POLLOUT     0x0004      /* si puo' scrivere senza bloccare */
#define POLLERR     0x0008      /* errore: solo in uscita */
#define POLLHUP     0x0010      /* l'altro capo se n'e' andato: solo in uscita */
#define POLLNVAL    0x0020      /* descrittore non valido: solo in uscita */
/* The XPG names (MariaDB's vio). Normal data is the only data there is, so
 * RDNORM/WRNORM are IN/OUT themselves; the "band" ones are never reported. */
#define POLLRDNORM  POLLIN
#define POLLWRNORM  POLLOUT
#define POLLRDBAND  0x0080
#define POLLWRBAND  0x0200

struct pollfd {
    int   fd;
    short events;       /* in:  cosa aspetto */
    short revents;      /* out: cosa e' successo */
};

/* nfds_t (18/11/2026, Qt): the type POSIX gives the count, the same width */
typedef unsigned int nfds_t;
int     poll(struct pollfd *fds, nfds_t nfds, int timeout);
/* ppoll (kernel 0.373, Qt): a timespec, and the signal mask of the wait set
 * and put back atomically (as sigsuspend); NULL mask = poll. */
int     ppoll(struct pollfd *fds, nfds_t nfds, const struct timespec *t,
              const sigset_t *maschera);

/* fd_set: one bit per descriptor, FD_SETSIZE of them (25 October 2026, the
 * openssl program's s_client). Since kernel 0.281 files, pipes and sockets
 * share one numbering, the lowest free first, so the first 2048 descriptors
 * of a program fit whatever they are; a program with more uses poll() or
 * epoll, or passes select() a bigger array of words (accepted up to the
 * program's limit, as on Linux). Until 0.280 sockets started at 1024. Until 25 October it was
 * one 32-bit word. select() reads and writes only the words
 * below nfds, so a program built with the old one-word fd_set (nfds <= 32)
 * still works with the new libc.so. Definition repeated in lib/libc.c. */
#define FD_SETSIZE  2048
typedef struct { unsigned int bit[FD_SETSIZE / 32]; } fd_set;
#define FD_ZERO(s)      ((void)__builtin_memset((s), 0, sizeof(fd_set)))
#define FD_SET(f, s)    ((s)->bit[(unsigned int)(f) / 32u] |=  (1u << ((unsigned int)(f) % 32u)))
#define FD_CLR(f, s)    ((s)->bit[(unsigned int)(f) / 32u] &= ~(1u << ((unsigned int)(f) % 32u)))
#define FD_ISSET(f, s)  (((s)->bit[(unsigned int)(f) / 32u] >> ((unsigned int)(f) % 32u)) & 1u)

int     select(int nfds, fd_set *leggere, fd_set *scrivere, fd_set *eccezioni,
               struct timeval *scadenza);

/* =============================================================================
 * Byte imprevedibili
 *
 * getentropy() riempie TUTTO il buffer o fallisce (0 / -1, firma OpenBSD);
 * getrandom() ritorna quanti byte ha scritto (firma Linux).
 *
 * ! ENTRAMBE POSSONO FALLIRE CON EAGAIN, e non e' un caso da ignorare:
 * significa che il sistema non ha ancora raccolto abbastanza
 * imprevedibilita'. La risposta giusta e' dirlo a chi usa il programma e
 * chiedergli di battere qualcosa sulla tastiera — non riprovare in ciclo
 * stretto, che non aggiunge entropia, e tanto meno proseguire con quello
 * che c'e'.
 *
 * Il perche' per esteso sta in kernel/arch/x86/entropia.c: il kernel
 * raccoglie entropia e non genera numeri casuali.
 * ============================================================================= */
int     getentropy(void *buf, size_t len);
ssize_t getrandom(void *buf, size_t len, unsigned int flags);

/* arc4random: byte casuali che non finiscono mai (solo libc.a). ChaCha20
 * seminato UNA volta da getentropy() e poi rimescolato ogni 1,6 MB; non
 * fallisce: al primo uso, se il kernel non ha ancora entropia, aspetta
 * (fino a un minuto, poi abort). E' la strada per chi chiede spesso —
 * getentropy() chiamata di continuo risponde EAGAIN. */
__UINT32_TYPE__ arc4random(void);
void     arc4random_buf(void *buf, size_t n);
__UINT32_TYPE__ arc4random_uniform(__UINT32_TYPE__ limite);

/* Richiede accesso a un range di porte I/O [base, base+count).
 * Sovrascrive un'eventuale bind precedente. Ritorna 0 su successo.
 *
 * ! SOLO PER I DRIVER, come dma_alloc e mmio_map: l'eseguibile dev'essere
 * stato caricato da un file <qualcosa>.drv, altrimenti -EPERM. Una porta I/O e'
 * pericolosa quanto un registro mappato in memoria — con 0xCF8 si
 * riprogrammano le BAR di qualunque dispositivo PCI — quindi passa dallo
 * stesso varco. Fino al 13 agosto 2026 la poteva chiamare chiunque. */
int     ioport_bind(unsigned int base, unsigned int count);

/* ! ONE CARD, ONE DRIVER (kernel 0.374): the ports of a card belong to the
 * first program that binds them, a second one gets -EBUSY (EBUSY). Both may
 * have them if both add IOPORT_CONDIVISA to the count - the video drivers,
 * dpms and sonda, which look at the same card on purpose. PCI configuration
 * (0xCF8), VGA, keyboard controller, CMOS and ISA DMA are always common. */
#define IOPORT_CONDIVISA 0x80000000u

/* Legge/scrive un byte su una porta nel proprio range. Ritorna -EPERM
 * se la porta non è stata dichiarata con ioport_bind(). */
int     ioport_in(unsigned int port);
int     ioport_out(unsigned int port, unsigned int value);

/* -----------------------------------------------------------------------------
 * Accessi a 16 e 32 bit
 *
 * Non sono una comodità: il registro CONFIG_ADDRESS del bus PCI (0xCF8)
 * DEVE essere scritto con un singolo accesso a 32 bit, altrimenti il
 * ponte non lo interpreta come ciclo di configurazione — e siccome
 * 0xCF9 è il registro di reset di molti chipset, scriverlo a byte tende
 * a riavviare la macchina. La porta dati di una NE2000 vuole i 16 bit.
 *
 * ! ioport_in32 NON restituisce il valore letto. Una configurazione PCI
 * che vale 0xFFFFFFFF significa «nessun dispositivo», ed è un risultato
 * normale: come int sarebbe -1, cioè indistinguibile da un errore. Il
 * valore esce quindi dal puntatore, e il ritorno dice solo se è andata:
 *
 *     unsigned int v;
 *     if (ioport_in32(0xCFC, &v) == 0) usa(v);
 *
 * ioport_in16 non ha il problema (0..65535 sta nei positivi) e
 * restituisce il valore direttamente.
 *
 * Dal kernel 0.381 la porta puo' essere disallineata: la porta dati
 * dell'interfaccia Bochs (0x1CF) si usa a parole, il registro dei valori
 * della SVGA II di VMware e VirtualBox (BAR0 + 1) a 32 bit. La
 * configurazione PCI (0xCF8/0xCFC) resta di pci.drv, che la usa allineata.
 * --------------------------------------------------------------------------- */
int     ioport_in16(unsigned int port);
int     ioport_out16(unsigned int port, unsigned int value);
int     ioport_in32(unsigned int port, unsigned int *out);
int     ioport_out32(unsigned int port, unsigned int value);
/* ioport_diretto(1): the windows of ioport_bind open to `in` and `out`
 * straight from ring 3 while this process runs (kernel 0.324, the TSS's I/O
 * bitmap): no system call and no kernel lock per byte, for loops timed to
 * the microsecond. 0 = back to the system calls. Only for a driver with at
 * least one window; -ENOSYS on a kernel before 0.324. A port outside the
 * windows ends in a protection fault, as it should. */
int     ioport_diretto(int acceso);

/* =============================================================================
 * Configurazione e identità del sistema
 * ============================================================================= */

/* Legge un'opzione di /boot/kernel.cfg: sia le variabili di [env]
 * (PATH, HOME, TERM, OSNAME, ...) sia le opzioni scalari fuori da [env]
 * come 'verboseboot'. Copia il valore in buf.
 * Ritorna la lunghezza del valore (>=0), <0 se assente o buffer piccolo.
 *
 * Non si chiama getenv() di proposito: la firma è diversa da quella
 * standard (nessun puntatore a memoria statica del sistema, il chiamante
 * fornisce il buffer) e un nome identico con semantica diversa sarebbe
 * una trappola. */
int     getconf(const char *key, char *buf, size_t size);

/* Copia l'identità del sistema — nome, copyright, licenza, versione — dalla
 * variabile globale del kernel (g_os_version). Ritorna la lunghezza, <0
 * se il buffer è troppo piccolo (nessuna copia parziale). */
int     osversion(char *buf, size_t size);
/* ! sync() IS DECLARED HERE ONLY FOR EX-OS'S OWN PROGRAMS: libc.h is included
 * by every header, and third-party code has its own functions with that name
 * (libaom and libvpx have a static sync() in their thread pools, and Firefox
 * did not build on 3 November 2026). As with glibc, sync comes from
 * <unistd.h>. */
#ifndef EXOS_SOLO_POSIX
void    sync(void);
#endif

/* Comodità: 1 se il boot verboso è attivo, 0 se il sistema deve restare
 * silenzioso. In caso di errore di lettura ritorna 1 — un programma muto
 * per un problema di configurazione è indistinguibile da uno bloccato. */
int     verboseboot(void);

/* ! L'extern "C" NON SI CHIUDE PIU' QUI (1 ottobre 2026): le sezioni che
 * seguono (SHA-256, socket, DNS) sono arrivate dopo e restavano fuori, e dal
 * C++ ntohl, setsockopt, getaddrinfo... uscivano con nomi decorati che la
 * libc non ha. Si chiude in fondo al file. */


/* =============================================================================
 * SHA-256 — vedi il commento in lib/libc.c prima di usarla per le password
 * ============================================================================= */
#ifndef EXOS_SOLO_POSIX   /* nomi comuni: vedi EXOS_SOLO_POSIX sopra (NSS ha il suo sha256) */
void sha256(const void *dati, size_t len, unsigned char out[32]);
void sha256_esa(const void *dati, size_t len, char out[65]);

/* =============================================================================
 * LA STESSA IMPRONTA, A PEZZI — per cio' che non sta in memoria
 *
 * ! SERVE DA QUANDO UN FILE PUO' ESSERE PIU' GRANDE DELLA MEMORIA. sha256()
 * vuole il messaggio intero in un buffer, e per un file di configurazione va
 * benissimo; `netupdate` pero' deve verificare cc1plus, che fa trentasette
 * megabyte, e quel file non si tiene in RAM su una macchina che ne ha
 * trentadue: arriva dalla rete a pezzi e va sul disco a pezzi, e l'impronta si
 * costruisce mentre passa.
 *
 *     Sha256 s;  unsigned char d[32];
 *     sha256_avvia(&s);
 *     ... sha256_dai(&s, pezzo, quanti); ...      quante volte si vuole
 *     sha256_fine(&s, d);
 *
 * ! LO STATO E' DI CHI CHIAMA, non una variabile di libreria: due impronte in
 * corso insieme — il file che si scarica e l'archivio che lo contiene — non si
 * devono disturbare.
 *
 * ! E sha256() ADESSO E' SCRITTA SOPRA QUESTE: era duplicata al proprio
 * interno, con il giro di compressione copiato due volte per via del blocco di
 * coda. Due copie dello stesso conto sono due posti dove sbagliarlo.
 * ========================================================================== */
typedef struct {
    unsigned int       h[8];       /* lo stato, otto parole                  */
    unsigned char      resto[64];  /* il blocco incompleto                   */
    unsigned int       n_resto;    /* quanti byte ci sono dentro             */
    unsigned long long bit;        /* quanti BIT in tutto: va nella coda     */
} Sha256;

void sha256_avvia(Sha256 *s);
void sha256_dai(Sha256 *s, const void *dati, size_t len);
void sha256_fine(Sha256 *s, unsigned char out[32]);
void sha256_fine_esa(Sha256 *s, char out[65]);
#endif /* !EXOS_SOLO_POSIX */

/* =============================================================================
 * I SOCKET BSD (@SOCKET-BSD, 29 settembre 2026) — <sys/socket.h>,
 * <netinet/in.h>, <netinet/tcp.h>, <arpa/inet.h>, <netdb.h> sono facciate su
 * questa sezione.
 *
 * ! SONO DELLA LIBC, NON DEL KERNEL. Lo stack IP e' un processo (ip.drv) e la
 * libc gli parla per IPC (drivers/net/ip_proto.h). ! THE NUMBER IS THE
 * KERNEL'S (0.281, 27 October 2026): the lowest free descriptor, among files
 * and pipes, as many as RLIMIT_NOFILE allows (fdmax in kernel.cfg, or from the
 * RAM; setrlimit). Until 0.280 sockets were numbered from 1024 (PRESA_BASE)
 * and a program held 1024 at most. read, write, close, fcntl, ioctl, fstat,
 * poll, select and epoll recognise them.
 *
 * ! I NUMERI SONO QUELLI DI LINUX (famiglie, tipi, opzioni, flag), come gli
 * errno di questa libc: il codice di terzi — e il crate libc di Rust — li
 * conosce gia'.
 *
 * ! COSA NON C'E', detto qui e non scoperto:
 *   - IPv6 e AF_UNIX: socket() risponde EAFNOSUPPORT;
 *   - (until ip.drv 0.017 shutdown(SHUT_WR) did not send the FIN; since
 *     0.018 it does, and reading goes on until the other side closes);
 *   - connect() non bloccante si completa comunque prima di tornare (POSIX lo
 *     permette: rende 0 invece di EINPROGRESS);
 *   - UDP: un datagramma che arriva mentre nessun filo del programma lo sta
 *     aspettando lo stack lo scarta (drivers/net/ip_proto.h, UDP);
 *   - dup e fcntl(F_DUPFD) di un socket ci sono dalla voce 35 (18/11/2026):
 *     il socket si chiude con l'ultimo descrittore; il numero nuovo lo da'
 *     il kernel (F_DUPFD non garantisce >= arg) e FD_CLOEXEC e' in comune.
 *     dup2 di un socket resta EOPNOTSUPP;
 *   - i descrittori non passano ai figli.
 * ============================================================================= */
typedef unsigned int    socklen_t;
typedef unsigned short  sa_family_t;
typedef unsigned short  in_port_t;
typedef unsigned int    in_addr_t;

#define AF_UNSPEC       0
#define AF_UNIX         1
#define AF_LOCAL        AF_UNIX
#define AF_INET         2
#define AF_IPX          4       /* the name only (LibreOffice's sal): no socket of it */
#define AF_INET6        10
/* (0.373) the family of getifaddrs' hardware entries (<netpacket/packet.h>);
 * no socket of it can be opened */
#define AF_PACKET       17
/* (D20c) NETLINK_ROUTE sockets, the libc's: see NETLINK in lib/libc.c and
 * <linux/netlink.h>, <linux/rtnetlink.h> */
#define AF_NETLINK      16
#define PF_NETLINK      AF_NETLINK
#define SOL_NETLINK     270
#define PF_UNSPEC       AF_UNSPEC
#define PF_UNIX         AF_UNIX
#define PF_LOCAL        AF_UNIX
#define PF_INET         AF_INET
#define PF_INET6        AF_INET6
#define PF_IPX          AF_IPX

#define SOCK_STREAM     1
#define SOCK_DGRAM      2
#define SOCK_RAW        3
#define SOCK_RDM        4
#define SOCK_SEQPACKET  5
#define SOCK_NONBLOCK   04000
#define SOCK_CLOEXEC    02000000

#define IPPROTO_IP      0
#define IPPROTO_ICMP    1
#define IPPROTO_TCP     6
#define IPPROTO_UDP     17
#define IPPROTO_IPV6    41

#define SOL_SOCKET      1
#define SO_DEBUG        1       /* accepted and ignored (APR names it) */
#define SO_REUSEADDR    2
#define SO_TYPE         3
#define SO_ERROR        4
#define SO_DONTROUTE    5       /* accepted, as the others: one network, nothing to route */
#define SO_BROADCAST    6
#define SO_SNDBUF       7
#define SO_RCVBUF       8
#define SO_KEEPALIVE    9
#define SO_OOBINLINE    10      /* accettata e ignorata: EX-OS non ha dati urgenti */
#define SO_ACCEPTCONN   30
#define SO_PROTOCOL     38
#define SO_DOMAIN       39
#define SO_LINGER       13
#define SO_REUSEPORT    15
#define SO_RCVTIMEO     20
#define SO_SNDTIMEO     21
#define SOMAXCONN       128

#define TCP_NODELAY     1
#define TCP_MAXSEG      2       /* il nome per socket2 (Firefox); lo stack non lo regola */
#define TCP_MAXSEG      2
#define TCP_KEEPIDLE    4
#define TCP_KEEPINTVL   5
#define TCP_KEEPCNT     6
#define IP_TOS          1
#define IP_TTL          2
#define IP_TOS          1       /* il nome per socket2 (Firefox); lo stack non lo usa */
#define IP_RECVTOS      13      /* idem, per quinn-udp */
/* Il multicast non c'e' (lo stack non lo fa): le opzioni esistono col numero di
 * Linux perche' il codice di terzi le nomina, e setsockopt le accetta senza
 * effetto — vedi la sezione dei socket in lib/libc.c. */
#define IP_MULTICAST_IF    32
#define IP_MULTICAST_TTL   33
#define IP_MULTICAST_LOOP  34
#define IP_ADD_MEMBERSHIP  35
#define IP_DROP_MEMBERSHIP 36
#define IPV6_V6ONLY     26
/* The IPv6 ones, same rule (18/11/2026, Qt's socket engine): Linux numbers,
 * accepted at level IPPROTO_IPV6 and changing nothing. */
#define IPV6_UNICAST_HOPS   16
#define IPV6_MULTICAST_IF   17
#define IPV6_MULTICAST_HOPS 18
#define IPV6_MULTICAST_LOOP 19
#define IPV6_JOIN_GROUP     20
#define IPV6_LEAVE_GROUP    21
#define IPV6_ADD_MEMBERSHIP IPV6_JOIN_GROUP
#define IPV6_DROP_MEMBERSHIP IPV6_LEAVE_GROUP
#define IPV6_RECVPKTINFO    49
#define IPV6_PKTINFO        50
#define IPV6_RECVHOPLIMIT   51
#define IPV6_HOPLIMIT       52
#define IPV6_RECVTCLASS     66
#define IPV6_TCLASS         67

#define MSG_OOB         0x1
#define MSG_PEEK        0x2
#define MSG_DONTWAIT    0x40
#define MSG_WAITALL     0x100
#define MSG_NOSIGNAL    0x4000
#define MSG_CMSG_CLOEXEC 0x40000000 /* what arrives by SCM_RIGHTS has FD_CLOEXEC */
/* Nomi di Linux che il codice di terzi scrive (rustix): lo stack di EX-OS non
 * li guarda. */
#define MSG_DONTROUTE   0x4
#define MSG_CTRUNC      0x8
#define MSG_TRUNC       0x20
#define MSG_EOR         0x80
#define MSG_MORE        0x8000

#define SHUT_RD         0
#define SHUT_WR         1
#define SHUT_RDWR       2

#define FIONREAD        0x541B
#define FIONBIO         0x5421
#define SIOCATMARK      0x8905  /* always 0: no urgent data (APR) */

#define INADDR_ANY       ((in_addr_t)0x00000000)
#define INADDR_BROADCAST ((in_addr_t)0xFFFFFFFF)
#define INADDR_NONE      ((in_addr_t)0xFFFFFFFF)
#define INADDR_LOOPBACK  ((in_addr_t)0x7F000001)   /* ordine dell'host */
/* the ports only root may bind (ip.drv), and where the free ones start:
 * <netinet/in.h> of glibc (vsftpd, voce 189) */
#define IPPORT_RESERVED     1024
#define IPPORT_USERRESERVED 5000
/* the old classes of IPv4 addresses, as glibc's <netinet/in.h> (sal) */
#define IN_CLASSA(a)        ((((in_addr_t)(a)) & 0x80000000) == 0)
#define IN_CLASSA_NET       0xff000000
#define IN_CLASSA_NSHIFT    24
#define IN_CLASSA_HOST      (0xffffffff & ~IN_CLASSA_NET)
#define IN_CLASSA_MAX       128
#define IN_CLASSB(a)        ((((in_addr_t)(a)) & 0xc0000000) == 0x80000000)
#define IN_CLASSB_NET       0xffff0000
#define IN_CLASSB_NSHIFT    16
#define IN_CLASSB_HOST      (0xffffffff & ~IN_CLASSB_NET)
#define IN_CLASSB_MAX       65536
#define IN_CLASSC(a)        ((((in_addr_t)(a)) & 0xe0000000) == 0xc0000000)
#define IN_CLASSC_NET       0xffffff00
#define IN_CLASSC_NSHIFT    8
#define IN_CLASSC_HOST      (0xffffffff & ~IN_CLASSC_NET)
#define IN_CLASSD(a)        ((((in_addr_t)(a)) & 0xf0000000) == 0xe0000000)
#define IN_MULTICAST(a)     IN_CLASSD(a)
#define IN_EXPERIMENTAL(a)  ((((in_addr_t)(a)) & 0xe0000000) == 0xe0000000)
#define IN_BADCLASS(a)      ((((in_addr_t)(a)) & 0xf0000000) == 0xf0000000)
#define IN_LOOPBACKNET      127
#define INET_ADDRSTRLEN  16
#define INET6_ADDRSTRLEN 46

struct sockaddr {
    sa_family_t sa_family;
    char        sa_data[14];
};

struct sockaddr_storage {
    sa_family_t   ss_family;
    unsigned char __ss_pad[126];
};

struct in_addr { in_addr_t s_addr; };           /* ordine di rete */

struct sockaddr_in {
    sa_family_t    sin_family;
    in_port_t      sin_port;                    /* ordine di rete */
    struct in_addr sin_addr;
    unsigned char  sin_zero[8];
};

/* glibc's shape: bytes, 16-bit and 32-bit words (libcups, D58, reads
 * s6_addr32), so 4-byte aligned as there; only ported code uses it */
struct in6_addr {
    union {
        unsigned char  __u6_addr8[16];
        unsigned short __u6_addr16[8];
        unsigned int   __u6_addr32[4];
    } __in6_u;
};
#define s6_addr   __in6_u.__u6_addr8
#define s6_addr16 __in6_u.__u6_addr16
#define s6_addr32 __in6_u.__u6_addr32

/* The address tests of RFC 3493 (MariaDB's vio normalizes ::ffff:a.b.c.d to
 * a.b.c.d). Byte by byte: they hold for any alignment and byte order. */
#define EXOS_IN6_ZERI(a, n) \
    (__builtin_memcmp((a)->s6_addr, "\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", (n)) == 0)
#define IN6_IS_ADDR_UNSPECIFIED(a) EXOS_IN6_ZERI(a, 16)
#define IN6_IS_ADDR_LOOPBACK(a) \
    (EXOS_IN6_ZERI(a, 15) && (a)->s6_addr[15] == 1)
#define IN6_IS_ADDR_V4MAPPED(a) \
    (EXOS_IN6_ZERI(a, 10) && (a)->s6_addr[10] == 0xff && (a)->s6_addr[11] == 0xff)
#define IN6_IS_ADDR_V4COMPAT(a) \
    (EXOS_IN6_ZERI(a, 12) && !EXOS_IN6_ZERI(a, 16) && \
     !IN6_IS_ADDR_LOOPBACK(a))
#define IN6_IS_ADDR_MULTICAST(a) ((a)->s6_addr[0] == 0xff)
#define IN6_IS_ADDR_LINKLOCAL(a) \
    ((a)->s6_addr[0] == 0xfe && ((a)->s6_addr[1] & 0xc0) == 0x80)
#define IN6_IS_ADDR_SITELOCAL(a) \
    ((a)->s6_addr[0] == 0xfe && ((a)->s6_addr[1] & 0xc0) == 0xc0)
/* the multicast scopes of RFC 3493 (GIO's GInetAddress, voce 160) */
#define EXOS_IN6_MC_AMBITO(a, s) (IN6_IS_ADDR_MULTICAST(a) && ((a)->s6_addr[1] & 0xf) == (s))
#define IN6_IS_ADDR_MC_NODELOCAL(a) EXOS_IN6_MC_AMBITO(a, 0x1)
#define IN6_IS_ADDR_MC_LINKLOCAL(a) EXOS_IN6_MC_AMBITO(a, 0x2)
#define IN6_IS_ADDR_MC_SITELOCAL(a) EXOS_IN6_MC_AMBITO(a, 0x5)
#define IN6_IS_ADDR_MC_ORGLOCAL(a)  EXOS_IN6_MC_AMBITO(a, 0x8)
#define IN6_IS_ADDR_MC_GLOBAL(a)    EXOS_IN6_MC_AMBITO(a, 0xe)
#define IN6ADDR_ANY_INIT      { { { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 } } }
#define IN6ADDR_LOOPBACK_INIT { { { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1 } } }
extern const struct in6_addr in6addr_any;       /* ::  (lib/libc_glib.c, libc.a only) */
extern const struct in6_addr in6addr_loopback;  /* ::1 */

struct sockaddr_in6 {
    sa_family_t     sin6_family;
    in_port_t       sin6_port;
    unsigned int    sin6_flowinfo;
    struct in6_addr sin6_addr;
    unsigned int    sin6_scope_id;
};

struct sockaddr_un {
    sa_family_t sun_family;
    char        sun_path[108];
};

struct linger { int l_onoff; int l_linger; };

struct ip_mreq {
    struct in_addr imr_multiaddr;
    struct in_addr imr_interface;
};

struct ipv6_mreq {                      /* (18/11/2026, Qt) */
    struct in6_addr ipv6mr_multiaddr;
    unsigned int    ipv6mr_interface;
};

struct in6_pktinfo {                    /* IPV6_PKTINFO's ancillary data */
    struct in6_addr ipi6_addr;
    unsigned int    ipi6_ifindex;
};

struct iovec { void *iov_base; size_t iov_len; };

struct msghdr {
    void         *msg_name;
    socklen_t     msg_namelen;
    struct iovec *msg_iov;
    int           msg_iovlen;
    void         *msg_control;
    socklen_t     msg_controllen;
    int           msg_flags;
};

#ifndef EXOS_SOLO_POSIX    /* third-party code: from <sys/socket.h>, see the end */
int     socket(int dominio, int tipo, int protocollo);
int     socketpair(int dominio, int tipo, int protocollo, int sv[2]);
int     bind(int fd, const struct sockaddr *a, socklen_t len);
int     listen(int fd, int coda);
int     accept(int fd, struct sockaddr *a, socklen_t *len);
int     accept4(int fd, struct sockaddr *a, socklen_t *len, int flag);
int     connect(int fd, const struct sockaddr *a, socklen_t len);
ssize_t send(int fd, const void *buf, size_t n, int flag);
ssize_t recv(int fd, void *buf, size_t n, int flag);
ssize_t sendto(int fd, const void *buf, size_t n, int flag,
               const struct sockaddr *a, socklen_t len);
ssize_t recvfrom(int fd, void *buf, size_t n, int flag,
                 struct sockaddr *a, socklen_t *len);
#endif
/* I dati di controllo (cmsg), con le macro di Linux. Dalla 0.358 (voce 115)
 * socketpair(AF_UNIX, SOCK_STREAM) da' due capi del kernel, e sendmsg/recvmsg
 * su un capo portano i descrittori di SCM_RIGHTS insieme ai byte; sui socket
 * di rete msg_control non si guarda. */
struct cmsghdr {
    socklen_t cmsg_len;
    int       cmsg_level;
    int       cmsg_type;
};
#define SCM_RIGHTS         1
#define CMSG_ALIGN(len)    (((len) + sizeof(size_t) - 1) & ~(sizeof(size_t) - 1))
#define CMSG_DATA(c)       ((unsigned char *)((struct cmsghdr *)(c) + 1))
#define CMSG_SPACE(len)    (CMSG_ALIGN(len) + CMSG_ALIGN(sizeof(struct cmsghdr)))
#define CMSG_LEN(len)      (CMSG_ALIGN(sizeof(struct cmsghdr)) + (len))
#define CMSG_FIRSTHDR(m)   ((size_t)(m)->msg_controllen >= sizeof(struct cmsghdr) \
                            ? (struct cmsghdr *)(m)->msg_control : (struct cmsghdr *)0)
static __inline__ struct cmsghdr *__exos_cmsg_nxthdr(struct msghdr *m, struct cmsghdr *c)
{
    unsigned char *prossimo = (unsigned char *)c + CMSG_ALIGN(c->cmsg_len);
    unsigned char *fine = (unsigned char *)m->msg_control + m->msg_controllen;

    if (c->cmsg_len < sizeof(struct cmsghdr) ||
        prossimo + sizeof(struct cmsghdr) > fine)
        return (struct cmsghdr *)0;
    return (struct cmsghdr *)prossimo;
}
#define CMSG_NXTHDR(m, c)  __exos_cmsg_nxthdr((m), (c))

#ifndef EXOS_SOLO_POSIX    /* third-party code: from <sys/socket.h>, see the end */
ssize_t sendmsg(int fd, const struct msghdr *m, int flag);
ssize_t recvmsg(int fd, struct msghdr *m, int flag);
#endif
ssize_t readv(int fd, const struct iovec *v, int n);
ssize_t writev(int fd, const struct iovec *v, int n);     /* one write (kernel 0.409); at most 1024 pieces */
#ifndef EXOS_SOLO_POSIX    /* third-party code: from <sys/socket.h>, see the end */
int     shutdown(int fd, int come);
int     getsockopt(int fd, int livello, int nome, void *val, socklen_t *len);
int     setsockopt(int fd, int livello, int nome, const void *val, socklen_t len);
int     getsockname(int fd, struct sockaddr *a, socklen_t *len);
int     getpeername(int fd, struct sockaddr *a, socklen_t *len);
#endif

unsigned short htons(unsigned short v);
unsigned short ntohs(unsigned short v);
unsigned int   htonl(unsigned int v);
unsigned int   ntohl(unsigned int v);
int            inet_pton(int famiglia, const char *s, void *dst);
const char    *inet_ntop(int famiglia, const void *src, char *dst, socklen_t n);
in_addr_t      inet_addr(const char *s);
int            inet_aton(const char *s, struct in_addr *out);
char          *inet_ntoa(struct in_addr a);    /* buffer statico, come ovunque */

/* <netdb.h> ------------------------------------------------------------------
 * ! getaddrinfo HA UN RISOLUTORE SUO, compatto, sopra i socket UDP di qui: il
 * DNS di lib/dns.c si collega programma per programma, e metterlo dentro la
 * libc farebbe scontrare i simboli di chi lo collega gia'. Solo record A. */
#define AI_PASSIVE      0x01
#define AI_CANONNAME    0x02
#define AI_NUMERICHOST  0x04
#define AI_NUMERICSERV  0x400
#define AI_ADDRCONFIG   0x20
#define AI_V4MAPPED     0x08
#define AI_ALL          0x10
#define NI_MAXHOST      1025
#define NI_MAXSERV      32
#define NI_NUMERICHOST  1
#define NI_NUMERICSERV  2
#define NI_NOFQDN       4
#define NI_NAMEREQD     8       /* a name or EAI_NONAME: always EAI_NONAME here */
#define NI_DGRAM        16

#define EAI_BADFLAGS    (-1)
#define EAI_NONAME      (-2)
#define EAI_AGAIN       (-3)
#define EAI_FAIL        (-4)
#define EAI_FAMILY      (-6)
#define EAI_SOCKTYPE    (-7)
#define EAI_SERVICE     (-8)
#define EAI_MEMORY      (-10)
#define EAI_SYSTEM      (-11)

struct addrinfo {
    int              ai_flags;
    int              ai_family;
    int              ai_socktype;
    int              ai_protocol;
    socklen_t        ai_addrlen;
    struct sockaddr *ai_addr;
    char            *ai_canonname;
    struct addrinfo *ai_next;
};

struct hostent {
    char  *h_name;
    char **h_aliases;
    int    h_addrtype;
    int    h_length;
    char **h_addr_list;
};
#define h_addr h_addr_list[0]

int             getaddrinfo(const char *nodo, const char *servizio,
                            const struct addrinfo *consigli, struct addrinfo **ris);
void            freeaddrinfo(struct addrinfo *ai);
const char     *gai_strerror(int e);
int             getnameinfo(const struct sockaddr *a, socklen_t len, char *host,
                            socklen_t hlen, char *serv, socklen_t slen, int flag);
struct hostent *gethostbyname(const char *nome);   /* statica, non rientrante */
/* /boot/hosts (D63), Linux's hosts format, read before the DNS by
 * getaddrinfo, gethostbyname and dns.c: 1 found (ip; the line's first name
 * in canon when not NULL), 0 not there */
#define HOSTS_FILE      "/boot/hosts"
int             hosts_cerca(const char *nome, unsigned char ip[4], char *canon, size_t ncanon);

int             gethostname(char *nome, size_t n);

/* mlock/munlock/mlockall/munlockall: the pages stay in RAM, never in the
 * swap (kernel 0.393, SYS_BLOCCA), as Linux: ENOMEM for a page not mapped or
 * past RLIMIT_MEMLOCK (memlock in kernel.cfg, 8 MB; root has none), EPERM
 * with a limit of 0. An older kernel: ENOSYS. NSS locks its keys with them. */
#define MCL_CURRENT     1
#define MCL_FUTURE      2
#define MCL_ONFAULT     4
int             mlock(const void *addr, size_t lung);
int             munlock(const void *addr, size_t lung);
int             mlockall(int flag);
int             munlockall(void);

#ifdef __cplusplus
}   /* extern "C" — aperto molto piu' sopra, vedi il commento li' */
#endif

#endif /* LIBC_H */

/* ! OUTSIDE THE GUARD: WHAT ONLY ITS OWN HEADER DECLARES (D33, December 2026).
 * Every standard header of EX-OS includes libc.h, so for third-party code
 * (EXOS_SOLO_POSIX) a name declared there was declared by stdio.h, time.h,
 * math.h... too. A program with a function or a variable of its own by a
 * POSIX name did not compile: "static gboolean listen" in Glade
 * (glade-previewer-main.c, through time.h), "static void open" in GTK 4's
 * print-editor demo (through stdlib.h). As POSIX: open and creat come from
 * <fcntl.h>, the socket calls from <sys/socket.h>; those headers say
 * EXOS_VUOLE_* and include libc.h again, after its guard, to get here. EX-OS's
 * own code (no EXOS_SOLO_POSIX) still has them all from libc.h. */
#if defined(EXOS_SOLO_POSIX) && defined(EXOS_VUOLE_FCNTL) && !defined(EXOS_FCNTL_DICHIARATE)
#define EXOS_FCNTL_DICHIARATE
#ifdef __cplusplus
extern "C" {
#endif
int     open(const char *path, int flags, ...);
int     creat(const char *path, mode_t mode);
#ifdef __cplusplus
}
#endif
#endif
#if defined(EXOS_SOLO_POSIX) && defined(EXOS_VUOLE_SOCKET) && !defined(EXOS_SOCKET_DICHIARATE)
#define EXOS_SOCKET_DICHIARATE
#ifdef __cplusplus
extern "C" {
#endif
int     socket(int dominio, int tipo, int protocollo);
int     socketpair(int dominio, int tipo, int protocollo, int sv[2]);
int     bind(int fd, const struct sockaddr *a, socklen_t len);
int     listen(int fd, int coda);
int     accept(int fd, struct sockaddr *a, socklen_t *len);
int     accept4(int fd, struct sockaddr *a, socklen_t *len, int flag);
int     connect(int fd, const struct sockaddr *a, socklen_t len);
ssize_t send(int fd, const void *buf, size_t n, int flag);
ssize_t recv(int fd, void *buf, size_t n, int flag);
ssize_t sendto(int fd, const void *buf, size_t n, int flag,
               const struct sockaddr *a, socklen_t len);
ssize_t recvfrom(int fd, void *buf, size_t n, int flag,
                 struct sockaddr *a, socklen_t *len);
ssize_t sendmsg(int fd, const struct msghdr *m, int flag);
ssize_t recvmsg(int fd, struct msghdr *m, int flag);
int     shutdown(int fd, int come);
int     getsockopt(int fd, int livello, int nome, void *val, socklen_t *len);
int     setsockopt(int fd, int livello, int nome, const void *val, socklen_t len);
int     getsockname(int fd, struct sockaddr *a, socklen_t *len);
int     getpeername(int fd, struct sockaddr *a, socklen_t *len);
#ifdef __cplusplus
}
#endif
#endif
