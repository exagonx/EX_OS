/* =============================================================================
 * lib/include/unistd.h
 * EX-OS — Extensible Operating System
 *
 * Copyright (C) 2025 Graziano Falcone <exagonx@hotmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * This file is part of EX-OS, distributed under the GNU GPL v2.
 * See the LICENSE file in the project root for the full license text.
 * =============================================================================
 *
 * <unistd.h> — chiamate di sistema in stile POSIX.
 *
 * PERCHE' QUESTO FILE E' UNA FACCIATA. Tutte le dichiarazioni della libc
 * di EX-OS stanno in un header solo, libc.h, e i programmi di /bin lo
 * includono cosi' com'e'. Questi header con i nomi standard esistono
 * perche' il codice scritto per un sistema POSIX — a cominciare da un
 * compilatore da portare — scrive #include <unistd.h> e si aspetta che
 * funzioni.
 *
 * Sono volutamente sottili: rimandano a libc.h invece di dichiarare un
 * sottoinsieme proprio. Due elenchi della stessa funzione sono due elenchi
 * che prima o poi divergono, e la divergenza si manifesta come un
 * prototipo sbagliato — cioe' argomenti passati storti, non un errore di
 * compilazione.
 *
 * Quando la libc verra' spezzata in un archivio vero (libc.a, un file per
 * area), questi header prenderanno il proprio contenuto e libc.h restera'
 * per compatibilita'. Fino ad allora, la fonte unica e' una sola.
 * ============================================================================= */

#ifndef EXOS_UNISTD_H
#define EXOS_UNISTD_H

#include "libc.h"
#include <limits.h>     /* PATH_MAX: il codice di terzi lo aspetta da qui */

/* (@EXILLA-JS, 30 settembre 2026) */
#define STDIN_FILENO    0
#define STDOUT_FILENO   1
#define STDERR_FILENO   2

/* Le opzioni POSIX che EX-OS ha davvero, col valore di POSIX 2008: il codice
 * di terzi le controlla prima di usare la funzione (l'orologio monotono di
 * ipc/chromium in Gecko non compilava senza _POSIX_MONOTONIC_CLOCK). Solo
 * quelle vere: dichiararne una che manca sarebbe peggio che tacerla. */
#define _POSIX_VERSION          200809L
/* the X/Open level, as glibc (1 December 2026, LibreOffice's boost: without
 * it no BOOST_HAS_GETTIMEOFDAY, no microsec_clock): gettimeofday,
 * nl_langinfo, mkstemp... are in the libc */
#define _XOPEN_VERSION          700
#define _POSIX_TIMERS           200809L   /* clock_gettime, nanosleep */
#define _POSIX_MONOTONIC_CLOCK  200809L   /* CLOCK_MONOTONIC */
#define _POSIX_THREADS          200809L   /* pthread (tappa 1 di Exilla) */
#define _POSIX_SEMAPHORES       200809L   /* <semaphore.h> */
/* mmap, munmap, msync on files (1 December 2026, LibreOffice: orcus reads
 * files through boost.interprocess file_mapping).
 * ! Two WRITABLE MAP_SHARED mappings of one file in two processes are not
 * yet the same memory (voce 103, the user's decision: pages in the kernel);
 * read-only and within one process it is as POSIX says. */
#define _POSIX_MAPPED_FILES     200809L
/* (19/11/2026, voce 105) pthread_condattr_setclock and clock_nanosleep;
 * posix_spawn in <spawn.h> */
#define _POSIX_CLOCK_SELECTION  200809L
#define _POSIX_SPAWN            200809L

#define _SC_NPROCESSORS_CONF 83      /* i processori: uno (vedi sysconf) */

/* fork (kernel 0.313, voce 33): a copy of the process, copy-on-write; 0 in
 * the child, the child's pid in the parent. Only the calling thread goes on
 * in the child (POSIX); pthread_atfork's handlers run around it. On a kernel
 * before 0.313 it answers -1 with ENOSYS, as it always did. vfork is fork:
 * the copy costs only the tables, so there is nothing to save by sharing. */

#ifdef __cplusplus
extern "C" {
#endif
pid_t   fork(void);
pid_t   vfork(void);

/* POSIX che EX-OS ha a meta' o non ha (@EXILLA-JS): pread/pwrite passano da
 * lseek e rimettono la posizione; fsync rende 0 (i filesystem scrivono gia'
 * sul disco a ogni write); getppid c'e'. I proprietari cambiati per
 * descrittore, chroot e le FIFO con nome non esistono: ENOSYS. I link
 * simbolici e fisici ci sono dal kernel 0.382 su ext2/ext4 (EPERM su FAT e
 * sul CD); readlink di un file che non e' un link: EINVAL, come vuole POSIX. */
pid_t   getppid(void);
ssize_t pread(int fd, void *buf, size_t n, off_t pos) EXOS_LFS(pread);
ssize_t pwrite(int fd, const void *buf, size_t n, off_t pos) EXOS_LFS(pwrite);
ssize_t pread64(int fd, void *buf, size_t n, off64_t pos);
ssize_t pwrite64(int fd, const void *buf, size_t n, off64_t pos);
int     fsync(int fd);
void    sync(void);
int     fdatasync(int fd);   /* the same as fsync: the disk has no lighter flush */
ssize_t readlink(const char *percorso, char *buf, size_t n);
int     symlink(const char *bersaglio, const char *percorso);
int     link(const char *esistente, const char *nuovo);   /* same volume, not a folder (0.382) */
int     linkat(int dfd1, const char *p1, int dfd2, const char *p2, int flag);
int     lchown(const char *percorso, unsigned int uid, unsigned int gid);
int     fchown(int fd, unsigned int uid, unsigned int gid);
int     chroot(const char *percorso);
int     mkfifo(const char *percorso, mode_t modo);

/* a terminal's name: "/dev/tty" for any (EX-OS has no /dev/tty* files) */
char   *ttyname(int fd);
int     ttyname_r(int fd, char *buf, size_t n);

/* getopt (POSIX), libc.a only; the long options are in <getopt.h> */
extern char *optarg;
extern int   optind, opterr, optopt;
int     getopt(int argc, char *const argv[], const char *optstring);

/* confstr (D29): _CS_PATH, where the standard programs are; the GNU names
 * answer EINVAL (this is not glibc) */
#define _CS_PATH                     0
#define _CS_GNU_LIBC_VERSION         2
#define _CS_GNU_LIBPTHREAD_VERSION   3
size_t  confstr(int nome, char *buf, size_t lung);
#ifdef __cplusplus
}
#endif

#endif /* EXOS_UNISTD_H */
